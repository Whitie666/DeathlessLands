// DeathlessLands - see header.

#include "HUD/DLActionBarWidget.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "HUD/DLHUDAdapters.h"
#include "HUD/DLHUDBar.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "Characters/DLHeroCharacter.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Characters/DLHeroCharacter.h"
#include "Abilities/DLSkillComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Components/ProgressBar.h"
#include "RedUltimates/DLRedUltimateComponent.h"   // boss_ultimates
#include "RedUltimates/DLRedUltimateLibrary.h"     // boss_ultimates

#define LOCTEXT_NAMESPACE "DLHUDBar"

namespace DLActionBarPrivate
{
	static const FName P_Texture(TEXT("Texture"));
	static const FName P_Sweep(TEXT("Sweep"));
	static const FName P_Dim(TEXT("Dim"));
	static const FName P_Grey(TEXT("Grey"));
	static const FName P_NoMana(TEXT("NoMana"));
	static const FName P_Glow(TEXT("GlowColor"));
	static constexpr float BindingCheckSeconds = 0.5f;

	static FGameplayTag ChannelingTag()
	{
		// Defined by core-systems (DLCoreTypes). Looked up by name so the HUD does not depend on that pack.
		static FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Channeling"), /*ErrorIfNotFound*/ false);
		return Tag;
	}

	static FString Leaf(const FGameplayTag& Tag)
	{
		FString S = Tag.ToString();
		int32 Dot = INDEX_NONE;
		return S.FindLastChar(TEXT('.'), Dot) ? S.RightChop(Dot + 1) : S;
	}
}

// ============================================================================= slot

void UDLActionSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();
	IconMID = Icon ? Icon->GetDynamicMaterial() : nullptr;
}

void UDLActionSlotWidget::SetKeyGlyph(const FSlateBrush* Brush)
{
	if (!KeyGlyph)
	{
		return;
	}
	if (Brush)
	{
		KeyGlyph->SetBrush(*Brush);
		KeyGlyph->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		KeyGlyph->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UDLActionSlotWidget::SetView(const FDLActionSlotView& View, const FDLHUDElementLayout& Layout)
{
	using namespace DLActionBarPrivate;
	if (!IconMID && Icon)
	{
		IconMID = Icon->GetDynamicMaterial(); // SetView can run before NativeConstruct
	}
	const bool bIconChanged = View.Icon != AppliedIcon;
	const bool bCooling = View.CooldownRemaining > 0.f;
	if (bWasCooling && !bCooling && !View.bEmpty)
	{
		OnBecameReady();
	}
	bWasCooling = bCooling;
	Current = View;

	// Empty slots: "+" or hidden (Hidden keeps the grid cell so the bar keeps its shape)
	if (View.bEmpty)
	{
		Icon->SetVisibility(ESlateVisibility::Hidden);
		if (EmptyPlus) { EmptyPlus->SetVisibility(Layout.bShowEmptySlots ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
		if (CooldownText) { CooldownText->SetVisibility(ESlateVisibility::Collapsed); }
		if (ActiveText) { ActiveText->SetVisibility(ESlateVisibility::Collapsed); }
		if (CountText) { CountText->SetVisibility(ESlateVisibility::Collapsed); }
		if (Glow) { Glow->SetVisibility(ESlateVisibility::Collapsed); }
		SetRenderOpacity(Layout.bShowEmptySlots ? 1.f : 0.f);
	}
	else
	{
		SetRenderOpacity(1.f);
		Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (EmptyPlus) { EmptyPlus->SetVisibility(ESlateVisibility::Collapsed); }
		if (IconMID)
		{
			if (bIconChanged) { IconMID->SetTextureParameterValue(P_Texture, View.Icon); AppliedIcon = View.Icon; }
			IconMID->SetScalarParameterValue(P_Sweep, View.CooldownDuration > 0.f ? FMath::Clamp(View.CooldownRemaining / View.CooldownDuration, 0.f, 1.f) : 0.f);
			IconMID->SetScalarParameterValue(P_Dim, View.bLocked ? 0.35f : 0.f);
			IconMID->SetScalarParameterValue(P_Grey, View.bBlocked ? 1.f : 0.f);
			IconMID->SetScalarParameterValue(P_NoMana, View.bNotEnoughMana ? 1.f : 0.f);
		}
		if (Glow)
		{
			Glow->SetColorAndOpacity(View.bPairedUltimate ? RimPaired : View.ElementColor);   // paired ultimate: rose-gold glow
			Glow->SetVisibility(bCooling ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
		if (Rim)
		{
			const FLinearColor UltRim = View.bRedUltimate ? (RimRedUltimate.A > 0.f ? RimRedUltimate : UDLRedUltimateLibrary::GetRedUltimateColor()) : RimUltimate; // boss_ultimates
			Rim->SetColorAndOpacity(View.bActive ? RimActive : (View.bNotEnoughMana ? RimNoMana : (View.bPairedUltimate ? RimPaired : (View.bUltimate ? UltRim : RimNormal))));
		}
		if (PartnerText)
		{
			const bool bShowPartner = View.bPairedUltimate && !View.PartnerName.IsEmpty();
			PartnerText->SetVisibility(bShowPartner ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShowPartner) { PartnerText->SetText(View.PartnerName); PartnerText->SetColorAndOpacity(FSlateColor(RimPaired)); }
		}
		if (CooldownText)
		{
			const bool bShow = bCooling && Layout.bShowCooldownNumbers;
			CooldownText->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShow) { CooldownText->SetText(DLFormatSeconds(View.CooldownRemaining)); }
		}
		if (ActiveText)
		{
			const bool bShow = View.ActiveRemaining > 0.f;
			ActiveText->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShow) { ActiveText->SetText(FText::Format(LOCTEXT("Active", "active {0}s"), FText::AsNumber(FMath::CeilToInt(View.ActiveRemaining)))); }
		}
		if (CountText)
		{
			CountText->SetVisibility(View.Count >= 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (View.Count >= 0) { CountText->SetText(FText::AsNumber(View.Count)); }
		}
		// boss_ultimates: red ultimate meter + upgrade pips (both optional widgets)
		if (MeterBar)
		{
			MeterBar->SetVisibility(View.bUltimate ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			MeterBar->SetPercent(FMath::Clamp(View.UltimateMeter, 0.f, 1.f));
			MeterBar->SetFillColorAndOpacity(View.bRedUltimate ? UDLRedUltimateLibrary::GetRedUltimateColor() : RimUltimate);
		}
		if (UpgradePips)
		{
			UpgradePips->SetVisibility(View.bRedUltimate ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (View.bRedUltimate)
			{
				FString Pips;
				for (int32 p = 0; p < 5; ++p) { Pips += p < View.RedUpgradeCount ? TEXT("\x25C6") : TEXT("\x25C7"); }
				UpgradePips->SetText(FText::FromString(Pips));
				UpgradePips->SetColorAndOpacity(FSlateColor(UDLRedUltimateLibrary::GetRedUltimateColor()));
			}
		}
	}
	if (KeyText)
	{
		KeyText->SetVisibility(Layout.bShowKeyLabels && !View.KeyLabel.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		KeyText->SetText(View.KeyLabel);
	}
}

void UDLActionSlotWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseEnter(Geometry, MouseEvent);
	if (Current.bRedUltimate) // boss_ultimates: signature + upgrades tooltip (built on hover only)
	{
		const APlayerController* PC = GetOwningPlayer();
		SetToolTipText(UDLRedUltimateLibrary::BuildSlotTooltip(PC ? PC->PlayerState : nullptr));
	}
	OnHoverChanged(true, Current);
}

FReply UDLActionSlotWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (Current.bRedUltimate && MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		const APlayerController* PC = GetOwningPlayer();
		if (UDLRedUltimateComponent* Red = UDLRedUltimateComponent::FindFor(PC ? PC->PlayerState : nullptr))
		{
			Red->ToggleOmenPanel();
			return FReply::Handled();
		}
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

void UDLActionSlotWidget::NativeOnMouseLeave(const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseLeave(MouseEvent);
	OnHoverChanged(false, Current);
}

// ============================================================================= bar

int32 UDLActionBarWidget::GetSlotCount() const
{
	switch (Kind)
	{
	case EDLActionBarKind::Relics: return 8;
	case EDLActionBarKind::Potion: return 1;
	default: return 12;
	}
}

int32 UDLActionBarWidget::InputIdForSlot(int32 Index) const
{
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	switch (Kind)
	{
	case EDLActionBarKind::Relics: return S->RelicInputIdBase + Index;
	case EDLActionBarKind::Potion: return S->PotionInputId;
	default:
		// R5: show what the key really fires (pack skill, else the prototype slot spec on PrototypeSkillInputBase + slot).
		if (const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetOwningPlayerPawn()))
		{
			const int32 Routed = Hero->ResolveSkillBarInputId(Index);
			if (Routed != INDEX_NONE)
			{
				return Routed;
			}
		}
		return S->SkillInputIdBase + Index;
	}
}

FName UDLActionBarWidget::MappingNameForSlot(int32 Index, bool bGamepad) const
{
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	FString Name;
	switch (Kind)
	{
	case EDLActionBarKind::Relics: Name = FString::Format(*S->RelicMappingFormat, { FString::FromInt(Index + 1) }); break;
	case EDLActionBarKind::Potion: Name = S->PotionMappingName.ToString(); break;
	default: Name = FString::Format(*S->SkillMappingFormat, { FString::Printf(TEXT("%02d"), Index + 1) }); break;
	}
	return FName(bGamepad ? Name + TEXT(".Pad") : Name);
}

FText UDLActionBarWidget::KeyLabelForSlot(int32 Index, bool bGamepad, const FSlateBrush*& OutGlyph) const
{
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	const ULocalPlayer* LP = GetOwningLocalPlayer();
	const FName MappingName = MappingNameForSlot(Index, bGamepad);
	const FText Key = DLHUDAdapters::GetKeyLabel(LP, MappingName, bGamepad ? &OutGlyph : nullptr);
	if (Key.IsEmpty())
	{
		return Key;
	}
	// Live layer prefix from Settings > Keybinds in the pad family's names ("L1 +", "ZL +"); the HUD settings texts
	// are the fallback when the keybind data is missing.
	const FText LiveLayer = DLHUDAdapters::GetLayerPrefix(LP, MappingName);
	if (bGamepad)
	{
		// Cross-hotbar: the layer you hold, then the face button (glyph next to it when we have one)
		const FText Layer = !LiveLayer.IsEmpty() ? LiveLayer
			: Kind == EDLActionBarKind::Relics ? S->PadLayerRelics
			: Kind == EDLActionBarKind::Potion ? FText::GetEmpty()
			: (Index < 8 ? S->PadLayerSkillsLow : S->PadLayerSkillsHigh);
		return Layer.IsEmpty() ? Key : FText::Format(LOCTEXT("PadKey", "{0} {1}"), Layer, OutGlyph ? FText::GetEmpty() : Key);
	}
	if (Kind == EDLActionBarKind::Relics)
	{
		// Compact ⇧ glyph while the relic modifier is Shift; the rebound key's name ("Ctrl +") otherwise.
		if (!LiveLayer.IsEmpty() && !DLHUDAdapters::IsRelicModifierShift(LP))
		{
			return FText::Format(LOCTEXT("RelicKeyRebound", "{0} {1}"), LiveLayer, Key);
		}
		return FText::Format(LOCTEXT("RelicKey", "{0}{1}"), RelicModifierPrefix, Key);
	}
	return Key;
}

void UDLActionBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BuildSlots();
}

void UDLActionBarWidget::NativeDestruct()
{
	Unbind();
	if (UDLHUDSubsystem* H = GetHUD())
	{
		H->OnPotionCountChanged.RemoveDynamic(this, &UDLActionBarWidget::HandlePotionCount);
	}
	Super::NativeDestruct();
}

void UDLActionBarWidget::ApplyLayout(const FDLHUDElementLayout& Layout)
{
	const bool bGridChanged = Layout.Columns != CurrentLayout.Columns || Layout.SlotSpacing != CurrentLayout.SlotSpacing || Slots.Num() == 0;
	Super::ApplyLayout(Layout);
	if (TitleTab)
	{
		TitleTab->SetVisibility(Layout.bShowFrame ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bGridChanged)
	{
		BuildSlots();
	}
	for (int32 i = 0; i < Slots.Num() && i < Bindings.Num(); ++i)
	{
		Slots[i]->SetView(Bindings[i].View, CurrentLayout);
	}
}

bool UDLActionBarWidget::WantsContentVisible() const
{
	if (Kind != EDLActionBarKind::Relics || CurrentLayout.bShowEmptySlots)
	{
		return true;
	}
	// A relic bar with empty slots hidden and no relics equipped takes no space
	return Bindings.ContainsByPredicate([](const FSlotBinding& B) { return !B.View.bEmpty; });
}

void UDLActionBarWidget::BuildSlots()
{
	if (!SlotGrid || !SlotClass)
	{
		return;
	}
	const int32 Count = GetSlotCount();
	if (Slots.Num() != Count)
	{
		SlotGrid->ClearChildren();
		Slots.Reset();
		for (int32 i = 0; i < Count; ++i)
		{
			const bool bUlt = Kind == EDLActionBarKind::Skills && i == Count - 1 && UltimateSlotClass;
			Slots.Add(CreateWidget<UDLActionSlotWidget>(this, bUlt ? UltimateSlotClass : SlotClass));
		}
		Bindings.SetNum(Count);
	}
	SlotGrid->ClearChildren();
	const int32 Columns = CurrentLayout.Columns > 0 ? FMath::Min(CurrentLayout.Columns, Count) : Count;
	SlotGrid->SetSlotPadding(FMargin(CurrentLayout.SlotSpacing * 0.5f));
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		// royal_borders_v4: a UniformGridSlot defaults to Left/Top, so each slot sat in the top-left corner of its cell
		// and the frame looked shifted against the slots. Centre every slot in its cell.
		if (UUniformGridSlot* GridSlot = SlotGrid->AddChildToUniformGrid(Slots[i], i / Columns, i % Columns))
		{
			GridSlot->SetHorizontalAlignment(HAlign_Center);
			GridSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
}

void UDLActionBarWidget::NativeHeroChanged(APawn* /*Hero*/, UAbilitySystemComponent* ASC)
{
	Unbind();
	if (UDLHUDSubsystem* H = GetHUD())
	{
		H->OnPotionCountChanged.AddUniqueDynamic(this, &UDLActionBarWidget::HandlePotionCount);
	}
	UWorld* World = GetWorld();
	if (!ASC || !World)
	{
		for (FSlotBinding& B : Bindings) { B = FSlotBinding(); }
		ApplyLayout(CurrentLayout);
		return;
	}
	BoundASC = ASC;
	for (const FGameplayTag& Tag : { DLHUDTags::State_Charging.GetTag(), DLHUDTags::State_AnimLocked.GetTag(), DLActionBarPrivate::ChannelingTag() })
	{
		if (Tag.IsValid())
		{
			TagHandles.Emplace(Tag, ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &UDLActionBarWidget::OnLockTagChanged));
		}
	}
	EffectAddedHandle = ASC->OnActiveGameplayEffectAddedDelegateToSelf.AddUObject(this, &UDLActionBarWidget::OnEffectAdded);
	World->GetTimerManager().SetTimer(BindingTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { RefreshBindings(); }),
		DLActionBarPrivate::BindingCheckSeconds, true);
	RefreshBindings();
}

void UDLActionBarWidget::Unbind()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindingTimer);
		World->GetTimerManager().ClearTimer(FastTimer);
	}
	if (UAbilitySystemComponent* ASC = BoundASC.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& H : TagHandles)
		{
			ASC->RegisterGameplayTagEvent(H.Key, EGameplayTagEventType::NewOrRemoved).Remove(H.Value);
		}
		ASC->OnActiveGameplayEffectAddedDelegateToSelf.Remove(EffectAddedHandle);
	}
	TagHandles.Reset();
	EffectAddedHandle.Reset();
	BoundASC.Reset();
	bLocked = false;
}

bool UDLActionBarWidget::RefreshBindings()
{
	UAbilitySystemComponent* ASC = BoundASC.Get();
	UDLHUDSubsystem* H = GetHUD();
	if (!ASC || !H)
	{
		return false;
	}
	const bool bGamepad = DLHUDAdapters::IsUsingGamepad(GetOwningLocalPlayer());
	const bool bDeviceChanged = bGamepad != bGamepadPrompts;
	bGamepadPrompts = bGamepad;
	bool bChanged = bDeviceChanged;

	Bindings.SetNum(GetSlotCount());
	for (int32 i = 0; i < Bindings.Num(); ++i)
	{
		FSlotBinding& B = Bindings[i];
		const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromInputID(InputIdForSlot(i));
		const FGameplayAbilitySpecHandle Handle = Spec ? Spec->Handle : FGameplayAbilitySpecHandle();
		if (Handle != B.Handle)
		{
			bChanged = true;
			B.Handle = Handle;
			B.View = FDLActionSlotView();
			if (Spec && Spec->Ability)
			{
				FGameplayTagContainer Tags = Spec->Ability->GetAssetTags();
				Tags.AppendTags(Spec->GetDynamicSpecSourceTags()); // relic items can tag the spec on grant
				B.AbilityId = UDLHUDSubsystem::FindAbilityIdTag(Tags);
				const FString LeafName = DLActionBarPrivate::Leaf(B.AbilityId);
				B.ActiveTag = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Active.") + LeafName)), false);
				B.View.bEmpty = false;
				B.View.AbilityId = B.AbilityId;
				B.View.bUltimate = B.AbilityId.MatchesTag(DLHUDTags::Ability_Ultimate) || (Kind == EDLActionBarKind::Skills && i == ADLHeroCharacter::SlotUltimate); // R5: R is the ultimate key (9 = legendary spell)
				B.View.bPairedUltimate = LeafName == TEXT("Paired") || LeafName == TEXT("PairedUltimate");
				if (const FDLHUDAbilityIconRow* Row = H->FindAbilityIcon(B.AbilityId))
				{
					B.View.DisplayName = Row->DisplayName;
					B.View.Icon = Row->Icon.LoadSynchronous(); // only when the bar's contents change
					B.View.ElementColor = H->GetElementColor(Row->Element);
				}
				else
				{
					B.View.DisplayName = DLLoc::T(LeafName);   // localization_sk
					UE_LOG(LogDLHUD, Verbose, TEXT("No DT_HUDAbilityIcons row for %s"), *B.AbilityId.ToString());
				}
			}
			else
			{
				B.AbilityId = FGameplayTag();
				B.ActiveTag = FGameplayTag();
			}
		}
		// Key labels: cheap, and catch rebinds and keyboard <-> pad switches without extra delegates
		const FSlateBrush* Glyph = nullptr;
		const FText Label = KeyLabelForSlot(i, bGamepad, Glyph);
		if (!Label.EqualTo(B.View.KeyLabel) || bDeviceChanged)
		{
			B.View.KeyLabel = Label;
			if (Slots.IsValidIndex(i)) { Slots[i]->SetKeyGlyph(Glyph); }
			bChanged = true;
		}
		if (Kind == EDLActionBarKind::Potion)
		{
			B.View.Count = H->GetPotionCount();
			if (!B.Handle.IsValid())
			{
				// No potion ability at PotionInputId yet: the slot still shows the quick-slot potion count.
				const bool bWasEmpty = B.View.bEmpty;
				B.View.bEmpty = B.View.Count <= 0;
				bChanged |= bWasEmpty != B.View.bEmpty;
			}
		}
	}
	RefreshDynamic(); // also pushes the views
	if (bChanged)
	{
		RefreshVisibility();
	}
	return bChanged;
}

void UDLActionBarWidget::RefreshDynamic()
{
	UAbilitySystemComponent* ASC = BoundASC.Get();
	UWorld* World = GetWorld();
	if (!ASC || !World)
	{
		return;
	}
	const FGameplayAbilityActorInfo* ActorInfo = ASC->AbilityActorInfo.Get();
	bool bAnyRunning = false;

	// Paired ultimate: while an eligible partner is close the ultimate slot casts the paired ultimate (rose-gold glow +
	// partner name). The candidate is the owning client's 4 Hz prediction (UDLPairedUltimateComponent::CandidateTick).
	const APlayerController* PairedPC = GetOwningPlayer();
	const UDLPairedUltimateComponent* PairedComp = (Kind == EDLActionBarKind::Skills && PairedPC) ? UDLPairedUltimateComponent::FindFor(PairedPC->PlayerState) : nullptr;
	// Only while the meter is full: TryPairedUltimateInput refuses below 1 and R then casts the normal ultimate.
	const UDLSkillComponent* PairedBarSkills = PairedComp ? UDLSkillComponent::FindFor(PairedPC->PlayerState) : nullptr;
	const APawn* PairedCandidate = (PairedComp && PairedBarSkills && PairedBarSkills->GetUltimateCharge() >= 1.f) ? PairedComp->GetCandidate() : nullptr;
	const APlayerState* PairedCandidatePS = PairedCandidate ? PairedCandidate->GetPlayerState() : nullptr;

	for (int32 i = 0; i < Bindings.Num(); ++i)
	{
		FSlotBinding& B = Bindings[i];
		FDLActionSlotView& V = B.View;
		V.bLocked = bLocked;
		if (Kind == EDLActionBarKind::Skills && InputIdForSlot(i) == ADLHeroCharacter::SlotUltimate)
		{
			V.bPairedUltimate = PairedCandidatePS != nullptr;
			V.PartnerName = PairedCandidatePS ? FText::FromString(PairedCandidatePS->GetPlayerName()) : FText::GetEmpty();
			// boss_ultimates: red ultimate slot state (meter, pips); the meter keeps the fast refresh running until full.
			const APlayerController* BarPC = GetOwningPlayer();
			const UDLSkillComponent* BarSkills = BarPC ? UDLSkillComponent::FindFor(BarPC->PlayerState) : nullptr;
			const FName UltSkill = BarSkills ? BarSkills->GetSkillInSlot(UDLSkillComponent::UltimateInput) : NAME_None;
			V.bRedUltimate = UDLRedUltimateLibrary::IsRedUltimateSkill(UltSkill);
			V.UltimateMeter = BarSkills ? BarSkills->GetUltimateCharge() : 0.f;
			V.RedUpgradeCount = 0;
			if (V.bRedUltimate)
			{
				for (const FDLCardPick& Pick : BarSkills->GetPicks()) { V.RedUpgradeCount += Pick.Skill == UltSkill && Pick.CardRow.ToString().StartsWith(TEXT("UPG_")) ? 1 : 0; }
			}
			bAnyRunning |= BarSkills && !V.bEmpty && V.UltimateMeter < 1.f;
		}
		if (!B.Handle.IsValid() || !ActorInfo)
		{
			V.CooldownRemaining = V.CooldownDuration = V.ActiveRemaining = 0.f;
		}
		else if (const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(B.Handle))
		{
			const UGameplayAbility* Ability = Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get();
			if (Ability)
			{
				// Its OWN cooldown only (no global cooldown exists in this game)
				float Rem = 0.f, Dur = 0.f;
				Ability->GetCooldownTimeRemainingAndDuration(B.Handle, ActorInfo, Rem, Dur);
				V.CooldownRemaining = Rem;
				V.CooldownDuration = Dur;
				V.bNotEnoughMana = !Ability->CheckCost(B.Handle, ActorInfo);
				// Stun/silence etc. While locked, the lock tags would also fail this check, so only test when not locked.
				V.bBlocked = !bLocked && !Ability->DoesAbilitySatisfyTagRequirements(*ASC);
			}
			V.ActiveRemaining = 0.f;
			V.bActive = Spec->IsActive();
			if (B.ActiveTag.IsValid() && ASC->HasMatchingGameplayTag(B.ActiveTag))
			{
				V.bActive = true;
				const TArray<float> Times = ASC->GetActiveEffectsTimeRemaining(FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(B.ActiveTag)));
				for (const float T : Times) { V.ActiveRemaining = FMath::Max(V.ActiveRemaining, T); }
			}
			bAnyRunning |= V.CooldownRemaining > 0.f || V.ActiveRemaining > 0.f;
		}
		if (Slots.IsValidIndex(i))
		{
			Slots[i]->SetView(V, CurrentLayout);
		}
	}

	FTimerManager& TM = World->GetTimerManager();
	if (bAnyRunning && !TM.IsTimerActive(FastTimer))
	{
		const float Hz = FMath::Clamp(UDLHUDSettings::Get()->CooldownRefreshHz, 2.f, 30.f);
		TM.SetTimer(FastTimer, FTimerDelegate::CreateUObject(this, &UDLActionBarWidget::RefreshDynamic), 1.f / Hz, true);
	}
	else if (!bAnyRunning && TM.IsTimerActive(FastTimer))
	{
		TM.ClearTimer(FastTimer);
	}
}

void UDLActionBarWidget::OnLockTagChanged(const FGameplayTag /*Tag*/, int32 /*Count*/)
{
	UAbilitySystemComponent* ASC = BoundASC.Get();
	if (!ASC)
	{
		return;
	}
	FGameplayTagContainer Locks;
	Locks.AddTag(DLHUDTags::State_Charging);
	Locks.AddTag(DLHUDTags::State_AnimLocked);
	if (DLActionBarPrivate::ChannelingTag().IsValid()) { Locks.AddTag(DLActionBarPrivate::ChannelingTag()); }
	bLocked = ASC->HasAnyMatchingGameplayTags(Locks);
	RefreshDynamic();
}

void UDLActionBarWidget::OnEffectAdded(UAbilitySystemComponent* /*ASC*/, const FGameplayEffectSpec& /*Spec*/, FActiveGameplayEffectHandle /*Handle*/)
{
	RefreshDynamic(); // a cooldown or buff started: start the sweep right away, not at the next 2 Hz check
}

void UDLActionBarWidget::HandlePotionCount(int32 Count)
{
	if (Kind == EDLActionBarKind::Potion && Bindings.Num() > 0)
	{
		Bindings[0].View.Count = Count;
		bool bEmptyChanged = false;
		if (!Bindings[0].Handle.IsValid())
		{
			const bool bWasEmpty = Bindings[0].View.bEmpty;
			Bindings[0].View.bEmpty = Count <= 0;
			bEmptyChanged = bWasEmpty != Bindings[0].View.bEmpty;
		}
		if (Slots.Num() > 0) { Slots[0]->SetView(Bindings[0].View, CurrentLayout); }
		if (bEmptyChanged) { RefreshVisibility(); }
	}
}

void UDLActionBarWidget::NativeEditModeChanged(bool bEditing)
{
	// Make empty bars visible while placing them
	if (bEditing)
	{
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			FDLHUDElementLayout L = CurrentLayout;
			L.bShowEmptySlots = true;
			Slots[i]->SetView(Bindings.IsValidIndex(i) ? Bindings[i].View : FDLActionSlotView(), L);
		}
	}
	else
	{
		ApplyLayout(CurrentLayout);
	}
}

#undef LOCTEXT_NAMESPACE
