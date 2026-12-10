// DeathlessLands - see header.

#include "HUD/DLStatusEffects.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "HUD/DLHUDBar.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLHUDStatus"

namespace DLStatusPrivate
{
	static float ServerNow(const UObject* Ctx)
	{
		const UWorld* World = Ctx ? Ctx->GetWorld() : nullptr;
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return GS ? static_cast<float>(GS->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.f);
	}

	static FLinearColor KindColor(EDLStatusKind Kind)
	{
		const UDLHUDSettings* S = UDLHUDSettings::Get();
		switch (Kind)
		{
		case EDLStatusKind::Debuff:  return S->DebuffColor;
		case EDLStatusKind::DoT:     return S->DoTColor;
		case EDLStatusKind::Control: return S->ControlColor;
		default:                     return S->BuffColor;
		}
	}
}

// ============================================================================= data

const UDLEffectUIData* FDLStatusDisplay::GetUIData() const
{
	const UGameplayEffect* CDO = Effect ? Effect->GetDefaultObject<UGameplayEffect>() : nullptr;
	if (!CDO)
	{
		return nullptr;
	}
	if (const UDLEffectUIData* UI = CDO->FindComponent<UDLEffectUIData>())
	{
		return UI;
	}
	return FindNativeFallbackUI(CDO, StatusTag);
}

namespace DLStatusEffectsNativeUI
{
	struct FDLStatusEffectsNativeRow { const TCHAR* Key; const TCHAR* Name; const TCHAR* Description; EDLStatusKind Kind; int32 Priority; };

	// Native GE classes (Public/Abilities/DLAbilityEffects.h) by class name, matched up the class chain so asset children
	// (GE_Status_X) inherit them. UDLGE_Shield is instant (it fills the Shield attribute, shown on the health bar).
	static const FDLStatusEffectsNativeRow DLStatusEffects_ClassRows[] =
	{
		{ TEXT("DLGE_SkillBuff"),                   TEXT("Empowered"),   TEXT("More physical and spell damage."),        EDLStatusKind::Buff,    20 },
		{ TEXT("DLGE_AfterCast_AttackSpeed"),       TEXT("Quickened"),   TEXT("Attack speed up after the cast."),        EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_MoveSpeed"),         TEXT("Swift"),       TEXT("Move speed up after the cast."),          EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_Crit"),              TEXT("Keen"),        TEXT("Critical strike chance up."),             EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_Tenacity"),          TEXT("Steadfast"),   TEXT("Crowd control lasts shorter."),           EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_DamageReduction"),   TEXT("Guarded"),     TEXT("Less damage taken."),                     EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_Lifesteal"),         TEXT("Bloodthirst"), TEXT("Damage dealt heals you."),                EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_AfterCast_DamageTaken"),       TEXT("Warded"),      TEXT("Less damage taken while casting."),       EDLStatusKind::Buff,    10 },
		{ TEXT("DLGE_Status_DoT"),                  TEXT("Burning"),     TEXT("Takes damage every second."),             EDLStatusKind::DoT,     30 },
		{ TEXT("DLGE_Status_Slow"),                 TEXT("Slowed"),      TEXT("Moves and attacks slower."),              EDLStatusKind::Control, 30 },
		{ TEXT("DLGE_Status_Sunder"),               TEXT("Sundered"),    TEXT("Lower defense."),                         EDLStatusKind::Debuff,  25 },
		{ TEXT("DLGE_Status_Tag"),                  TEXT("Afflicted"),   TEXT(""),                                       EDLStatusKind::Debuff,  25 },
	};

	// Status.<Id> leaf (DT_StatusEffects ids) -> kind; the name is the leaf itself. Wins over the class row.
	static const FDLStatusEffectsNativeRow DLStatusEffects_TagRows[] =
	{
		{ TEXT("Stun"), TEXT("Stunned"), TEXT("Cannot act."), EDLStatusKind::Control, 50 },
		{ TEXT("Freeze"), TEXT("Frozen"), TEXT("Cannot act."), EDLStatusKind::Control, 50 },
		{ TEXT("Root"), TEXT("Rooted"), TEXT("Cannot move."), EDLStatusKind::Control, 45 },
		{ TEXT("Silence"), TEXT("Silenced"), TEXT("Cannot cast skills."), EDLStatusKind::Control, 45 },
		{ TEXT("Charm"), TEXT("Charmed"), TEXT("Walks toward the caster."), EDLStatusKind::Control, 50 },
		{ TEXT("Fear"), TEXT("Feared"), TEXT("Runs away."), EDLStatusKind::Control, 50 },
		{ TEXT("Taunt"), TEXT("Taunted"), TEXT("Must attack the caster."), EDLStatusKind::Control, 40 },
		{ TEXT("Knockback"), TEXT("Knocked back"), TEXT(""), EDLStatusKind::Control, 40 },
		{ TEXT("Knockup"), TEXT("Knocked up"), TEXT(""), EDLStatusKind::Control, 40 },
		{ TEXT("Pull"), TEXT("Pulled"), TEXT(""), EDLStatusKind::Control, 40 },
		{ TEXT("Slow"), TEXT("Slowed"), TEXT("Moves and attacks slower."), EDLStatusKind::Control, 30 },
		{ TEXT("Chill"), TEXT("Chilled"), TEXT("Moves and attacks slower."), EDLStatusKind::Control, 30 },
		{ TEXT("Burn"), TEXT("Burning"), TEXT("Fire damage every second."), EDLStatusKind::DoT, 30 },
		{ TEXT("Poison"), TEXT("Poisoned"), TEXT("Poison damage every second."), EDLStatusKind::DoT, 30 },
		{ TEXT("Bleed"), TEXT("Bleeding"), TEXT("Physical damage every second."), EDLStatusKind::DoT, 30 },
		{ TEXT("Blind"), TEXT("Blinded"), TEXT("Attacks can miss."), EDLStatusKind::Debuff, 25 },
		{ TEXT("Weaken"), TEXT("Weakened"), TEXT("Deals less damage."), EDLStatusKind::Debuff, 25 },
		{ TEXT("Vulnerable"), TEXT("Vulnerable"), TEXT("Takes more damage."), EDLStatusKind::Debuff, 25 },
		{ TEXT("Shock"), TEXT("Shocked"), TEXT("Takes more lightning damage."), EDLStatusKind::Debuff, 25 },
		{ TEXT("Stagger"), TEXT("Staggered"), TEXT(""), EDLStatusKind::Control, 40 },
	};

	static UDLEffectUIData* DLStatusEffects_MakeUI(const FString& CacheKey, const FDLStatusEffectsNativeRow& Row, const FString& NameOverride)
	{
		static TMap<FString, UDLEffectUIData*> Cache; // rooted objects, one per class / tag, made on first use
		if (UDLEffectUIData** Found = Cache.Find(CacheKey))
		{
			return *Found;
		}
		UDLEffectUIData* UI = NewObject<UDLEffectUIData>(GetTransientPackage(), NAME_None, RF_Transient);
		UI->AddToRoot();
		UI->Name = DLLoc::T(NameOverride.IsEmpty() ? FString(Row.Name) : NameOverride);   // localization_sk
		UI->Description = DLLoc::T(Row.Description);   // localization_sk
		UI->Kind = Row.Kind;
		UI->Priority = Row.Priority;
		UI->bShowOnNameplate = Row.Kind != EDLStatusKind::Buff;
		Cache.Add(CacheKey, UI);
		return UI;
	}
}

const UDLEffectUIData* FDLStatusDisplay::FindNativeFallbackUI(const UGameplayEffect* Def, const FGameplayTag& InStatusTag)
{
	using namespace DLStatusEffectsNativeUI;
	if (!Def || !IsInGameThread())
	{
		return nullptr;
	}
	if (InStatusTag.IsValid())
	{
		const FString TagName = InStatusTag.ToString();
		int32 Dot = INDEX_NONE;
		const FString Leaf = TagName.FindLastChar(TEXT('.'), Dot) ? TagName.Mid(Dot + 1) : TagName;
		for (const FDLStatusEffectsNativeRow& Row : DLStatusEffects_TagRows)
		{
			if (Leaf.Equals(Row.Key, ESearchCase::IgnoreCase))
			{
				return DLStatusEffects_MakeUI(TEXT("Tag:") + TagName, Row, FString());
			}
		}
		// Unknown status id: a debuff named after the tag leaf.
		static const FDLStatusEffectsNativeRow Unknown = { TEXT(""), TEXT(""), TEXT(""), EDLStatusKind::Debuff, 20 };
		return DLStatusEffects_MakeUI(TEXT("Tag:") + TagName, Unknown, Leaf);
	}
	for (const UClass* C = Def->GetClass(); C && C != UGameplayEffect::StaticClass(); C = C->GetSuperClass())
	{
		const FString ClassName = C->GetName();
		for (const FDLStatusEffectsNativeRow& Row : DLStatusEffects_ClassRows)
		{
			if (ClassName == Row.Key)
			{
				return DLStatusEffects_MakeUI(TEXT("Class:") + ClassName, Row, FString());
			}
		}
	}
	return nullptr; // cooldowns, drafting, card attributes, hidden passives
}

namespace DLStatusEffectsNativeUI
{
	/** The Status.<Id> tag on a spec (UDLSkillCombat::ApplyStatus adds it to DynamicGrantedTags). */
	static FGameplayTag DLStatusEffects_StatusTagOf(const FGameplayEffectSpec& Spec)
	{
		static const FGameplayTag StatusRoot = FGameplayTag::RequestGameplayTag(TEXT("Status"), false);
		if (StatusRoot.IsValid())
		{
			for (const FGameplayTag& T : Spec.DynamicGrantedTags)
			{
				if (T.MatchesTag(StatusRoot) && T != StatusRoot)
				{
					return T;
				}
			}
		}
		return FGameplayTag();
	}
}

// ============================================================================= component

UDLStatusEffectComponent::UDLStatusEffectComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLStatusEffectComponent* UDLStatusEffectComponent::FindFor(const AActor* Actor)
{
	// Integration review (4 Dec): README allows the PlayerState or the hero pawn, so look in both.
	if (!Actor) { return nullptr; }
	if (UDLStatusEffectComponent* C = Actor->FindComponentByClass<UDLStatusEffectComponent>()) { return C; }
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		return Pawn->GetPlayerState() ? Pawn->GetPlayerState()->FindComponentByClass<UDLStatusEffectComponent>() : nullptr;
	}
	if (const APlayerState* PS = Cast<APlayerState>(Actor))
	{
		return PS->GetPawn() ? PS->GetPawn()->FindComponentByClass<UDLStatusEffectComponent>() : nullptr;
	}
	return nullptr;
}

void UDLStatusEffectComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Everyone in relevancy range: nameplates, target frames and party frames all need it.
	DOREPLIFETIME(UDLStatusEffectComponent, Effects);
}

void UDLStatusEffectComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		BindASC();
	}
}

void UDLStatusEffectComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UAbilitySystemComponent* A = ASC.Get())
	{
		A->OnActiveGameplayEffectAddedDelegateToSelf.Remove(AddedHandle);
		A->OnAnyGameplayEffectRemovedDelegate().Remove(RemovedHandle);
		for (const TPair<FActiveGameplayEffectHandle, int32>& Pair : HandleIds)
		{
			if (FActiveGameplayEffectEvents* Events = A->GetActiveEffectEventSet(Pair.Key))
			{
				Events->OnStackChanged.RemoveAll(this);
				Events->OnTimeChanged.RemoveAll(this);
			}
		}
	}
	HandleIds.Reset();
	ASC.Reset();
	Super::EndPlay(Reason);
}

void UDLStatusEffectComponent::BindASC()
{
	UAbilitySystemComponent* A = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!A)
	{
		// Heroes may get their ASC from the PlayerState a moment after spawn: try again shortly.
		if (UWorld* World = GetWorld())
		{
			FTimerHandle Retry;
			World->GetTimerManager().SetTimer(Retry, FTimerDelegate::CreateWeakLambda(this, [this]() { BindASC(); }), 0.25f, false);
		}
		return;
	}
	ASC = A;
	AddedHandle = A->OnActiveGameplayEffectAddedDelegateToSelf.AddUObject(this, &UDLStatusEffectComponent::OnEffectAdded);
	RemovedHandle = A->OnAnyGameplayEffectRemovedDelegate().AddUObject(this, &UDLStatusEffectComponent::OnEffectRemoved);
	ScheduleRebuild();
}

void UDLStatusEffectComponent::OnEffectAdded(UAbilitySystemComponent* A, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	if (!Spec.Def || (!Spec.Def->FindComponent<UDLEffectUIData>() && !FDLStatusDisplay::FindNativeFallbackUI(Spec.Def, DLStatusEffectsNativeUI::DLStatusEffects_StatusTagOf(Spec))))
	{
		return; // no icon: cooldowns, hidden passives, attribute init
	}
	if (FActiveGameplayEffectEvents* Events = A ? A->GetActiveEffectEventSet(Handle) : nullptr)
	{
		Events->OnStackChanged.AddUObject(this, &UDLStatusEffectComponent::OnStackChanged);
		Events->OnTimeChanged.AddUObject(this, &UDLStatusEffectComponent::OnTimeChanged);
	}
	HandleIds.Add(Handle, NextId++);
	ScheduleRebuild();
}

void UDLStatusEffectComponent::OnEffectRemoved(const FActiveGameplayEffect& Effect)
{
	if (HandleIds.Remove(Effect.Handle) > 0)
	{
		ScheduleRebuild();
	}
}

void UDLStatusEffectComponent::OnStackChanged(FActiveGameplayEffectHandle, int32, int32) { ScheduleRebuild(); }
void UDLStatusEffectComponent::OnTimeChanged(FActiveGameplayEffectHandle, float, float) { ScheduleRebuild(); }

void UDLStatusEffectComponent::ScheduleRebuild()
{
	UWorld* World = GetWorld();
	if (bRebuildQueued || !World)
	{
		return;
	}
	bRebuildQueued = true;
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		bRebuildQueued = false;
		Rebuild();
	}));
}

void UDLStatusEffectComponent::Rebuild()
{
	const UAbilitySystemComponent* A = ASC.Get();
	if (!A)
	{
		return;
	}
	TArray<FDLStatusDisplay> NewList;
	for (auto It = A->GetActiveGameplayEffects().CreateConstIterator(); It; ++It)
	{
		const FActiveGameplayEffect& AGE = *It;
		const int32* Id = HandleIds.Find(AGE.Handle);
		if (!Id || AGE.bIsInhibited || !AGE.Spec.Def)
		{
			continue;
		}
		FDLStatusDisplay& D = NewList.AddDefaulted_GetRef();
		D.Effect = AGE.Spec.Def->GetClass();
		D.Duration = AGE.GetDuration();
		D.EndServerTime = D.Duration > 0.f ? AGE.GetEndTime() : -1.f;
		D.Stacks = static_cast<uint8>(FMath::Clamp(AGE.Spec.GetStackCount(), 1, 255));
		D.Id = *Id;
		D.StatusTag = DLStatusEffectsNativeUI::DLStatusEffects_StatusTagOf(AGE.Spec); // R5: native fallback row by tag
		AActor* Inst = AGE.Spec.GetContext().GetInstigator();
		if (const APawn* Pawn = Cast<APawn>(Inst)) { D.Instigator = Pawn->GetPlayerState(); }
		else { D.Instigator = Cast<APlayerState>(Inst); }
	}
	if (NewList != Effects)
	{
		Effects = MoveTemp(NewList);
		OnStatusEffectsChanged.Broadcast(); // server-side listeners (listen server HUD)
	}
}

void UDLStatusEffectComponent::OnRep_Effects()
{
	OnStatusEffectsChanged.Broadcast();
}

float UDLStatusEffectComponent::GetTimeLeft(const FDLStatusDisplay& Entry) const
{
	return Entry.EndServerTime < 0.f ? -1.f : FMath::Max(0.f, Entry.EndServerTime - DLStatusPrivate::ServerNow(this));
}

// ============================================================================= icon

void UDLStatusIconWidget::NativeConstruct()
{
	Super::NativeConstruct();
	MID = Icon ? Icon->GetDynamicMaterial() : nullptr;
}

void UDLStatusIconWidget::SetEntry(const FDLStatusDisplay& Entry, const UDLEffectUIData* UI, bool bMine, bool bInShowTimer)
{
	if (!MID && Icon)
	{
		MID = Icon->GetDynamicMaterial(); // SetEntry can run before NativeConstruct
	}
	EntryId = Entry.Id;
	Duration = Entry.Duration;
	bShowTimer = bInShowTimer;
	Name = UI ? UI->Name : FText::GetEmpty();
	Description = UI ? UI->Description : FText::GetEmpty();
	AppliedBy = Entry.Instigator ? FText::FromString(Entry.Instigator->GetPlayerName()) : FText::GetEmpty();
	if (MID && UI)
	{
		MID->SetTextureParameterValue(TEXT("Texture"), UI->Icon.LoadSynchronous()); // tiny textures, loaded once each
		MID->SetVectorParameterValue(TEXT("KindColor"), DLStatusPrivate::KindColor(UI->Kind));
		MID->SetScalarParameterValue(TEXT("Shape"), UI->Kind == EDLStatusKind::Buff ? 0.f : 1.f);
	}
	if (StackText)
	{
		StackText->SetVisibility(Entry.Stacks > 1 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		StackText->SetText(FText::AsNumber(Entry.Stacks));
	}
}

void UDLStatusIconWidget::UpdateTime(float TimeLeft)
{
	const bool bInfinite = TimeLeft < 0.f;
	if (!MID && Icon) { MID = Icon->GetDynamicMaterial(); }
	if (MID)
	{
		MID->SetScalarParameterValue(TEXT("Sweep"), (bInfinite || Duration <= 0.f) ? 0.f : 1.f - FMath::Clamp(TimeLeft / Duration, 0.f, 1.f));
		MID->SetScalarParameterValue(TEXT("Blink"), (!bInfinite && TimeLeft < 3.f) ? 1.f : 0.f);
	}
	if (TimerText)
	{
		TimerText->SetVisibility(bShowTimer ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		// Whole seconds; tenths under 3 s; ∞ without a duration (spec §7c)
		TimerText->SetText(bInfinite ? FText::FromString(TEXT("∞"))
			: TimeLeft < 3.f ? FText::FromString(FString::Printf(TEXT("%.1f"), TimeLeft))
			: DLFormatSeconds(TimeLeft, false));
	}
}

void UDLStatusIconWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseEnter(Geometry, MouseEvent);
	OnHover(true, Name, Description, AppliedBy);
}

void UDLStatusIconWidget::NativeOnMouseLeave(const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseLeave(MouseEvent);
	OnHover(false, Name, Description, AppliedBy);
}

// ============================================================================= row

void UDLStatusRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (MoreText) { MoreText->SetVisibility(ESlateVisibility::Collapsed); }
}

void UDLStatusRowWidget::NativeDestruct()
{
	SetSource(nullptr);
	bFollowHero = false;
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(TimerHandle); }
	Super::NativeDestruct();
}

void UDLStatusRowWidget::NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* /*InASC*/)
{
	if (bFollowHero)
	{
		// The Debuffs HUD part is the same class as the Buffs part: a WBP left on the default filter shows harmful effects.
		if (Element == EDLHUDElement::Debuffs && Filter == EDLStatusRowFilter::Buffs)
		{
			Filter = EDLStatusRowFilter::Harmful;
		}
		SetSource(Hero);
		bFollowHero = true; // SetSource cleared it
	}
}

void UDLStatusRowWidget::SetSource(AActor* Actor)
{
	bFollowHero = false;
	if (UDLStatusEffectComponent* Old = Source.Get())
	{
		Old->OnStatusEffectsChanged.RemoveDynamic(this, &UDLStatusRowWidget::HandleEffectsChanged);
	}
	Source = UDLStatusEffectComponent::FindFor(Actor);
	if (UDLStatusEffectComponent* New = Source.Get())
	{
		New->OnStatusEffectsChanged.AddUniqueDynamic(this, &UDLStatusRowWidget::HandleEffectsChanged);
	}
	Rebuild();
}

bool UDLStatusRowWidget::WantsContentVisible() const
{
	return Shown.Num() > 0;
}

void UDLStatusRowWidget::HandleEffectsChanged()
{
	Rebuild();
}

void UDLStatusRowWidget::Rebuild()
{
	UWorld* World = GetWorld();
	const UDLStatusEffectComponent* Comp = Source.Get();
	const APlayerController* PC = GetOwningPlayer();
	const APlayerState* MyPS = PC ? PC->PlayerState.Get() : nullptr;
	const bool bHUDPart = !bNameplateMode && bFollowHero;
	const int32 MaxIcons = bHUDPart ? CurrentLayout.MaxIcons : EmbeddedMaxIcons;

	// Filter
	struct FItem { FDLStatusDisplay D; const UDLEffectUIData* UI; bool bMine; float Left; };
	TArray<FItem> Items;
	if (Comp)
	{
		for (const FDLStatusDisplay& D : Comp->GetEffects())
		{
			const UDLEffectUIData* UI = D.GetUIData();
			if (!UI || (bNameplateMode && !UI->bShowOnNameplate))
			{
				continue;
			}
			const bool bBuff = UI->Kind == EDLStatusKind::Buff;
			if ((Filter == EDLStatusRowFilter::Buffs && !bBuff) || (Filter == EDLStatusRowFilter::Harmful && bBuff))
			{
				continue;
			}
			Items.Add({ D, UI, D.Instigator == MyPS, Comp->GetTimeLeft(D) });
		}
	}
	// Sort: mine first, then priority, then shortest time left (infinite last)
	Items.Sort([](const FItem& A, const FItem& B)
	{
		if (A.bMine != B.bMine) { return A.bMine; }
		if (A.UI->Priority != B.UI->Priority) { return A.UI->Priority > B.UI->Priority; }
		const float LA = A.Left < 0.f ? 1e9f : A.Left, LB = B.Left < 0.f ? 1e9f : B.Left;
		return LA < LB;
	});

	const int32 NumShown = FMath::Min(Items.Num(), MaxIcons);
	// Pool: grow only, never destroy while the HUD lives
	while (Pool.Num() < NumShown && IconClass && IconPanel)
	{
		UDLStatusIconWidget* W = CreateWidget<UDLStatusIconWidget>(this, IconClass);
		IconPanel->AddChild(W);
		Pool.Add(W);
	}
	Shown.Reset();
	for (int32 i = 0; i < Pool.Num(); ++i)
	{
		UDLStatusIconWidget* W = Pool[i];
		if (i < NumShown)
		{
			const FItem& It = Items[i];
			const bool bSmall = bNameplateMode && !It.bMine; // others' effects on enemies: smaller, faded
			W->SetEntry(It.D, It.UI, It.bMine, !bHUDPart || CurrentLayout.bShowTimers);
			W->SetRenderScale(FVector2D(bSmall ? OthersScale : 1.f));
			W->SetRenderOpacity(bSmall ? OthersOpacity : 1.f);
			W->SetVisibility(ESlateVisibility::Visible);
			W->UpdateTime(It.Left);
			Shown.Add(It.D);
		}
		else
		{
			W->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (MoreText)
	{
		const int32 Extra = Items.Num() - NumShown;
		MoreText->SetVisibility(Extra > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		MoreText->SetText(FText::Format(LOCTEXT("More", "+{0}"), Extra));
	}

	// 10 Hz timer text only while something with a duration is shown
	if (World)
	{
		const bool bNeedTimer = Shown.ContainsByPredicate([](const FDLStatusDisplay& D) { return D.EndServerTime >= 0.f; });
		if (bNeedTimer && !World->GetTimerManager().IsTimerActive(TimerHandle))
		{
			World->GetTimerManager().SetTimer(TimerHandle, FTimerDelegate::CreateUObject(this, &UDLStatusRowWidget::TickTimers), 0.1f, true);
		}
		else if (!bNeedTimer)
		{
			World->GetTimerManager().ClearTimer(TimerHandle);
		}
	}
	if (bHUDPart)
	{
		RefreshVisibility();
	}
}

void UDLStatusRowWidget::TickTimers()
{
	const UDLStatusEffectComponent* Comp = Source.Get();
	if (!Comp || !IsVisible())
	{
		return;
	}
	for (int32 i = 0; i < Shown.Num() && i < Pool.Num(); ++i)
	{
		Pool[i]->UpdateTime(Comp->GetTimeLeft(Shown[i]));
	}
}

#undef LOCTEXT_NAMESPACE
