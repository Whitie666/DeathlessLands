// DeathlessLands - see header.

#include "HUD/DLVitalsWidget.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Animation/WidgetAnimation.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Characters/DLHeroCharacter.h"
#include "HUD/DLHeroPortrait.h"            // hud_round2
#include "Engine/TextureRenderTarget2D.h"
#include "UI/DLRoyalSlateStyle.h"          // hud_round2
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/IConsoleManager.h"

#define LOCTEXT_NAMESPACE "DLHUDVitals"

// ============================================================================= Vitals

namespace DLVitalsHeroFrame
{
	static TAutoConsoleVariable<int32> CVarHeroFrame(TEXT("dl.HUD.HeroFrame"), 1,
		TEXT("hud_round2: 1 = vitals show the hero frame (portrait, name, level badge); 0 = bars only. Takes effect on the next HUD build."), ECVF_Default);
	static constexpr float PortraitSize = 78.f;
	static constexpr float BarWidth = 330.f;
}

void UDLVitalsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (DLVitalsHeroFrame::CVarHeroFrame.GetValueOnGameThread() != 0)
	{
		BuildHeroFrame();
	}
}

void UDLVitalsWidget::BuildHeroFrame()
{
	using namespace DLVitalsHeroFrame;
	// Runs before the Slate widgets exist, so the tree can be rearranged freely:
	//   DL_Root (Overlay) > [Frame] [Row: Portrait | Column(Name + XPText, HP, MP, XP)] [EditOverlay] [ResizeHandle]
	UPanelWidget* Root = WidgetTree ? Cast<UPanelWidget>(WidgetTree->RootWidget) : nullptr;
	UWidget* Column = HealthBar;
	while (Column && Column->GetParent() && Column->GetParent() != Root) { Column = Column->GetParent(); }
	UVerticalBox* Bars = Cast<UVerticalBox>(Column);
	if (!Root || !Bars || Bars->GetParent() != Root)
	{
		return;   // unknown WBP shape: keep the plain vitals
	}
	const int32 Index = Root->GetChildIndex(Bars);
	FMargin RowPadding(34.f, 14.f);
	if (const UOverlaySlot* Old = Cast<UOverlaySlot>(Bars->Slot)) { RowPadding = Old->GetPadding(); }
	RowPadding.Left = FMath::Min<float>(RowPadding.Left, 20.f);   // the portrait takes the left edge
	Root->RemoveChildAt(Index);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DL_HeroFrameRow"));
	Root->InsertChildAt(Index, Row);
	if (UOverlaySlot* RowSlot = Cast<UOverlaySlot>(Row->Slot))
	{
		RowSlot->SetPadding(RowPadding);
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
		RowSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// Portrait disc with the level badge on its lower right.
	USizeBox* PortraitBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DL_PortraitBox"));
	PortraitBox->SetWidthOverride(PortraitSize);
	PortraitBox->SetHeightOverride(PortraitSize);
	UOverlay* PortraitStack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("DL_PortraitStack"));
	PortraitBox->AddChild(PortraitStack);
	PortraitImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("DL_Portrait"));
	PortraitImage->SetBrush(UDLHeroPortrait::MakeRoundBrush(nullptr, PortraitSize, 2.5f));
	if (UOverlaySlot* S = PortraitStack->AddChildToOverlay(PortraitImage)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }

	UBorder* Badge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DL_LevelBadge"));
	FSlateBrush BadgeBrush;
	BadgeBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	BadgeBrush.TintColor = FSlateColor(FLinearColor(0.025f, 0.008f, 0.06f, 0.96f));
	BadgeBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(11.f, 11.f, 11.f, 11.f), FSlateColor(DLRoyalSlate::Gold()), 1.5f);
	BadgeBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	Badge->SetBrush(BadgeBrush);
	Badge->SetPadding(FMargin(7.f, 1.f));
	Badge->SetHorizontalAlignment(HAlign_Center);
	Badge->SetVerticalAlignment(VAlign_Center);
	LevelBadgeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DL_LevelBadgeText"));
	LevelBadgeText->SetFont(DLRoyalSlate::TitleFont(12));
	LevelBadgeText->SetColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()));
	LevelBadgeText->SetText(FText::FromString(TEXT("1")));
	Badge->SetContent(LevelBadgeText);
	if (UOverlaySlot* S = PortraitStack->AddChildToOverlay(Badge))
	{
		S->SetHorizontalAlignment(HAlign_Right);
		S->SetVerticalAlignment(VAlign_Bottom);
		S->SetPadding(FMargin(0.f, 0.f, -4.f, -2.f));
	}
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(PortraitBox))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}

	// Bars column: name line on top (name left, "Lv N · x %" right), bars narrower so the frame stays compact.
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Bars))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DL_NameLine"));
	HeroNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DL_HeroName"));
	HeroNameText->SetFont(DLRoyalSlate::TitleFont(14, 40));
	HeroNameText->SetColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()));
	HeroNameText->SetText(FText::GetEmpty());
	if (UHorizontalBoxSlot* S = NameLine->AddChildToHorizontalBox(HeroNameText))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Bottom);
	}
	if (XPText && XPText->GetParent() == Bars)
	{
		Bars->RemoveChild(XPText);
		if (UHorizontalBoxSlot* S = NameLine->AddChildToHorizontalBox(XPText))
		{
			S->SetVerticalAlignment(VAlign_Bottom);
			S->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		}
	}
	Bars->InsertChildAt(0, NameLine);
	if (UVerticalBoxSlot* S = Cast<UVerticalBoxSlot>(NameLine->Slot)) { S->SetPadding(FMargin(0.f, 0.f, 0.f, 3.f)); }

	for (UImage* Bar : { HealthBar.Get(), ManaBar.Get(), XPBar.Get() })
	{
		// Bar image > Overlay > SizeBox (fixed 440 wide in the WBP)
		USizeBox* Box = Bar && Bar->GetParent() ? Cast<USizeBox>(Bar->GetParent()->GetParent()) : nullptr;
		if (Box) { Box->SetWidthOverride(BarWidth); }
	}
	bHeroFrame = true;
}

void UDLVitalsWidget::RefreshHeroIdentity()
{
	if (!bHeroFrame) { return; }
	const ADLCharacterBase* Hero = Cast<ADLCharacterBase>(GetOwningPlayerPawn());
	const FString Name = Hero ? Hero->GetDisplayName() : FString();
	if (HeroNameText && Name != ShownHeroName)
	{
		ShownHeroName = Name;
		HeroNameText->SetText(FText::FromString(Name));
	}
	const int32 Level = Hero ? Hero->GetCharacterLevel() : 1;
	if (LevelBadgeText && Level != ShownBadgeLevel)
	{
		ShownBadgeLevel = Level;
		LevelBadgeText->SetText(FText::AsNumber(Level));
	}
}

void UDLVitalsWidget::NativeConstruct()
{
	Super::NativeConstruct();
	Health.Init(HealthBar, HealthColorA, HealthColorB);
	Mana.Init(ManaBar, ManaColorA, ManaColorB);
	XP.Init(XPBar, XPColorA, XPColorB);
	XP.LagDelay = 0.f; // XP fills, never drains
	RefreshAll(true);
	// playtest_8dec: hero XP lives on ADLHeroCharacter (replicated int), not in the attribute set.
	if (!UDLHUDSettings::Get()->XPAttribute.IsValid())
	{
		if (XPBar) { XPBar->SetVisibility(ESlateVisibility::HitTestInvisible); }
		LastHeroXP = LastHeroLevel = -1;   // the bar material exists now: push the value again on the first poll
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(HeroXPTimer, this, &UDLVitalsWidget::PollHeroXP, 0.25f, true, 0.f);
		}
	}
}

void UDLVitalsWidget::PollHeroXP()
{
	RefreshHeroXP(false);
	RefreshHeroIdentity();   // hud_round2: name arrives by replication after spawn, level changes on level-up
}

bool UDLVitalsWidget::RefreshHeroXP(bool bForce)
{
	const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetOwningPlayerPawn());
	if (!Hero) { return false; }
	const int32 CurXP = Hero->GetXP();
	const int32 Level = Hero->GetCharacterLevel();
	if (!bForce && CurXP == LastHeroXP && Level == LastHeroLevel) { return true; }
	const bool bLevelUp = LastHeroLevel >= 0 && Level != LastHeroLevel;
	LastHeroXP = CurXP;
	LastHeroLevel = Level;
	const float Frac = FMath::Clamp((float)CurXP / (float)FMath::Max(1, Hero->GetXPToNextLevel()), 0.f, 1.f);
	XP.SetFraction(this, Frac, bForce || bLevelUp);   // a level-up empties the bar at once instead of draining
	if (XPBar && !XPBar->IsVisible()) { XPBar->SetVisibility(ESlateVisibility::HitTestInvisible); }
	if (XPText)
	{
		FNumberFormattingOptions One;
		One.MinimumFractionalDigits = One.MaximumFractionalDigits = 1;
		XPText->SetText(FText::Format(LOCTEXT("XP", "Lv {0} · {1} %"), FText::AsNumber(Level), FText::AsNumber(Frac * 100.f, &One)));
	}
	return true;
}

void UDLVitalsWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(HeroXPTimer); }
	Unbind();
	Health.Stop(this);
	Mana.Stop(this);
	XP.Stop(this);
	Super::NativeDestruct();
}

void UDLVitalsWidget::NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC)
{
	Unbind();
	Bind(ASC);
	RefreshAll(true);
	// hud_round2: live portrait of the hero we play (new pawn after the free revive / possession gets a new capture).
	if (bHeroFrame && PortraitImage)
	{
		if (Hero)
		{
			if (!Portrait) { Portrait = NewObject<UDLHeroPortrait>(this); }
			UTextureRenderTarget2D* RT = Portrait->Watch(Hero, 192, 1.f);
			PortraitImage->SetBrush(UDLHeroPortrait::MakeRoundBrush(RT, DLVitalsHeroFrame::PortraitSize, 2.5f));
		}
		else if (Portrait)
		{
			Portrait->Stop();
		}
		ShownBadgeLevel = -1;
		ShownHeroName.Reset();
		RefreshHeroIdentity();
	}
}

void UDLVitalsWidget::Bind(UAbilitySystemComponent* ASC)
{
	if (!ASC)
	{
		return;
	}
	BoundASC = ASC;
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	const FGameplayAttribute Attrs[] = { S->HealthAttribute, S->MaxHealthAttribute, S->ManaAttribute, S->MaxManaAttribute,
		S->ShieldAttribute, S->XPAttribute, S->XPToNextAttribute, S->LevelAttribute };
	for (const FGameplayAttribute& A : Attrs)
	{
		if (A.IsValid())
		{
			Handles.Emplace(A, ASC->GetGameplayAttributeValueChangeDelegate(A).AddUObject(this, &UDLVitalsWidget::OnAnyAttributeChanged));
		}
	}
	if (XPBar)
	{
		// playtest_8dec: without the attribute the hero poll (PollHeroXP) fills the bar, so it stays visible.
		XPBar->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (!S->XPAttribute.IsValid()) { LastHeroXP = LastHeroLevel = -1; RefreshHeroXP(true); }
}

void UDLVitalsWidget::Unbind()
{
	if (UAbilitySystemComponent* ASC = BoundASC.Get())
	{
		for (const TPair<FGameplayAttribute, FDelegateHandle>& H : Handles)
		{
			ASC->GetGameplayAttributeValueChangeDelegate(H.Key).Remove(H.Value);
		}
	}
	Handles.Reset();
	BoundASC.Reset();
}

void UDLVitalsWidget::OnAnyAttributeChanged(const FOnAttributeChangeData& /*Data*/)
{
	RefreshAll(false);
}

void UDLVitalsWidget::RefreshAll(bool bInstant)
{
	const UAbilitySystemComponent* ASC = BoundASC.Get();
	const UDLHUDSettings* S = UDLHUDSettings::Get();
	auto Get = [ASC](const FGameplayAttribute& A) -> float
	{
		bool bFound = false;
		return (ASC && A.IsValid()) ? ASC->GetGameplayAttributeValue(A, bFound) : 0.f;
	};

	const float HP = Get(S->HealthAttribute), MaxHP = FMath::Max(Get(S->MaxHealthAttribute), 1.f);
	const float MP = Get(S->ManaAttribute), MaxMP = FMath::Max(Get(S->MaxManaAttribute), 1.f);
	const float HPFrac = ASC ? HP / MaxHP : 1.f;
	Health.SetFraction(this, HPFrac, bInstant);
	Health.SetShield(Get(S->ShieldAttribute) / MaxHP);
	Mana.SetFraction(this, ASC ? MP / MaxMP : 1.f, bInstant);

	FNumberFormattingOptions Int;
	Int.MaximumFractionalDigits = 0;
	if (HealthText) { HealthText->SetText(FText::Format(LOCTEXT("HP", "{0} / {1}"), FText::AsNumber(FMath::CeilToFloat(HP), &Int), FText::AsNumber(MaxHP, &Int))); }
	if (ManaText)   { ManaText->SetText(FText::Format(LOCTEXT("MP", "{0} / {1}"), FText::AsNumber(FMath::FloorToFloat(MP), &Int), FText::AsNumber(MaxMP, &Int))); }

	if (S->XPAttribute.IsValid())
	{
		const float Need = FMath::Max(Get(S->XPToNextAttribute), 1.f);
		const float Frac = Get(S->XPAttribute) / Need;
		XP.SetFraction(this, Frac, true);
		if (XPText)
		{
			FNumberFormattingOptions One;
			One.MinimumFractionalDigits = One.MaximumFractionalDigits = 1;
			XPText->SetText(FText::Format(LOCTEXT("XP", "Lv {0} · {1} %"), FText::AsNumber(FMath::RoundToInt(Get(S->LevelAttribute))), FText::AsNumber(Frac * 100.f, &One)));
		}
	}

	const bool bLow = ASC && HPFrac > 0.f && HPFrac < LowHealthFraction;
	if (bLow != bLowHealth)
	{
		bLowHealth = bLow;
		Health.SetPulse(bLow ? 1.f : 0.f);
		if (LowHealthAnim)
		{
			if (bLow) { PlayAnimation(LowHealthAnim, 0.f, 0); } else { StopAnimation(LowHealthAnim); }
		}
	}
}

// ============================================================================= Cast bar

void UDLCastBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	Bar.Init(CastBar, ChargeColorA, ChargeColorB);
	Bar.LagDelay = 0.f;
}

void UDLCastBarWidget::NativeDestruct()
{
	Unbind();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CastTimer);
	}
	Super::NativeDestruct();
}

void UDLCastBarWidget::NativeHeroChanged(APawn* /*Hero*/, UAbilitySystemComponent* ASC)
{
	Unbind();
	if (!ASC)
	{
		return;
	}
	BoundASC = ASC;
	for (const FGameplayTag& Tag : { DLHUDTags::Event_HUD_ChargeStart.GetTag(), DLHUDTags::Event_HUD_ChannelStart.GetTag(), DLHUDTags::Event_HUD_CastEnd.GetTag() })
	{
		Handles.Emplace(Tag, ASC->GenericGameplayEventCallbacks.FindOrAdd(Tag).AddLambda([WeakThis = TWeakObjectPtr<UDLCastBarWidget>(this), Tag](const FGameplayEventData* Payload)
		{
			if (UDLCastBarWidget* Self = WeakThis.Get())
			{
				Self->OnCastEvent(Tag, Payload);
			}
		}));
	}
}

void UDLCastBarWidget::Unbind()
{
	if (UAbilitySystemComponent* ASC = BoundASC.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& H : Handles)
		{
			if (FGameplayEventMulticastDelegate* D = ASC->GenericGameplayEventCallbacks.Find(H.Key))
			{
				D->Remove(H.Value);
			}
		}
	}
	Handles.Reset();
	BoundASC.Reset();
}

void UDLCastBarWidget::OnCastEvent(FGameplayTag EventTag, const FGameplayEventData* Payload)
{
	UWorld* World = GetWorld();
	if (!World || !Payload)
	{
		return;
	}
	if (EventTag == DLHUDTags::Event_HUD_CastEnd)
	{
		Finish(Payload->EventMagnitude > 0.5f);
		return;
	}
	bChannel = EventTag == DLHUDTags::Event_HUD_ChannelStart;
	CastDuration = FMath::Max(Payload->EventMagnitude, 0.05f);
	CastStart = World->GetTimeSeconds();
	bCasting = true;
	bFading = false;
	Bar.SetColors(bChannel ? ChannelColorA : ChargeColorA, bChannel ? ChannelColorB : ChargeColorB);
	Bar.SetFraction(this, bChannel ? 1.f : 0.f, true);

	const FGameplayTag Id = UDLHUDSubsystem::FindAbilityIdTag(Payload->InstigatorTags);
	const FDLHUDAbilityIconRow* Row = GetHUD() ? GetHUD()->FindAbilityIcon(Id) : nullptr;
	if (SpellNameText) { SpellNameText->SetText(Row ? Row->DisplayName : FText::GetEmpty()); }
	if (SpellIcon)
	{
		UTexture2D* Tex = Row ? Row->Icon.LoadSynchronous() : nullptr;
		SpellIcon->SetBrushFromTexture(Tex);
		SpellIcon->SetVisibility(Tex ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	World->GetTimerManager().SetTimer(CastTimer, FTimerDelegate::CreateUObject(this, &UDLCastBarWidget::TickCast), 1.f / 30.f, true);
	RefreshVisibility();
}

void UDLCastBarWidget::TickCast()
{
	const UWorld* World = GetWorld();
	if (!World || !bCasting)
	{
		return;
	}
	const float T = FMath::Clamp(static_cast<float>(World->GetTimeSeconds() - CastStart) / CastDuration, 0.f, 1.f);
	Bar.SetFraction(this, bChannel ? 1.f - T : T, true);
	if (TimeText)
	{
		TimeText->SetText(DLFormatSeconds(CastDuration * (1.f - T)));
	}
	if (T >= 1.f && !bChannel)
	{
		// A charge at full power waits for release; keep the bar full (pulse) until CastEnd arrives.
		Bar.SetPulse(1.f);
	}
}

void UDLCastBarWidget::Finish(bool bCompleted)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(CastTimer);
	bCasting = false;
	Bar.SetPulse(0.f);
	if (!bCompleted)
	{
		Bar.SetColors(InterruptedColor, InterruptedColor);
	}
	// Short fade so the player sees how it ended, then hide.
	bFading = true;
	World->GetTimerManager().SetTimer(CastTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		bFading = false;
		RefreshVisibility();
	}), bCompleted ? 0.15f : 0.6f, false);
	RefreshVisibility();
}

void UDLCastBarWidget::NativeEditModeChanged(bool bEditing)
{
	// Show a half-full sample bar while placing it.
	if (bEditing && !bCasting)
	{
		Bar.SetFraction(this, 0.6f, true);
		if (SpellNameText) { SpellNameText->SetText(LOCTEXT("Sample", "Cast bar")); }
	}
}

#undef LOCTEXT_NAMESPACE
