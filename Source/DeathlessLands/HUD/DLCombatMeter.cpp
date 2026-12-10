// DeathlessLands - see header.

#include "HUD/DLCombatMeter.h"
#include "HUD/DLHUDAdapters.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayEffectExtension.h"
#include "NativeGameplayTags.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/ButtonSlot.h"         // dps_compact
#include "Components/HorizontalBoxSlot.h"  // dps_compact
#include "Components/VerticalBoxSlot.h"    // dps_compact
#include "Components/OverlaySlot.h"        // dps_compact
#include "Components/SizeBox.h"            // dps_compact
#include "Blueprint/WidgetTree.h"          // dps_compact
#include "HAL/IConsoleManager.h"           // dps_compact
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLHUDMeter"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Damage_Crit, "Damage.Crit");

// dps_compact (Whitie 8 Dec): the meter was ~650 px wide (big Cinzel title + five wide buttons) with 300x26 rows.
// Compact mode trims it at runtime, no WBP rebuild: smaller fonts and padding, short labels, 220x17 rows.
// It still scales with the HUD layout (EDIT HUD size slider / mouse wheel). dl.HUD.DPSCompact 0 = old look.
namespace DLMeterCompact
{
	static TAutoConsoleVariable<int32> CVarCompact(
		TEXT("dl.HUD.DPSCompact"), 1,
		TEXT("1 = compact DPS meter (small header, short labels, 220x17 rows). 0 = the original size. Applies when the HUD is created."));

	static bool IsOn() { return CVarCompact.GetValueOnGameThread() != 0; }

	static void SetFont(UTextBlock* T, int32 Size, int32 LetterSpacing)
	{
		if (!T) return;
		FSlateFontInfo F = T->GetFont();
		F.Size = Size;
		F.LetterSpacing = LetterSpacing;
		T->SetFont(F);
	}

	/** Small pill: short label, 8 pt, tight padding, 2 px gap to the left neighbour. */
	static void Shrink(UButton* B, const FText& Label)
	{
		if (!B) return;
		if (UTextBlock* T = Cast<UTextBlock>(B->GetChildAt(0)))
		{
			SetFont(T, 8, 0);
			T->SetText(Label);
		}
		if (UButtonSlot* BS = Cast<UButtonSlot>(B->GetContentSlot()))
		{
			BS->SetPadding(FMargin(5.f, 0.f));
		}
		FButtonStyle Style = B->GetStyle();
		Style.NormalPadding = Style.PressedPadding = FMargin(0.f);
		B->SetStyle(Style);
		if (UHorizontalBoxSlot* HS = Cast<UHorizontalBoxSlot>(B->Slot))
		{
			HS->SetPadding(FMargin(2.f, 0.f, 0.f, 0.f));
			HS->SetVerticalAlignment(VAlign_Center);
		}
	}
}

namespace DLMeterPrivate
{
	static float ServerNow(const UObject* Ctx)
	{
		const UWorld* World = Ctx ? Ctx->GetWorld() : nullptr;
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return GS ? static_cast<float>(GS->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.f);
	}

	static APlayerState* ResolvePS(const AActor* Actor)
	{
		if (!Actor) { return nullptr; }
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) { return const_cast<APlayerState*>(PS); }
		if (const APawn* Pawn = Cast<APawn>(Actor)) { return Pawn->GetPlayerState(); }
		if (const AController* C = Cast<AController>(Actor)) { return C->PlayerState; }
		// Pets / summons / projectiles: walk up the owner chain once
		return Actor->GetOwner() && Actor->GetOwner() != Actor ? ResolvePS(Actor->GetOwner()) : nullptr;
	}

	static void AddSkill(TMap<FGameplayTag, FDLMeterSkill>& Map, const FGameplayTag& Skill, float Amount, bool bCrit)
	{
		FDLMeterSkill& S = Map.FindOrAdd(Skill);
		S.Skill = Skill;
		S.Amount += Amount;
		S.Hits += 1;
		S.Crits += bCrit ? 1 : 0;
		S.Biggest = FMath::Max(S.Biggest, Amount);
	}
}

// ============================================================================= component

UDLCombatMeterComponent::UDLCombatMeterComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLCombatMeterComponent* UDLCombatMeterComponent::FindFor(const APlayerState* PS)
{
	return PS ? PS->FindComponentByClass<UDLCombatMeterComponent>() : nullptr;
}

void UDLCombatMeterComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Everyone gets everyone's meter: 16 players x ~1 KB at 2 Hz in combat, nothing out of combat.
	DOREPLIFETIME(UDLCombatMeterComponent, Current);
	DOREPLIFETIME(UDLCombatMeterComponent, Previous);
	DOREPLIFETIME(UDLCombatMeterComponent, Overall);
	DOREPLIFETIME(UDLCombatMeterComponent, bInCombat);
	DOREPLIFETIME(UDLCombatMeterComponent, WeaponArchetype);
}

void UDLCombatMeterComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CurrentAcc.Reset();
	OverallAcc.Reset();
	Super::EndPlay(Reason);
}

void UDLCombatMeterComponent::Server_StartFight(int32 FightId, float StartTime)
{
	if (Current.FightId != 0)
	{
		if (Current.EndServerTime < 0.f) { Current.EndServerTime = StartTime; }
		Previous = Current;
	}
	Current = FDLMeterSegment();
	Current.FightId = FightId;
	Current.StartServerTime = StartTime;
	CurrentAcc.Reset();
	SetInCombat(true);
	bDirty = true;
	Server_Flush(); // tell clients right away that a fight started
}

void UDLCombatMeterComponent::Server_SetCombatTag(bool bOn)
{
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	if (!PS || !PS->HasAuthority())
	{
		return;
	}
	// The ASC lives on the hero pawn (decision 2). A new pawn after a death starts without the tag; the next hit adds it.
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn());
	if (!ASC)
	{
		return;
	}
	const FGameplayTag Tag = DLAbilityTags::State_InCombat;
	const int32 Count = ASC->GetTagCount(Tag);
	if (bOn && Count <= 0)
	{
		ASC->AddLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	else if (!bOn && Count > 0)
	{
		ASC->RemoveLooseGameplayTag(Tag, Count, EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void UDLCombatMeterComponent::Server_EndFight(float EndTime)
{
	Current.EndServerTime = FMath::Max(EndTime, Current.StartServerTime + 1.f);
	Overall.CombatSeconds += Current.EndServerTime - Current.StartServerTime;
	Server_SetCombatTag(false);
	SetInCombat(false);
	bDirty = true;
	Server_Flush();
}

void UDLCombatMeterComponent::Server_Add(EDLMeterEventKind Kind, bool bOutgoing, float Amount, const FGameplayTag& Skill, bool bCrit, float Now)
{
	if (Amount <= 0.f || !FMath::IsFinite(Amount))
	{
		return;
	}
	LastEventTime = Now;
	const bool bInFight = bInCombat;
	if (!bOutgoing)
	{
		if (bInFight) { Current.Totals.DamageTaken += Amount; }
		Overall.DamageTaken += Amount;
	}
	else if (Kind == EDLMeterEventKind::Damage)
	{
		if (bInFight)
		{
			Current.Totals.Damage += Amount;
			DLMeterPrivate::AddSkill(CurrentAcc.Damage, Skill, Amount, bCrit);
			if (Amount > Current.Totals.Biggest) { Current.Totals.Biggest = Amount; Current.Totals.BiggestSkill = Skill; }
		}
		Overall.Damage += Amount;
		DLMeterPrivate::AddSkill(OverallAcc.Damage, Skill, Amount, bCrit);
		if (Amount > Overall.Biggest) { Overall.Biggest = Amount; Overall.BiggestSkill = Skill; }
	}
	else
	{
		if (bInFight)
		{
			Current.Totals.Healing += Amount;
			DLMeterPrivate::AddSkill(CurrentAcc.Heal, Skill, Amount, bCrit);
		}
		Overall.Healing += Amount;
		DLMeterPrivate::AddSkill(OverallAcc.Heal, Skill, Amount, bCrit);
	}
	bDirty = true;
}

void UDLCombatMeterComponent::Bake(const FAccum& In, FDLMeterTotals& Out, int32 TopN)
{
	auto BakeOne = [TopN](const TMap<FGameplayTag, FDLMeterSkill>& Map, TArray<FDLMeterSkill>& Arr)
	{
		Map.GenerateValueArray(Arr);
		Arr.Sort([](const FDLMeterSkill& A, const FDLMeterSkill& B) { return A.Amount > B.Amount; });
		if (Arr.Num() > TopN) { Arr.SetNum(TopN); }
	};
	BakeOne(In.Damage, Out.DamageSkills);
	BakeOne(In.Heal, Out.HealSkills);
}

void UDLCombatMeterComponent::Server_Flush()
{
	if (!bDirty)
	{
		return;
	}
	bDirty = false;
	const int32 TopN = FMath::Clamp(UDLHUDSettings::Get()->MeterTopSkills, 1, 30);
	Bake(CurrentAcc, Current.Totals, TopN);
	Bake(OverallAcc, Overall, TopN);
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate(); // PlayerStates update rarely by default; push the new numbers now
	}
	OnMeterUpdated.Broadcast();
}

void UDLCombatMeterComponent::SetInCombat(bool bNew)
{
	if (bInCombat != bNew)
	{
		bInCombat = bNew;
		OnRep_Meter(); // listen server / standalone: same path as clients
	}
}

void UDLCombatMeterComponent::OnRep_Meter()
{
	OnMeterUpdated.Broadcast();
	// Own player state: drive "hide out of combat" on every HUD part
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	APlayerController* PC = PS ? PS->GetPlayerController() : nullptr;
	if (PC && PC->IsLocalController())
	{
		if (UDLHUDSubsystem* HUD = UDLHUDSubsystem::Get(PC))
		{
			HUD->SetInCombat(bInCombat);
		}
	}
}

// ============================================================================= subsystem

bool UDLCombatMeterSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UDLCombatMeterSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client)
	{
		return; // numbers are made on the server only
	}
	const float FlushRate = 1.f / FMath::Clamp(UDLHUDSettings::Get()->MeterReplicationHz, 0.5f, 10.f);
	InWorld.GetTimerManager().SetTimer(TimeoutTimer, FTimerDelegate::CreateUObject(this, &UDLCombatMeterSubsystem::CheckTimeouts), 0.25f, true);
	InWorld.GetTimerManager().SetTimer(FlushTimer, FTimerDelegate::CreateUObject(this, &UDLCombatMeterSubsystem::FlushAll), FlushRate, true);
}

void UDLCombatMeterSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TimeoutTimer);
		World->GetTimerManager().ClearTimer(FlushTimer);
	}
	InCombat.Reset();
	Super::Deinitialize();
}

float UDLCombatMeterSubsystem::Now() const
{
	return DLMeterPrivate::ServerNow(this);
}

void UDLCombatMeterSubsystem::Report(const UObject* WorldContext, AActor* Instigator, AActor* Target, float Amount, EDLMeterEventKind Kind, const FGameplayTag& Skill, bool bCrit)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (UDLCombatMeterSubsystem* Sub = World->GetSubsystem<UDLCombatMeterSubsystem>())
	{
		Sub->ReportInternal(DLMeterPrivate::ResolvePS(Instigator), DLMeterPrivate::ResolvePS(Target), Amount, Kind, Skill, bCrit);
	}
}

void UDLCombatMeterSubsystem::ReportFromEffect(const FGameplayEffectModCallbackData& Data, float Amount, EDLMeterEventKind Kind)
{
	const FGameplayEffectContextHandle& Ctx = Data.EffectSpec.GetContext();
	AActor* Instigator = Ctx.GetOriginalInstigator();
	AActor* Target = Data.Target.GetAvatarActor();
	// The skills pack builds damage specs from the ASC (no ability in the context) and puts the Ability.* id tag on the
	// spec's dynamic asset tags; use that first, then fall back to the ability's own asset tags.
	FGameplayTag Skill = UDLHUDSubsystem::FindAbilityIdTag(Data.EffectSpec.GetDynamicAssetTags());
	if (!Skill.IsValid())
	{
		if (const UGameplayAbility* Ability = Ctx.GetAbility())
		{
			Skill = UDLHUDSubsystem::FindAbilityIdTag(Ability->GetAssetTags());
		}
	}
	const bool bCrit = Data.EffectSpec.GetDynamicAssetTags().HasTagExact(TAG_Damage_Crit);
	Report(Target ? static_cast<const UObject*>(Target) : &Data.Target, Instigator, Target, Amount, Kind, Skill, bCrit);
}

void UDLCombatMeterSubsystem::ReportInternal(APlayerState* Source, APlayerState* TargetPS, float Amount, EDLMeterEventKind Kind, const FGameplayTag& Skill, bool bCrit)
{
	const float T = Now();
	if (Kind == EDLMeterEventKind::Damage && Source && Source == TargetPS)
	{
		// Self-damage (drowning, own fall): damage taken only. It is not outgoing DPS and does not start a fight.
		if (UDLCombatMeterComponent* SelfComp = UDLCombatMeterComponent::FindFor(Source))
		{
			SelfComp->Server_Add(Kind, /*bOutgoing*/ false, Amount, Skill, bCrit, T);
		}
		return;
	}
	if (Source)
	{
		UDLCombatMeterComponent* Comp = UDLCombatMeterComponent::FindFor(Source);
		if (Comp)
		{
			// Damage always starts a fight. A heal only counts toward a running fight (topping up in town does not).
			const bool bTargetFighting = TargetPS && UDLCombatMeterComponent::FindFor(TargetPS) && UDLCombatMeterComponent::FindFor(TargetPS)->IsInCombat();
			if (Kind == EDLMeterEventKind::Damage || bTargetFighting)
			{
				EnterCombat(Source, T);
			}
			if (Kind == EDLMeterEventKind::Damage)
			{
				Comp->LastPersonalCombatTime = T;
				Comp->Server_SetCombatTag(true);
			}
			const float OldBest = Comp->GetOverall().Biggest;
			Comp->Server_Add(Kind, true, Amount, Skill, bCrit, T);
			if (Kind == EDLMeterEventKind::Damage && Amount > OldBest)
			{
				OnBiggestHit.Broadcast(Source, Amount, Skill);
			}
		}
	}
	if (TargetPS && Kind == EDLMeterEventKind::Damage && TargetPS != Source)
	{
		if (UDLCombatMeterComponent* Comp = UDLCombatMeterComponent::FindFor(TargetPS))
		{
			EnterCombat(TargetPS, T);
			Comp->LastPersonalCombatTime = T;
			Comp->Server_SetCombatTag(true);
			Comp->Server_Add(Kind, false, Amount, Skill, bCrit, T);
		}
	}
}

void UDLCombatMeterSubsystem::EnterCombat(APlayerState* PS, float T)
{
	UDLCombatMeterComponent* Comp = UDLCombatMeterComponent::FindFor(PS);
	if (!Comp || Comp->IsInCombat())
	{
		return;
	}
	const TArray<APlayerState*> Group = DLHUDAdapters::GetMeterGroup(PS, /*bWholeAlliance*/ true);
	// Join the group's running fight if there is one
	for (APlayerState* Other : Group)
	{
		const UDLCombatMeterComponent* OC = UDLCombatMeterComponent::FindFor(Other);
		if (OC && OC != Comp && OC->IsInCombat())
		{
			Comp->Server_StartFight(OC->GetCurrent().FightId, OC->GetCurrent().StartServerTime);
			Comp->LastEventTime = T;
			InCombat.Add(Comp);
			return;
		}
	}
	// New fight for the whole group, same id and start for everyone
	const int32 Id = NextFightId++;
	for (APlayerState* Member : Group)
	{
		if (UDLCombatMeterComponent* MC = UDLCombatMeterComponent::FindFor(Member))
		{
			MC->Server_StartFight(Id, T);
			MC->LastEventTime = T;
			InCombat.Add(MC);
		}
	}
	if (!InCombat.Contains(Comp)) // not in the group list (no party component): solo fight
	{
		Comp->Server_StartFight(Id, T);
		Comp->LastEventTime = T;
		InCombat.Add(Comp);
	}
}

void UDLCombatMeterSubsystem::CheckTimeouts()
{
	const float T = Now();
	const float Timeout = FMath::Max(UDLHUDSettings::Get()->CombatTimeoutSeconds, 1.f);
	for (auto It = InCombat.CreateIterator(); It; ++It)
	{
		UDLCombatMeterComponent* Comp = It->Get();
		if (!Comp || !Comp->IsInCombat())
		{
			It.RemoveCurrent();
			continue;
		}
		// State.InCombat is personal: it drops once this hero has neither hit nor been hit for the timeout,
		// even while the rest of the group fight goes on.
		if (T - Comp->LastPersonalCombatTime > Timeout)
		{
			Comp->Server_SetCombatTag(false);
		}
		// The fight ends when the whole group has been quiet; it ends at the group's last event so the idle tail
		// does not lower anyone's DPS.
		float GroupLast = Comp->LastEventTime;
		for (APlayerState* Member : DLHUDAdapters::GetMeterGroup(Cast<APlayerState>(Comp->GetOwner()), true))
		{
			if (const UDLCombatMeterComponent* MC = UDLCombatMeterComponent::FindFor(Member))
			{
				// No IsInCombat() test: a member ended earlier in this pass keeps the fight's id, so every member of a
				// shared fight gets the same end time whatever the TSet order (fight ids are unique).
				if (MC->GetCurrent().FightId == Comp->GetCurrent().FightId)
				{
					GroupLast = FMath::Max(GroupLast, MC->LastEventTime);
				}
			}
		}
		if (T - GroupLast > Timeout)
		{
			Comp->Server_EndFight(GroupLast);
			It.RemoveCurrent();
		}
	}
}

void UDLCombatMeterSubsystem::FlushAll()
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS)
	{
		return;
	}
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (UDLCombatMeterComponent* Comp = UDLCombatMeterComponent::FindFor(PS))
		{
			Comp->Server_Flush();
		}
	}
}

// ============================================================================= row widget

void UDLDPSMeterRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	Fill.Init(Bar, FLinearColor(0.0732f, 0.0196f, 0.1706f) /* sRGB #4C2673 */, FLinearColor(0.1960f, 0.0509f, 0.4624f) /* sRGB #7A40B5 */);
	Fill.LagDelay = 0.f;
	if (DLMeterCompact::IsOn())
	{
		// dps_compact: 300x26 -> 220x17, text 13 -> 10 pt, side padding 12 -> 6
		if (USizeBox* Box = WidgetTree ? Cast<USizeBox>(WidgetTree->RootWidget) : nullptr)
		{
			Box->SetWidthOverride(220.f);
			Box->SetHeightOverride(17.f);
		}
		DLMeterCompact::SetFont(RankText, 10, 0);
		DLMeterCompact::SetFont(NameText, 10, 0);
		DLMeterCompact::SetFont(ValueText, 10, 0);
		if (UPanelWidget* Row = NameText ? NameText->GetParent() : nullptr)
		{
			if (UOverlaySlot* OS = Cast<UOverlaySlot>(Row->Slot)) { OS->SetPadding(FMargin(6.f, 0.f)); }
		}
		if (RankText)
		{
			if (UHorizontalBoxSlot* HS = Cast<UHorizontalBoxSlot>(RankText->Slot)) { HS->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f)); }
		}
	}
}

void UDLDPSMeterRowWidget::SetRow(int32 Rank, const FText& Name, const FText& Value, float FractionOfTop, const FLinearColor& Color, bool bSelf)
{
	if (RankText) { RankText->SetText(Rank > 0 ? FText::AsNumber(Rank) : FText::GetEmpty()); }
	NameText->SetText(Name);
	ValueText->SetText(Value);
	Fill.SetColors(Color * 0.55f, Color);
	Fill.SetFraction(this, FractionOfTop, true);
	if (SelfHighlight) { SelfHighlight->SetVisibility(bSelf ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
}

FReply UDLDPSMeterRowWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// Rows are created by the meter, so the meter is in our outer chain
		if (UDLDPSMeterWidget* Meter = GetTypedOuter<UDLDPSMeterWidget>())
		{
			Meter->OnRowClicked(this);
			return FReply::Handled();
		}
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

// ============================================================================= meter widget

void UDLDPSMeterWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ModeButton)    { ModeButton->OnClicked.AddUniqueDynamic(this, &UDLDPSMeterWidget::HandleMode); }
	if (SegmentButton) { SegmentButton->OnClicked.AddUniqueDynamic(this, &UDLDPSMeterWidget::HandleSegment); }
	if (ScopeButton)   { ScopeButton->OnClicked.AddUniqueDynamic(this, &UDLDPSMeterWidget::HandleScope); }
	if (ResetButton)   { ResetButton->OnClicked.AddUniqueDynamic(this, &UDLDPSMeterWidget::HandleReset); }
	if (ReportButton)  { ReportButton->OnClicked.AddUniqueDynamic(this, &UDLDPSMeterWidget::HandleReport); }
	if (BreakdownList) { BreakdownList->SetVisibility(ESlateVisibility::Collapsed); }
	if (BreakdownTitle) { BreakdownTitle->SetVisibility(ESlateVisibility::Collapsed); }
	ApplyCompact();   // dps_compact
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, FTimerDelegate::CreateUObject(this, &UDLDPSMeterWidget::Refresh), 0.5f, true);
	}
	Refresh();
}

void UDLDPSMeterWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(RefreshTimer); }
	Baselines.Reset();
	Super::NativeDestruct();
}

void UDLDPSMeterWidget::HandleMode()    { CycleMode(); }
void UDLDPSMeterWidget::HandleSegment() { CycleSegment(); }
void UDLDPSMeterWidget::HandleScope()   { ToggleAllianceScope(); }
void UDLDPSMeterWidget::HandleReset()   { ResetOverall(); }
void UDLDPSMeterWidget::HandleReport()  { Report(); }

void UDLDPSMeterWidget::SetLayoutField(TFunctionRef<void(FDLHUDElementLayout&)> Fn)
{
	if (UDLHUDSubsystem* H = GetHUD())
	{
		FDLHUDElementLayout L = CurrentLayout;
		Fn(L);
		H->SetLayout(Element, L, /*bSaveNow*/ true); // the chosen mode survives restarts
	}
	Refresh();
}

void UDLDPSMeterWidget::CycleMode()
{
	SetLayoutField([](FDLHUDElementLayout& L) { L.MeterMode = static_cast<EDLDPSMeterMode>((static_cast<int32>(L.MeterMode) + 1) % 4); });
}

void UDLDPSMeterWidget::CycleSegment()
{
	SetLayoutField([](FDLHUDElementLayout& L) { L.MeterSegment = static_cast<EDLDPSMeterSegment>((static_cast<int32>(L.MeterSegment) + 1) % 3); });
}

void UDLDPSMeterWidget::ToggleAllianceScope()
{
	bAllianceScope = !bAllianceScope;
	Refresh();
}

void UDLDPSMeterWidget::ResetOverall()
{
	Baselines.Reset();
	const APlayerController* PC = GetOwningPlayer();
	for (APlayerState* PS : DLHUDAdapters::GetMeterGroup(PC ? PC->PlayerState.Get() : nullptr, true))
	{
		if (const UDLCombatMeterComponent* C = UDLCombatMeterComponent::FindFor(PS))
		{
			Baselines.Add(PS, C->GetOverall());
		}
	}
	Refresh();
}

void UDLDPSMeterWidget::ApplyCompact()
{
	// dps_compact: shrink the WBP built from WBP_DPSMeter.json in place (header, padding, footer).
	if (!DLMeterCompact::IsOn())
	{
		return;
	}
	bCompact = true;
	DLMeterCompact::SetFont(TitleText, 10, 60);
	DLMeterCompact::SetFont(BreakdownTitle, 9, 40);
	DLMeterCompact::SetFont(FooterText, 9, 0);
	DLMeterCompact::Shrink(ModeButton, LOCTEXT("BtnMode", "Mode"));
	DLMeterCompact::Shrink(SegmentButton, LOCTEXT("BtnFight", "Fight"));
	DLMeterCompact::Shrink(ScopeButton, LOCTEXT("BtnScope", "Group"));
	DLMeterCompact::Shrink(ResetButton, LOCTEXT("BtnReset", "Reset"));
	DLMeterCompact::Shrink(ReportButton, LOCTEXT("BtnReport", "Post"));
	if (ReportButton) { ReportButton->SetToolTipText(LOCTEXT("BtnReportTip", "Post the meter to chat and copy it")); }
	if (SegmentButton) { SegmentButton->SetToolTipText(LOCTEXT("BtnFightTip", "Current fight / last fight / overall")); }
	if (TitleText)
	{
		if (UPanelWidget* Header = TitleText->GetParent())
		{
			if (UVerticalBoxSlot* HS = Cast<UVerticalBoxSlot>(Header->Slot)) { HS->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f)); }
			if (UPanelWidget* Body = Header->GetParent())
			{
				// Inner padding of the frame 20/14 -> 12/7
				if (UOverlaySlot* OS = Cast<UOverlaySlot>(Body->Slot)) { OS->SetPadding(FMargin(12.f, 7.f)); }
				// Divider under the header: 6 px gap -> 3
				for (int32 i = 0; i < Body->GetChildrenCount(); ++i)
				{
					UWidget* Child = Body->GetChildAt(i);
					if (Child && Child != Header && Child->IsA<UImage>())
					{
						if (UVerticalBoxSlot* DS = Cast<UVerticalBoxSlot>(Child->Slot)) { DS->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f)); }
						break;
					}
				}
			}
		}
	}
	if (FooterText)
	{
		if (UVerticalBoxSlot* FS = Cast<UVerticalBoxSlot>(FooterText->Slot)) { FS->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f)); }
	}
	if (BreakdownTitle)
	{
		if (UVerticalBoxSlot* BS = Cast<UVerticalBoxSlot>(BreakdownTitle->Slot)) { BS->SetPadding(FMargin(0.f, 4.f, 0.f, 1.f)); }
	}
}

FText UDLDPSMeterWidget::ModeName() const
{
	switch (CurrentLayout.MeterMode)
	{
	case EDLDPSMeterMode::Damage:      return LOCTEXT("ModeDmg", "Damage");
	case EDLDPSMeterMode::Healing:     return LOCTEXT("ModeHps", "Healing");
	case EDLDPSMeterMode::DamageTaken: return bCompact ? LOCTEXT("ModeTakenShort", "Taken") : LOCTEXT("ModeTaken", "Damage taken");
	default:                           return LOCTEXT("ModeDps", "DPS");
	}
}

FText UDLDPSMeterWidget::SegmentName() const
{
	switch (CurrentLayout.MeterSegment)
	{
	case EDLDPSMeterSegment::Previous: return bCompact ? LOCTEXT("SegPrevShort", "Last") : LOCTEXT("SegPrev", "Last fight");
	case EDLDPSMeterSegment::Overall:  return LOCTEXT("SegAll", "Overall");
	default:                           return bCompact ? LOCTEXT("SegCurShort", "Now") : LOCTEXT("SegCur", "Current fight");
	}
}

float UDLDPSMeterWidget::ValueFor(const APlayerState* PS, float ServerNow, float& OutDuration) const
{
	const UDLCombatMeterComponent* C = UDLCombatMeterComponent::FindFor(PS);
	OutDuration = 0.f;
	if (!C)
	{
		return 0.f;
	}
	FDLMeterTotals T;
	switch (CurrentLayout.MeterSegment)
	{
	case EDLDPSMeterSegment::Previous:
		T = C->GetPrevious().Totals;
		OutDuration = C->GetPrevious().GetDuration(ServerNow);
		break;
	case EDLDPSMeterSegment::Overall:
	{
		T = C->GetOverall();
		float Secs = T.CombatSeconds + (C->IsInCombat() ? C->GetCurrent().GetDuration(ServerNow) : 0.f);
		if (const FDLMeterTotals* Base = Baselines.Find(const_cast<APlayerState*>(PS)))
		{
			T.Damage -= Base->Damage; T.Healing -= Base->Healing; T.DamageTaken -= Base->DamageTaken;
			Secs -= Base->CombatSeconds;
		}
		OutDuration = FMath::Max(Secs, 1.f);
		break;
	}
	default:
		T = C->GetCurrent().Totals;
		OutDuration = C->GetCurrent().GetDuration(ServerNow);
		break;
	}
	const float Dur = FMath::Max(OutDuration, 1.f);
	switch (CurrentLayout.MeterMode)
	{
	case EDLDPSMeterMode::Damage:      return T.Damage;
	case EDLDPSMeterMode::Healing:     return T.Healing / Dur;
	case EDLDPSMeterMode::DamageTaken: return T.DamageTaken;
	default:                           return T.Damage / Dur;
	}
}

UDLDPSMeterRowWidget* UDLDPSMeterWidget::GetRow(TArray<TObjectPtr<UDLDPSMeterRowWidget>>& Pool, int32 Index, UPanelWidget* Parent)
{
	while (Pool.Num() <= Index && RowClass && Parent)
	{
		UDLDPSMeterRowWidget* Row = CreateWidget<UDLDPSMeterRowWidget>(this, RowClass);
		Parent->AddChild(Row);
		Pool.Add(Row);
	}
	return Pool.IsValidIndex(Index) ? Pool[Index].Get() : nullptr;
}

void UDLDPSMeterWidget::Refresh()
{
	if (!IsVisible() && !IsEditing())
	{
		return;
	}
	const APlayerController* PC = GetOwningPlayer();
	APlayerState* Me = PC ? PC->PlayerState.Get() : nullptr;
	const float ServerNow = DLMeterPrivate::ServerNow(this);
	const UDLHUDSettings* S = UDLHUDSettings::Get();

	TArray<FLine> Lines;
	float Duration = 0.f;
	for (APlayerState* PS : DLHUDAdapters::GetMeterGroup(Me, bAllianceScope))
	{
		float D = 0.f;
		const float V = ValueFor(PS, ServerNow, D);
		Duration = FMath::Max(Duration, D);
		Lines.Add({ PS, V, V });
	}
	Lines.Sort([](const FLine& A, const FLine& B) { return A.Value > B.Value; });

	const int32 MaxRows = CurrentLayout.MaxRows;
	// Always show yourself: if you are below the cut, you take the last row (with your real rank)
	int32 MyIndex = Lines.IndexOfByPredicate([Me](const FLine& L) { return L.PS == Me; });
	const float Top = Lines.Num() > 0 ? FMath::Max(Lines[0].Value, 1.f) : 1.f;
	double Total = 0.0;
	for (const FLine& L : Lines) { Total += L.Value; }

	int32 Used = 0;
	for (int32 i = 0; i < Lines.Num() && Used < MaxRows; ++i)
	{
		int32 Src = i;
		if (Used == MaxRows - 1 && MyIndex >= MaxRows) { Src = MyIndex; }
		const FLine& L = Lines[Src];
		UDLDPSMeterRowWidget* Row = GetRow(Rows, Used++, RowList);
		if (!Row) { break; }
		const UDLCombatMeterComponent* C = UDLCombatMeterComponent::FindFor(L.PS);
		const FLinearColor* WeaponColor = C ? S->WeaponColors.Find(C->GetWeaponArchetype()) : nullptr;
		const FLinearColor Color = L.PS == Me ? SelfColor : (WeaponColor ? *WeaponColor : OtherColor);
		FNumberFormattingOptions Pct;
		Pct.MaximumFractionalDigits = 0;
		const FText Value = FText::Format(bCompact ? LOCTEXT("RowValShort", "{0} {1}%") : LOCTEXT("RowVal", "{0}  ({1}%)"), DLFormatCompact(L.Value), FText::AsNumber(Total > 0.0 ? L.Value / Total * 100.0 : 0.0, &Pct));
		Row->RowPlayer = L.PS;
		Row->SetRow(Src + 1, FText::FromString(L.PS ? L.PS->GetPlayerName() : TEXT("?")), Value, L.Value / Top, Color, L.PS == Me);
		Row->SetVisibility(ESlateVisibility::Visible);
		if (Src == MyIndex) { MyIndex = -1; }
	}
	for (int32 i = Used; i < Rows.Num(); ++i)
	{
		Rows[i]->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (TitleText)
	{
		TitleText->SetText(FText::Format(LOCTEXT("Title", "{0} · {1} · {2}"), ModeName(), SegmentName(), DLFormatSeconds(Duration, false)));
	}
	if (FooterText)
	{
		FooterText->SetText(FText::Format(LOCTEXT("Footer", "Group {0} {1}"), DLFormatCompact(Total), ModeName()));
		// dps_compact: solo the footer only repeats the single row
		FooterText->SetVisibility((bCompact && Lines.Num() <= 1) ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	RefreshBreakdown();
}

void UDLDPSMeterWidget::OnRowClicked(UDLDPSMeterRowWidget* Row)
{
	if (!Row || !Row->RowPlayer.IsValid())
	{
		ShowBreakdown(nullptr); // a breakdown row: back to the list
		return;
	}
	ShowBreakdown(BreakdownPlayer == Row->RowPlayer ? nullptr : Row->RowPlayer.Get());
}

FReply UDLDPSMeterWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (!IsEditing() && BreakdownPlayer.IsValid() && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		ShowBreakdown(nullptr);
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

void UDLDPSMeterWidget::ShowBreakdown(APlayerState* PS)
{
	if (!BreakdownList)
	{
		PS = nullptr; // no breakdown list in this WBP: never hide the rows
	}
	BreakdownPlayer = PS;
	const ESlateVisibility Vis = PS ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	if (BreakdownList) { BreakdownList->SetVisibility(Vis); }
	if (BreakdownTitle) { BreakdownTitle->SetVisibility(Vis); }
	if (RowList) { RowList->SetVisibility(PS ? ESlateVisibility::Collapsed : ESlateVisibility::Visible); }
	RefreshBreakdown();
}

void UDLDPSMeterWidget::RefreshBreakdown()
{
	APlayerState* PS = BreakdownPlayer.Get();
	const UDLCombatMeterComponent* C = UDLCombatMeterComponent::FindFor(PS);
	if (!PS || !C || !BreakdownList)
	{
		// The player left (or has no meter): go back to the list instead of leaving it collapsed.
		// ShowBreakdown(nullptr) comes back here with no player and a visible list, so this does not recurse.
		if (BreakdownPlayer.IsValid() || (RowList && !RowList->IsVisible()))
		{
			BreakdownPlayer.Reset();
			ShowBreakdown(nullptr);
		}
		return;
	}
	const bool bHeal = CurrentLayout.MeterMode == EDLDPSMeterMode::Healing;
	const FDLMeterTotals& T = CurrentLayout.MeterSegment == EDLDPSMeterSegment::Overall ? C->GetOverall()
		: CurrentLayout.MeterSegment == EDLDPSMeterSegment::Previous ? C->GetPrevious().Totals : C->GetCurrent().Totals;
	const TArray<FDLMeterSkill>& Skills = bHeal ? T.HealSkills : T.DamageSkills;
	if (BreakdownTitle)
	{
		BreakdownTitle->SetText(FText::Format(LOCTEXT("BdTitle", "{0}: {1} by skill (click to go back)"), FText::FromString(PS->GetPlayerName()), ModeName()));
	}
	float Sum = 0.f, Top = 1.f;
	for (const FDLMeterSkill& Sk : Skills) { Sum += Sk.Amount; Top = FMath::Max(Top, Sk.Amount); }
	const UDLHUDSubsystem* H = GetHUD();
	int32 i = 0;
	for (; i < Skills.Num(); ++i)
	{
		const FDLMeterSkill& Sk = Skills[i];
		UDLDPSMeterRowWidget* Row = GetRow(BreakdownRows, i, BreakdownList);
		if (!Row) { break; }
		const FDLHUDAbilityIconRow* Icon = H ? H->FindAbilityIcon(Sk.Skill) : nullptr;
		const FText Name = Sk.Skill.IsValid() ? (Icon ? Icon->DisplayName : FText::FromName(Sk.Skill.GetTagName())) : LOCTEXT("Melee", "Weapon attacks");
		FNumberFormattingOptions Pct;
		Pct.MaximumFractionalDigits = 0;
		const FText Value = FText::Format(LOCTEXT("BdVal", "{0} ({1}%) · {2} hits · {3}% crit"),
			DLFormatCompact(Sk.Amount), FText::AsNumber(Sum > 0.f ? Sk.Amount / Sum * 100.f : 0.f, &Pct),
			FText::AsNumber(Sk.Hits), FText::AsNumber(Sk.Hits > 0 ? 100.f * Sk.Crits / Sk.Hits : 0.f, &Pct));
		Row->RowPlayer.Reset();
		Row->RowSkill = Sk.Skill;
		Row->SetRow(i + 1, Name, Value, Sk.Amount / Top, SelfColor, false);
		Row->SetVisibility(ESlateVisibility::Visible);
	}
	for (; i < BreakdownRows.Num(); ++i)
	{
		BreakdownRows[i]->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UDLDPSMeterWidget::Report()
{
	const APlayerController* PC = GetOwningPlayer();
	const float ServerNow = DLMeterPrivate::ServerNow(this);
	TArray<FLine> Lines;
	float Duration = 0.f;
	for (APlayerState* PS : DLHUDAdapters::GetMeterGroup(PC ? PC->PlayerState.Get() : nullptr, bAllianceScope))
	{
		float D = 0.f;
		const float V = ValueFor(PS, ServerNow, D);
		Duration = FMath::Max(Duration, D);
		Lines.Add({ PS, V, V });
	}
	Lines.Sort([](const FLine& A, const FLine& B) { return A.Value > B.Value; });
	FString Text = FString::Printf(TEXT("%s (%s, %s):"), *ModeName().ToString(), *SegmentName().ToString(), *DLFormatSeconds(Duration, false).ToString());
	for (int32 i = 0; i < Lines.Num() && i < 5; ++i)
	{
		Text += FString::Printf(TEXT(" %d. %s %s"), i + 1, Lines[i].PS ? *Lines[i].PS->GetPlayerName() : TEXT("?"), *DLFormatCompact(Lines[i].Value).ToString());
	}
	FPlatformApplicationMisc::ClipboardCopy(*Text);
	OnReport(Text);
}

void UDLDPSMeterWidget::NativeEditModeChanged(bool bEditing)
{
	if (bEditing) { Refresh(); }
}

#undef LOCTEXT_NAMESPACE
