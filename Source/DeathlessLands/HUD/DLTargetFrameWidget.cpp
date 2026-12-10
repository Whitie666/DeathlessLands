// DeathlessLands - see header.

#include "HUD/DLTargetFrameWidget.h"
#include "HUD/DLHUDAdapters.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLStatusEffects.h"
#include "HUD/DLHeroPortrait.h"            // hud_round2
#include "Characters/DLCharacterBase.h"    // hud_round2: hero name + level of members
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "UI/DLRoyalSlateStyle.h"
#include "HUD/DLTargetCon.h"             // target_aggro: level colour vs your hero
#include "Localization/DLLoc.h"          // target_aggro: "Target: YOU" through the runtime dictionary
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLHUDTarget"

// ============================================================================= attribute watch

void FDLAttributeWatch::Bind(UAbilitySystemComponent* InASC, const TArray<FGameplayAttribute>& Attrs, TFunction<void()> OnChanged)
{
	Unbind();
	ASC = InASC;
	if (!InASC)
	{
		return;
	}
	for (const FGameplayAttribute& A : Attrs)
	{
		if (A.IsValid())
		{
			Handles.Emplace(A, InASC->GetGameplayAttributeValueChangeDelegate(A).AddLambda([OnChanged](const FOnAttributeChangeData&) { OnChanged(); }));
		}
	}
}

void FDLAttributeWatch::Unbind()
{
	if (UAbilitySystemComponent* A = ASC.Get())
	{
		for (const TPair<FGameplayAttribute, FDelegateHandle>& H : Handles)
		{
			A->GetGameplayAttributeValueChangeDelegate(H.Key).Remove(H.Value);
		}
	}
	Handles.Reset();
	ASC.Reset();
}

float FDLAttributeWatch::Get(const FGameplayAttribute& A) const
{
	bool bFound = false;
	const UAbilitySystemComponent* C = ASC.Get();
	return (C && A.IsValid()) ? C->GetGameplayAttributeValue(A, bFound) : 0.f;
}

// ============================================================================= target frame

// target_aggro: live target frames, so the canvas HUD knows whether one is on screen.
static TArray<TWeakObjectPtr<UDLTargetFrameWidget>> GDLLiveTargetFrames;

static bool DLTargetFrameOnScreen(const UWidget* W)
{
	int32 Guard = 0;
	while (W && Guard++ < 64)
	{
		if (!W->IsVisible() || W->GetRenderOpacity() <= 0.02f)
		{
			return false;
		}
		if (const UWidget* Parent = W->GetParent())
		{
			W = Parent;
			continue;
		}
		// Top of this widget tree: carry on in the user widget whose tree it is (outer chain WidgetTree -> UserWidget).
		if (const UUserWidget* Owner = W->GetTypedOuter<UUserWidget>())
		{
			W = Owner;
			continue;
		}
		return W->GetCachedWidget().IsValid();   // the HUD root: on screen when Slate built it
	}
	return false;
}

bool UDLTargetFrameWidget::IsShowingFor(const APlayerController* PC)
{
	GDLLiveTargetFrames.RemoveAllSwap([](const TWeakObjectPtr<UDLTargetFrameWidget>& F) { return !F.IsValid(); });
	for (const TWeakObjectPtr<UDLTargetFrameWidget>& F : GDLLiveTargetFrames)
	{
		const UDLTargetFrameWidget* W = F.Get();
		if (W && W->GetOwningPlayer() == PC && W->Target.IsValid() && W->GetCachedWidget().IsValid() && DLTargetFrameOnScreen(W))
		{
			return true;
		}
	}
	return false;
}

void UDLTargetFrameWidget::NativeConstruct()
{
	Super::NativeConstruct();
	GDLLiveTargetFrames.AddUnique(TWeakObjectPtr<UDLTargetFrameWidget>(this));   // target_aggro
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	Bar.Init(HealthBar, S->AggressiveBarColor * 0.7f, S->AggressiveBarColor);
	if (BuffRow)   { BuffRow->Filter = EDLStatusRowFilter::Buffs;   BuffRow->bNameplateMode = true; }
	if (DebuffRow) { DebuffRow->Filter = EDLStatusRowFilter::Harmful; DebuffRow->bNameplateMode = true; DebuffRow->EmbeddedMaxIcons = 12; }
	if (UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetOwningPlayer()))
	{
		H->OnTargetChanged.AddUniqueDynamic(this, &UDLTargetFrameWidget::HandleTargetChanged);
		HandleTargetChanged(H->GetHUDTarget());
	}
}

void UDLTargetFrameWidget::NativeDestruct()
{
	GDLLiveTargetFrames.Remove(TWeakObjectPtr<UDLTargetFrameWidget>(this));   // target_aggro
	if (UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetOwningPlayer()))
	{
		H->OnTargetChanged.RemoveDynamic(this, &UDLTargetFrameWidget::HandleTargetChanged);
	}
	Watch.Unbind();
	Bar.Stop(this);
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(InfoTimer); }
	Super::NativeDestruct();
}

void UDLTargetFrameWidget::HandleTargetChanged(AActor* NewTarget)
{
	Target = NewTarget;
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	Watch.Bind(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(NewTarget), { S->HealthAttribute, S->MaxHealthAttribute },
		[WeakThis = TWeakObjectPtr<UDLTargetFrameWidget>(this)]() { if (WeakThis.IsValid()) { WeakThis->RefreshHealth(); } });
	if (BuffRow)   { BuffRow->SetSource(NewTarget); }
	if (DebuffRow) { DebuffRow->SetSource(NewTarget); }

	RefreshInfo();
	Bar.SetFraction(this, 1.f, true);
	RefreshHealth();
	Bar.SetFraction(this, Bar.GetFill(), true); // no lag chunk when switching targets

	if (UWorld* World = GetWorld())
	{
		if (NewTarget)
		{
			World->GetTimerManager().SetTimer(InfoTimer, FTimerDelegate::CreateUObject(this, &UDLTargetFrameWidget::RefreshInfo), 0.5f, true);
		}
		else
		{
			World->GetTimerManager().ClearTimer(InfoTimer);
		}
	}
	RefreshVisibility();
}

void UDLTargetFrameWidget::RefreshHealth()
{
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	const float HP = Watch.Get(S->HealthAttribute);
	const float Max = FMath::Max(Watch.Get(S->MaxHealthAttribute), 1.f);
	const float Frac = Watch.ASC.IsValid() ? HP / Max : 1.f;
	Bar.SetFraction(this, Frac);
	if (HealthText)
	{
		FNumberFormattingOptions Int;
		Int.MaximumFractionalDigits = 0;
		// Percent for enemies (Aion style), exact numbers are in the tooltip/inspect
		HealthText->SetText(FText::Format(LOCTEXT("Pct", "{0} %"), FText::AsNumber(FMath::CeilToFloat(Frac * 100.f), &Int)));
	}
}

void UDLTargetFrameWidget::RefreshInfo()
{
	AActor* T = Target.Get();
	if (!T)
	{
		if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(InfoTimer); }
		Target.Reset();
		RefreshVisibility();
		return;
	}
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	const FDLHUDTargetInfo Info = DLHUDAdapters::GetTargetInfo(T, GetOwningPlayer());

	NameText->SetText(Info.Name);
	NameText->SetColorAndOpacity(Info.NameColor);
	if (LevelText)
	{
		LevelText->SetText(FText::Format(LOCTEXT("Lv", "Lv {0}"), Info.Level));
		// target_aggro: level colour against your hero (red 5+ above, orange 3-4, white even, green below, grey 10+ below).
		if (!bLevelColorCached) { LevelTextDefaultColor = LevelText->GetColorAndOpacity(); bLevelColorCached = true; }
		const ADLCharacterBase* MyHero = Cast<ADLCharacterBase>(GetOwningPlayerPawn());
		LevelText->SetColorAndOpacity((MyHero && !Info.bIsPlayer)
			? FSlateColor(DLTargetCon::LevelColor(Info.Level, MyHero->GetCharacterLevel()))
			: LevelTextDefaultColor);
	}
	if (SubtitleText)
	{
		// target_aggro (Whitie 8 Dec: "you are missing champion"): 4 stars = Champion, 5 = Legend (rank stays Boss).
		const FText RankText = (!Info.bIsPlayer && Info.Stars >= 4) ? DLLoc::T(FString(Info.Stars >= 5 ? TEXT("Legend") : TEXT("Champion"))) : Info.Subtitle;
		SubtitleText->SetText(RankText);
		SubtitleText->SetVisibility(RankText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		// Boss affixes: the hints are the subtitle's hover tooltip (Visible so it can be hovered).
		SubtitleText->SetToolTipText(Info.Hints.Num() > 0 ? FText::Join(FText::FromString(TEXT("\n")), Info.Hints) : FText::GetEmpty());
		if (Info.Hints.Num() > 0 && !Info.Subtitle.IsEmpty()) { SubtitleText->SetVisibility(ESlateVisibility::Visible); }
	}
	if (StarBadge)
	{
		int32 Index = FMath::Min(Info.Stars, 5) - 1;
		while (Index > 0 && (!S->StarBadges.IsValidIndex(Index) || S->StarBadges[Index].IsNull())) { --Index; }   // 4/5 stars before their textures exist
		UTexture2D* Tex = (Info.Stars > 0 && S->StarBadges.IsValidIndex(Index)) ? S->StarBadges[Index].LoadSynchronous() : nullptr;
		StarBadge->SetBrushFromTexture(Tex);
		StarBadge->SetVisibility(Tex ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	FLinearColor C = Info.bIsPlayer ? (Info.bIsAlly ? S->FriendlyBarColor : S->NeutralBarColor)
		: (Info.bAggressive ? S->AggressiveBarColor : S->NeutralBarColor);
	if (Info.bEnraged)
	{
		C = FMath::Lerp(C, S->EnragedTint, 0.35f);
	}
	Bar.SetColors(C * 0.65f, C);
	if (EnragedGlow) { EnragedGlow->SetVisibility(Info.bEnraged ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (TargetOfTargetText)
	{
		// target_aggro (Whitie 8 Dec: "with its target shown below"): what the target is attacking, for enemies too
		// (the enemy brain replicates its current target). "Target: YOU" in red; another hero in green.
		const AActor* ToT = Info.TargetOfTarget.Get();
		const APawn* ToTPawn = Cast<APawn>(ToT);
		const APlayerState* ToTPS = ToTPawn ? ToTPawn->GetPlayerState() : nullptr;
		const bool bMe = ToTPawn && ToTPawn == GetOwningPlayerPawn();
		FString ToTName;
		if (ToT && !bMe)
		{
			if (const ADLCharacterBase* ToTChar = Cast<ADLCharacterBase>(ToT)) { ToTName = ToTChar->GetDisplayName(); }
			else if (ToTPS) { ToTName = ToTPS->GetPlayerName(); }
		}
		const bool bShow = bMe || !ToTName.IsEmpty();
		TargetOfTargetText->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShow)
		{
			TargetOfTargetText->SetText(FText::FromString(TEXT("\u25B8 ") + DLLoc::S(FString::Printf(TEXT("Target: %s"), bMe ? TEXT("YOU") : *ToTName))));
			TargetOfTargetText->SetColorAndOpacity(FSlateColor(bMe ? FLinearColor(1.f, 0.16f, 0.10f) : (ToTPS ? FLinearColor(0.5f, 0.9f, 0.55f) : FLinearColor(0.86f, 0.80f, 0.66f))));
		}
	}
}

void UDLTargetFrameWidget::NativeEditModeChanged(bool bEditing)
{
	if (bEditing && !Target.IsValid())
	{
		NameText->SetText(LOCTEXT("Sample", "Target frame"));
		Bar.SetFraction(this, 0.72f, true);
	}
}

// ============================================================================= party member

void UDLPartyMemberWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// hud_round2: WBP_PartyMember has a 40 px disc (SizeBox > Overlay: backdrop image + LevelText). Put a round live
	// portrait in it and move the level into the lower right corner. Before the Slate widgets exist: free to rearrange.
	UOverlay* Disc = LevelText ? Cast<UOverlay>(LevelText->GetParent()) : nullptr;
	if (!Disc || !WidgetTree)
	{
		return;
	}
	if (USizeBox* Box = Cast<USizeBox>(Disc->GetParent()))
	{
		Box->SetWidthOverride(PortraitSize);
		Box->SetHeightOverride(PortraitSize);
	}
	PortraitImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("DL_MemberPortrait"));
	PortraitImage->SetBrush(UDLHeroPortrait::MakeRoundBrush(nullptr, PortraitSize, 1.5f));
	PortraitImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UOverlaySlot* S = Cast<UOverlaySlot>(Disc->InsertChildAt(Disc->GetChildIndex(LevelText), PortraitImage)))
	{
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
	}
	if (UOverlaySlot* S = Cast<UOverlaySlot>(LevelText->Slot))
	{
		S->SetHorizontalAlignment(HAlign_Right);
		S->SetVerticalAlignment(VAlign_Bottom);
		S->SetPadding(FMargin(0.f, 0.f, -2.f, -3.f));
	}
	LevelText->SetFont(DLRoyalSlate::TitleFont(10));
}

void UDLPartyMemberWidget::UpdatePortrait()
{
	APlayerState* PS = Member.Get();
	APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	if (!PortraitImage)
	{
		return;
	}
	if (!Pawn || bCompact)
	{
		if (Portrait) { Portrait->Stop(); }
		PortraitImage->SetBrush(UDLHeroPortrait::MakeRoundBrush(nullptr, PortraitSize, 1.5f));
		return;
	}
	if (!Portrait) { Portrait = NewObject<UDLHeroPortrait>(this); }
	if (Portrait->GetPawn() != Pawn || !Portrait->GetTarget())
	{
		UTextureRenderTarget2D* RT = Portrait->Watch(Pawn, 96, 0.5f);   // party: half the hero frame's rate
		PortraitImage->SetBrush(UDLHeroPortrait::MakeRoundBrush(RT, PortraitSize, 1.5f));
	}
}

void UDLPartyMemberWidget::NativeConstruct()
{
	Super::NativeConstruct();
	HP.Init(HealthBar, FLinearColor(0.0272f, 0.1706f, 0.0272f) /* sRGB #2E732E */, FLinearColor(0.1329f, 0.6038f, 0.1005f) /* sRGB #66CC59 */);
	MP.Init(ManaBar, FLinearColor(0.0100f, 0.0331f, 0.4480f) /* sRGB #1A33B2 */, FLinearColor(0.1005f, 0.2633f, 1.0000f) /* sRGB #598CFF */);
	if (BuffRow)   { BuffRow->Filter = EDLStatusRowFilter::Buffs;   BuffRow->EmbeddedMaxIcons = 6; }
	if (DebuffRow) { DebuffRow->Filter = EDLStatusRowFilter::Harmful; DebuffRow->EmbeddedMaxIcons = 6; }
}

void UDLPartyMemberWidget::NativeDestruct()
{
	if (Portrait) { Portrait->Stop(); }   // hud_round2
	Watch.Unbind();
	HP.Stop(this);
	MP.Stop(this);
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(SlowTimer); }
	Super::NativeDestruct();
}

void UDLPartyMemberWidget::SetMember(APlayerState* PS, bool bInCompact)
{
	bCompact = bInCompact;
	if (Member.Get() == PS)
	{
		return;
	}
	Member = PS;
	BoundPawn.Reset();
	if (ManaBar) { ManaBar->SetVisibility(bCompact ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	if (BuffRow) { BuffRow->SetVisibility(bCompact ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible); }
	if (DebuffRow) { DebuffRow->SetVisibility(bCompact ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible); }
	Rebind();
	if (UWorld* World = GetWorld())
	{
		if (PS) { World->GetTimerManager().SetTimer(SlowTimer, FTimerDelegate::CreateUObject(this, &UDLPartyMemberWidget::SlowRefresh), 0.5f, true); }
		else    { World->GetTimerManager().ClearTimer(SlowTimer); }
	}
}

void UDLPartyMemberWidget::Rebind()
{
	APlayerState* PS = Member.Get();
	APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	BoundPawn = Pawn;
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	// ASC on the PlayerState (heroes) or the pawn: GetAbilitySystemComponentFromActor handles both via the interface.
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn ? static_cast<AActor*>(Pawn) : PS);
	Watch.Bind(ASC, { S->HealthAttribute, S->MaxHealthAttribute, S->ManaAttribute, S->MaxManaAttribute },
		[WeakThis = TWeakObjectPtr<UDLPartyMemberWidget>(this)]() { if (WeakThis.IsValid()) { WeakThis->Refresh(); } });
	if (BuffRow)   { BuffRow->SetSource(Pawn); }
	if (DebuffRow) { DebuffRow->SetSource(Pawn); }
	// hud_round2: the hero's name (as in the party window), the account name only while the hero is not here
	const ADLCharacterBase* HeroPawn = Cast<ADLCharacterBase>(Pawn);
	if (NameText)  { NameText->SetText(PS ? FText::FromString(HeroPawn ? HeroPawn->GetDisplayName() : PS->GetPlayerName()) : FText::GetEmpty()); }
	if (LevelText) { LevelText->SetText(HeroPawn ? FText::AsNumber(HeroPawn->GetCharacterLevel()) : FText::GetEmpty()); }
	UpdatePortrait();
	Refresh();
	SlowRefresh();
}

void UDLPartyMemberWidget::Refresh()
{
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	HP.SetFraction(this, Watch.ASC.IsValid() ? Watch.Get(S->HealthAttribute) / FMath::Max(Watch.Get(S->MaxHealthAttribute), 1.f) : 0.f);
	MP.SetFraction(this, Watch.ASC.IsValid() ? Watch.Get(S->ManaAttribute) / FMath::Max(Watch.Get(S->MaxManaAttribute), 1.f) : 0.f);
}

void UDLPartyMemberWidget::SlowRefresh()
{
	APlayerState* PS = Member.Get();
	if (!PS)
	{
		return;
	}
	if (PS->GetPawn() != BoundPawn.Get())
	{
		Rebind(); // respawned after a revive, or streamed in
		return;
	}
	if (LeaderCrown) { LeaderCrown->SetVisibility(DLHUDAdapters::IsPartyLeader(PS) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (const ADLCharacterBase* HeroPawn = Cast<ADLCharacterBase>(BoundPawn.Get()))   // hud_round2: level-ups, late name
	{
		if (LevelText) { LevelText->SetText(FText::AsNumber(HeroPawn->GetCharacterLevel())); }
		if (NameText)  { NameText->SetText(FText::FromString(HeroPawn->GetDisplayName())); }
	}

	FText State;
	int32 Life = 0; float ReviveLeft = 0.f; int32 Free = 0;
	const APawn* Pawn = BoundPawn.Get();
	if (!Pawn)
	{
		State = LOCTEXT("Far", "Far away");
	}
	else if (DLHUDAdapters::GetLifeState(Pawn, Life, ReviveLeft, Free) && Life == 1)
	{
		State = FText::Format(LOCTEXT("Downed", "Downed {0}"), DLFormatSeconds(ReviveLeft, false));
	}
	else if (Life == 2)
	{
		State = LOCTEXT("Fallen", "Fallen");
	}
	bool bFar = !Pawn;
	if (Pawn)
	{
		const APawn* MyPawn = GetOwningPlayerPawn();
		bFar = MyPawn && FVector::Dist(MyPawn->GetActorLocation(), Pawn->GetActorLocation()) > OutOfRangeMeters * 100.f;
	}
	SetRenderOpacity(bFar ? OutOfRangeOpacity : 1.f);
	if (StateText)
	{
		StateText->SetText(State);
		StateText->SetVisibility(State.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

FReply UDLPartyMemberWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	APlayerState* PS = Member.Get();
	if (!PS)
	{
		return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
	}
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetOwningPlayer()))
		{
			H->SetHUDTarget(PS->GetPawn()); // target frame only: there is no friendly gameplay target yet (Server_SetTarget takes hostiles)
		}
		return FReply::Handled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OnOpenPlayerMenu(PS, MouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

// ============================================================================= party / alliance frames

void UDLPartyFramesWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (!DLHUDAdapters::BindPartiesChanged(this, this, GET_FUNCTION_NAME_CHECKED(UDLPartyFramesWidget, HandlePartiesChanged)))
	{
		// GameState not replicated yet on a fresh join: retry for a few seconds.
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(BindRetry, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (DLHUDAdapters::BindPartiesChanged(this, this, GET_FUNCTION_NAME_CHECKED(UDLPartyFramesWidget, HandlePartiesChanged)))
				{
					GetWorld()->GetTimerManager().ClearTimer(BindRetry);
					Rebuild();
				}
			}), 1.f, true);
		}
	}
	Rebuild();
}

void UDLPartyFramesWidget::NativeDestruct()
{
	DLHUDAdapters::UnbindPartiesChanged(this, this);
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(BindRetry); }
	Super::NativeDestruct();
}

void UDLPartyFramesWidget::HandlePartiesChanged()
{
	Rebuild();
}

TSubclassOf<UDLPartyMemberWidget> UDLPartyFramesWidget::ResolveMemberClass()
{
	if (MemberClass)
	{
		return MemberClass;
	}
	if (!FallbackMemberClass)
	{
		static const TCHAR* Path = TEXT("/Game/UI/HUD/WBP_PartyMember.WBP_PartyMember_C");
		FallbackMemberClass = TSoftClassPtr<UDLPartyMemberWidget>(FSoftObjectPath(Path)).LoadSynchronous();
		if (!FallbackMemberClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("[DLHUD] party frames: no member widget (MemberClass empty and %s missing)"), Path);
		}
	}
	return FallbackMemberClass;
}

UDLPartyMemberWidget* UDLPartyFramesWidget::GetPooled(int32 Index, UPanelWidget* Parent)
{
	const TSubclassOf<UDLPartyMemberWidget> Class = ResolveMemberClass();   // hud_round2
	while (Pool.Num() <= Index && Class)
	{
		Pool.Add(CreateWidget<UDLPartyMemberWidget>(this, Class));
	}
	UDLPartyMemberWidget* W = Pool.IsValidIndex(Index) ? Pool[Index].Get() : nullptr;
	if (W && Parent && W->GetParent() != Parent)
	{
		Parent->AddChild(W); // AddChild re-parents
	}
	return W;
}

void UDLPartyFramesWidget::Rebuild()
{
	APlayerController* PC = GetOwningPlayer();
	APlayerState* Me = PC ? PC->PlayerState.Get() : nullptr;
	int32 Used = 0;
	if (!bAlliance)
	{
		for (APlayerState* PS : DLHUDAdapters::GetPartyOthers(Me))
		{
			if (UDLPartyMemberWidget* W = GetPooled(Used++, MemberList))
			{
				W->SetMember(PS, false);
				W->SetVisibility(ESlateVisibility::Visible);
			}
		}
	}
	else
	{
		UPanelWidget* Groups[] = { Group1, Group2, Group3 };
		const TArray<TArray<APlayerState*>> Others = DLHUDAdapters::GetAllianceOtherParties(Me);
		for (int32 g = 0; g < Others.Num() && g < 3; ++g)
		{
			for (APlayerState* PS : Others[g])
			{
				if (UDLPartyMemberWidget* W = GetPooled(Used++, Groups[g]))
				{
					W->SetMember(PS, true);
					W->SetVisibility(ESlateVisibility::Visible);
				}
			}
		}
	}
	for (int32 i = Used; i < Pool.Num(); ++i)
	{
		Pool[i]->SetMember(nullptr, bAlliance);
		Pool[i]->SetVisibility(ESlateVisibility::Collapsed);
	}
	NumShown = Used;
	RefreshVisibility();
}

void UDLPartyFramesWidget::NativeEditModeChanged(bool /*bEditing*/)
{
	// In edit mode an empty party still shows its outline (base class) so it can be placed.
}

#undef LOCTEXT_NAMESPACE
