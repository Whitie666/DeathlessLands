// DeathlessLands - skills_ui pack (8 Dec 2026). See header.
#include "UI/DLSkillTooltip.h"

#include "UI/DLRoyalSlateStyle.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/UI/DLSkillLibrary.h"
#include "HUD/DLActionBarWidget.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLHUDTypes.h"
#include "Panels/DLPanelsSubsystem.h"
#include "Game/DLPlayerController.h"
#include "Localization/DLLoc.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "Layout/WidgetPath.h"
#include "UObject/UObjectHash.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DLSkillsUI2"

namespace DLSkillTooltipPrivate
{
	static TAutoConsoleVariable<int32> CVarSkillTooltips(TEXT("dl.UI.SkillTooltips"), 1,
		TEXT("skills_ui: 1 = hovering a skill / relic / potion slot (cursor shown) shows what it does."), ECVF_Default);

	static constexpr float HoverDelay = 0.18f;
	static constexpr double SlotCacheSeconds = 1.0;
	static constexpr int32 LayerZOrder = 99000;   // above windows and the card draft, under the cursor trail (100000)

	static FLinearColor Green() { return FLinearColor(0.22f, 0.70f, 0.25f, 1.f); }
	static FLinearColor Red() { return FLinearColor(0.80f, 0.22f, 0.16f, 1.f); }

	static FText Num1(float V)
	{
		FNumberFormattingOptions O;
		O.MaximumFractionalDigits = 1;
		O.MinimumFractionalDigits = 0;
		return FText::AsNumber(V, &O);
	}

	static FText KindSentence(EDLSkillKind Kind)
	{
		switch (Kind)
		{
		case EDLSkillKind::MeleeStrike: return LOCTEXT("KMelee", "A heavy strike at the target in front of you.");
		case EDLSkillKind::MeleeArc:    return LOCTEXT("KArc", "A sweeping strike that hits every enemy in an arc in front of you.");
		case EDLSkillKind::Dash:        return LOCTEXT("KDash", "Dash forward and hit what you pass through.");
		case EDLSkillKind::Leap:        return LOCTEXT("KLeap", "Leap to the target area and hit everything where you land.");
		case EDLSkillKind::Projectile:  return LOCTEXT("KProj", "Fires a projectile at your target.");
		case EDLSkillKind::Beam:        return LOCTEXT("KBeam", "A beam that hits everything in a line.");
		case EDLSkillKind::GroundAoE:   return LOCTEXT("KGround", "Strikes an area on the ground.");
		case EDLSkillKind::Nova:        return LOCTEXT("KNova", "A blast around you that hits every enemy close by.");
		case EDLSkillKind::Channel:     return LOCTEXT("KChannel", "A channelled effect that keeps hitting while it lasts.");
		case EDLSkillKind::Pull:        return LOCTEXT("KPull", "Pulls enemies towards you.");
		case EDLSkillKind::Trap:        return LOCTEXT("KTrap", "Sets a trap that triggers when enemies step on it.");
		case EDLSkillKind::Wall:        return LOCTEXT("KWall", "Raises a wall that blocks and hurts enemies.");
		case EDLSkillKind::Blink:       return LOCTEXT("KBlink", "Teleports you a short distance.");
		case EDLSkillKind::SelfBuff:    return LOCTEXT("KSelfBuff", "Empowers you for a while.");
		case EDLSkillKind::PartyBuff:   return LOCTEXT("KPartyBuff", "Empowers you and your party for a while.");
		case EDLSkillKind::Debuff:      return LOCTEXT("KDebuff", "Weakens your target.");
		case EDLSkillKind::Heal:        return LOCTEXT("KHeal", "Heals you and allies close by.");
		case EDLSkillKind::Shield:      return LOCTEXT("KShield", "A shield that absorbs damage.");
		case EDLSkillKind::Guard:       return LOCTEXT("KGuard", "Raises your guard and blocks incoming hits.");
		case EDLSkillKind::Summon:      return LOCTEXT("KSummon", "Summons allies that fight for you.");
		case EDLSkillKind::Form:        return LOCTEXT("KForm", "Takes on a new form with different strengths.");
		default:                        return FText::GetEmpty();
		}
	}

	static TSharedRef<SWidget> Line(const FText& T, int32 Size, const FLinearColor& C, bool bBold = false, float Wrap = 0.f)
	{
		return SNew(STextBlock).Text(T).Font(DLRoyalSlate::BodyFont(Size, bBold)).ColorAndOpacity(FSlateColor(C))
			.AutoWrapText(Wrap > 0.f).WrapTextAt(Wrap);
	}

	static TSharedRef<SWidget> Divider()
	{
		FLinearColor C = DLRoyalSlate::Gold();
		C.A = 0.28f;
		return SNew(SBox).HeightOverride(1.f)[ SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(FSlateColor(C)) ];
	}
}

// ================================================================================================ text helpers

FName DLSkillTooltip::SkillFromAbilityId(const FGameplayTag& AbilityId)
{
	if (!AbilityId.IsValid()) return NAME_None;
	const FString S = AbilityId.ToString();
	int32 Dot = INDEX_NONE;
	if (!S.FindLastChar(TEXT('.'), Dot)) return NAME_None;
	return FName(*S.RightChop(Dot + 1));
}

FText DLSkillTooltip::CastTypeText(uint8 CastType, bool bWithRule)
{
	switch (static_cast<EDLCastType>(CastType))
	{
	case EDLCastType::Rooted:    return bWithRule ? LOCTEXT("CRootedR", "Rooted: you stand still for the cast") : LOCTEXT("CRooted", "Rooted");
	case EDLCastType::Charged:   return bWithRule ? LOCTEXT("CChargedR", "Charged: hold the key, release to fire") : LOCTEXT("CCharged", "Charged");
	case EDLCastType::Channeled: return bWithRule ? LOCTEXT("CChannelR", "Channelled: keeps going while held") : LOCTEXT("CChannel", "Channelled");
	default:                     return bWithRule ? LOCTEXT("CInstantR", "Instant: use it while moving and attacking") : LOCTEXT("CInstant", "Instant");
	}
}

FText DLSkillTooltip::ElementText(FName Element)
{
	static const TMap<FName, FText> Names =
	{
		{ TEXT("phys"),   LOCTEXT("EPhys", "Physical") }, { TEXT("fire"),   LOCTEXT("EFire", "Fire") },
		{ TEXT("frost"),  LOCTEXT("EFrost", "Frost") },   { TEXT("storm"),  LOCTEXT("EStorm", "Storm") },
		{ TEXT("poison"), LOCTEXT("EPoison", "Poison") }, { TEXT("blood"),  LOCTEXT("EBlood", "Blood") },
		{ TEXT("shadow"), LOCTEXT("EShadow", "Shadow") }, { TEXT("holy"),   LOCTEXT("EHoly", "Holy") },
		{ TEXT("nature"), LOCTEXT("ENature", "Nature") }, { TEXT("earth"),  LOCTEXT("EEarth", "Earth") },
		{ TEXT("water"),  LOCTEXT("EWater", "Water") },   { TEXT("sand"),   LOCTEXT("ESand", "Sand") },
		{ TEXT("arcane"), LOCTEXT("EArcane", "Arcane") }, { TEXT("guard"),  LOCTEXT("EGuard", "Guard") },
		{ TEXT("love"),   LOCTEXT("ELove", "Love") },
	};
	if (const FText* T = Names.Find(Element)) return *T;
	return Element.IsNone() ? FText::GetEmpty() : DLLoc::T(Element.ToString());
}

FText DLSkillTooltip::SourceText(uint8 Source)
{
	switch (static_cast<EDLSkillSource>(Source))
	{
	case EDLSkillSource::Weapon:          return LOCTEXT("SWeapon", "Weapon spell");
	case EDLSkillSource::General:         return LOCTEXT("SGeneral", "Spell");
	case EDLSkillSource::Named:           return LOCTEXT("SNamed", "Named weapon spell");
	case EDLSkillSource::Core:            return LOCTEXT("SCore", "Core skill");
	case EDLSkillSource::Relic:           return LOCTEXT("SRelic", "Relic spell");
	case EDLSkillSource::Ultimate:        return LOCTEXT("SUlt", "Ultimate");
	case EDLSkillSource::WeaponLegendary: return LOCTEXT("SLeg", "Legendary weapon spell");
	default:                              return LOCTEXT("SSpell", "Spell");
	}
}

FText DLSkillTooltip::SummaryText(const UObject* WorldContext, FName Skill)
{
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(WorldContext);
	const FDLSkillTuningRow* T = Data ? Data->GetTuning(Skill) : nullptr;
	if (!T) return FText::GetEmpty();
	if (!T->Summary.IsEmpty()) return DLLoc::T(T->Summary);
	return DLSkillTooltipPrivate::KindSentence(T->Kind);
}

// ================================================================================================ the card

TSharedRef<SWidget> DLSkillTooltip::Build(const UObject* WorldContext, UDLSkillComponent* Skills, FName Skill,
	const FDLActionSlotView* View, float Width, FResources& Res, TArray<UTexture2D*>& OutTextures, bool bCompactNumbers)
{
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(WorldContext);
	const FDLSkillTuningRow* Row = (Data && !Skill.IsNone()) ? Data->GetTuning(Skill) : nullptr;
	const float Inner = Width - 32.f;

	// ---- icon
	UTexture2D* Icon = View ? View->Icon.Get() : nullptr;
	if (!Icon && Data && !Skill.IsNone())
	{
		const TSoftObjectPtr<UTexture2D> Soft = Data->GetSkillIcon(Skill);
		Icon = Soft.IsNull() ? nullptr : Soft.LoadSynchronous();   // small UI texture, loaded once on hover / window open
	}
	const FSlateBrush* IconBrush = nullptr;
	if (Icon)
	{
		TSharedPtr<FSlateBrush> B = MakeShared<FSlateBrush>();
		B->SetResourceObject(Icon);
		B->ImageSize = FVector2D(48.f, 48.f);
		B->DrawAs = ESlateBrushDrawType::Image;
		Res.Brushes.Add(B);
		Res.Textures.Add(Icon);
		OutTextures.Add(Icon);
		IconBrush = B.Get();
	}

	// ---- header texts
	FText Name = View && !View->DisplayName.IsEmpty() ? View->DisplayName : FText::GetEmpty();
	if (Name.IsEmpty() && Data && !Skill.IsNone()) Name = Data->GetSkillDisplayName(Skill);
	if (Name.IsEmpty()) Name = Skill.IsNone() ? LOCTEXT("Unknown", "Skill") : FText::FromName(Skill);

	TArray<FText> Tags;
	if (View && View->bUltimate) Tags.Add(LOCTEXT("TagUlt", "Ultimate"));
	else if (Row) Tags.Add(SourceText(static_cast<uint8>(Row->Source)));
	if (Row) Tags.Add(CastTypeText(static_cast<uint8>(Row->CastType), false));
	if (Skills && !Skill.IsNone())
	{
		const FText Badge = UDLSkillLibrary::GetElementBadge(Skills, Skill);   // "Fire (was Physical)" after an element card
		if (!Badge.IsEmpty()) Tags.Add(Badge);
		else if (Row) Tags.Add(ElementText(Row->Element));
	}
	else if (Row) Tags.Add(ElementText(Row->Element));
	FString TagLine;
	for (const FText& T : Tags) { if (T.IsEmpty()) continue; if (!TagLine.IsEmpty()) TagLine += TEXT("  ·  "); TagLine += T.ToString(); }

	TSharedRef<SVerticalBox> Col = SNew(SVerticalBox);

	TSharedRef<SHorizontalBox> Head = SNew(SHorizontalBox);
	if (IconBrush)
	{
		Head->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
		[
			SNew(SBox).WidthOverride(48.f).HeightOverride(48.f)[ SNew(SImage).Image(IconBrush) ]
		];
	}
	TSharedRef<SVerticalBox> Titles = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(Name).Font(DLRoyalSlate::TitleFont(17, 40)).ColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()))
				.AutoWrapText(true).WrapTextAt(Inner - (IconBrush ? 60.f : 0.f))
		];
	if (!TagLine.IsEmpty())
	{
		Titles->AddSlot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::FromString(TagLine), 11, DLRoyalSlate::Dim() * FLinearColor(1.9f, 1.9f, 1.9f, 1.f)) ];
	}
	if (View && !View->KeyLabel.IsEmpty())
	{
		Titles->AddSlot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("KeyLine", "Key: {0}"), View->KeyLabel), 11, DLRoyalSlate::Parchment()) ];
	}
	Head->AddSlot().FillWidth(1.f).VAlign(VAlign_Center)[ Titles ];
	Col->AddSlot().AutoHeight()[ Head ];

	// ---- what it does
	const FText Summary = Row ? SummaryText(WorldContext, Skill) : FText::GetEmpty();
	if (!Summary.IsEmpty())
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(Summary, 13, DLRoyalSlate::Parchment(), false, Inner) ];
	}
	if (Row && Row->CastType != EDLCastType::Instant)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(CastTypeText(static_cast<uint8>(Row->CastType), true), 11, DLRoyalSlate::Dim() * FLinearColor(1.9f, 1.9f, 1.9f, 1.f), false, Inner) ];
	}
	if (View && View->bPairedUltimate && !View->PartnerName.IsEmpty())
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
		[
			DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("Paired", "Paired ultimate with {0} is ready (they must agree)."), View->PartnerName), 12, FLinearColor(0.75f, 0.39f, 0.28f, 1.f), true, Inner)
		];
	}

	// ---- numbers (same ResolveParams as combat)
	TArray<FDLSkillValueRow> Values;
	if (Skills && Row) Values = UDLSkillLibrary::GetSkillPreviewValues(Skills, Skill);
	if (Values.Num() > 0)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 6.f)[ DLSkillTooltipPrivate::Divider() ];
		const int32 MaxRows = bCompactNumbers ? 6 : 14;
		for (int32 i = 0; i < Values.Num() && i < MaxRows; ++i)
		{
			const FDLSkillValueRow& V = Values[i];
			const FLinearColor C = V.Direction > 0 ? DLSkillTooltipPrivate::Green() : V.Direction < 0 ? DLSkillTooltipPrivate::Red() : DLRoyalSlate::Parchment();
			TSharedRef<SHorizontalBox> R = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)[ DLSkillTooltipPrivate::Line(V.Label, 12, DLRoyalSlate::Dim() * FLinearColor(2.f, 2.f, 2.f, 1.f)) ]
				+ SHorizontalBox::Slot().AutoWidth()[ DLSkillTooltipPrivate::Line(V.Current, 12, C, true) ];
			if (V.Direction != 0 && !V.Base.EqualTo(V.Current))
			{
				R->AddSlot().AutoWidth().Padding(6.f, 0.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("BaseWas", "(base {0})"), V.Base), 11, DLRoyalSlate::Dim() * FLinearColor(1.6f, 1.6f, 1.6f, 1.f)) ];
			}
			Col->AddSlot().AutoHeight().Padding(0.f, 1.f)[ R ];
		}
	}
	else if (View && View->CooldownDuration > 0.f)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("CdOnly", "Cooldown {0} s"), DLSkillTooltipPrivate::Num1(View->CooldownDuration)), 12, DLRoyalSlate::Parchment()) ];
	}
	if (View && View->Count >= 0)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("Stack", "In your bags: {0}"), View->Count), 12, DLRoyalSlate::Parchment()) ];
	}

	// ---- cards on the spell
	if (Skills && Row && Data)
	{
		const TArray<FDLCardPick> Picks = Skills->GetPicksForSkill(Skill);
		if (Picks.Num() > 0)
		{
			Col->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 4.f)[ DLSkillTooltipPrivate::Divider() ];
			Col->AddSlot().AutoHeight()[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("CardsOn", "Cards on this spell: {0}"), Picks.Num()), 12, DLRoyalSlate::Gold(), true) ];
			const int32 MaxCards = bCompactNumbers ? 4 : 12;
			for (int32 i = 0; i < Picks.Num() && i < MaxCards; ++i)
			{
				const FDLCardView CV = UDLSkillLibrary::MakePickView(WorldContext, Picks[i]);
				Col->AddSlot().AutoHeight().Padding(8.f, 1.f, 0.f, 0.f)
				[
					DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("CardLine", "{0}  ({1}, level {2})"), CV.Name, CV.QualityName, CV.PickedLevel), 11, CV.QualityColour, false, Inner - 8.f)
				];
			}
			if (Picks.Num() > MaxCards)
			{
				Col->AddSlot().AutoHeight().Padding(8.f, 1.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("CardsMore", "... and {0} more (K: Skills window)"), Picks.Num() - MaxCards), 11, DLRoyalSlate::Dim() * FLinearColor(1.8f, 1.8f, 1.8f, 1.f)) ];
			}
		}
	}

	// ---- live state
	if (View && View->bNotEnoughMana)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(LOCTEXT("NoMana", "Not enough mana."), 12, FLinearColor(0.35f, 0.45f, 0.95f, 1.f), true) ];
	}
	else if (View && View->CooldownRemaining > 0.05f)
	{
		Col->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ DLSkillTooltipPrivate::Line(FText::Format(LOCTEXT("CdLeft", "Ready in {0} s"), DLSkillTooltipPrivate::Num1(View->CooldownRemaining)), 12, DLRoyalSlate::Parchment(), true) ];
	}

	return SNew(SBox).WidthOverride(Width)
	[
		DLRoyalSlate::Frame(Col, FMargin(16.f, 12.f))
	];
}

// ================================================================================================ subsystem

UDLSkillUISubsystem* UDLSkillUISubsystem::GetFor(const APlayerController* PC)
{
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	return LP ? LP->GetSubsystem<UDLSkillUISubsystem>() : nullptr;
}

bool UDLSkillUISubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && !IsRunningCommandlet() && Super::ShouldCreateSubsystem(Outer);
}

void UDLSkillUISubsystem::Deinitialize()
{
	RemoveLayer();
	Super::Deinitialize();
}

TStatId UDLSkillUISubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLSkillUISubsystem, STATGROUP_Tickables); }

UWorld* UDLSkillUISubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLSkillUISubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr;
}

APlayerController* UDLSkillUISubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

void UDLSkillUISubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController())
	{
		HideTooltip();
		return;
	}
	TickHover(PC, DeltaTime);
}

// ------------------------------------------------------------------------------------------------ who shows the cursor

bool UDLSkillUISubsystem::OtherWantsCursor(APlayerController* PC) const
{
	if (const ADLPlayerController* DLPC = Cast<ADLPlayerController>(PC))
	{
		if (DLPC->IsMenuOpen() || DLPC->IsCreatorOpen()) return true;
	}
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	if (!LP) return false;
	if (const UDLRoyalWindowSubsystem* Royal = LP->GetSubsystem<UDLRoyalWindowSubsystem>()) { if (Royal->HasOpenWindow()) return true; }
	if (const UDLPanelsSubsystem* Panels = LP->GetSubsystem<UDLPanelsSubsystem>())
	{
		if (Panels->IsTyping()) return true;
		for (int32 i = 0; i < static_cast<int32>(EDLPanel::MAX); ++i) { if (Panels->IsPanelOpen(static_cast<EDLPanel>(i))) return true; }
	}
	if (const UDLHUDSubsystem* H = LP->GetSubsystem<UDLHUDSubsystem>()) { if (H->IsEditing()) return true; }
	if (const UDLSkillComponent* S = UDLSkillComponent::FindFor(PC)) { if (S->IsDraftOpen()) return true; }
	return false;
}

// ------------------------------------------------------------------------------------------------ hover tooltips

void UDLSkillUISubsystem::EnsureLayer(APlayerController* PC)
{
	UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr;
	if (!GVC) return;
	// Travel clears the viewport's widgets: a new world gets the layer again.
	if (Layer.IsValid() && LayerViewport.Get() == GVC && LayerWorld.Get() == PC->GetWorld()) return;
	RemoveLayer();
	TWeakObjectPtr<UDLSkillUISubsystem> WeakThis(this);
	TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas).Visibility(EVisibility::HitTestInvisible);
	Canvas->AddSlot()
		.Anchors(FAnchors(0.f, 0.f))
		.Alignment(FVector2D(0.5f, 1.f))
		.AutoSize(true)
		.Offset(TAttribute<FMargin>::CreateLambda([WeakThis]()
		{
			const UDLSkillUISubsystem* Self = WeakThis.Get();
			if (!Self || !Self->Layer.IsValid() || !Self->CardBox.IsValid()) return FMargin(0.f);
			const FVector2D Area = Self->Layer->GetCachedGeometry().GetLocalSize();
			const FVector2D Card = Self->CardBox->GetDesiredSize();
			FVector2D P = Self->CardAnchor;
			const float Edge = 8.f;
			P.X = FMath::Clamp(P.X, Card.X * 0.5f + Edge, FMath::Max(Card.X * 0.5f + Edge, Area.X - Card.X * 0.5f - Edge));
			P.Y = FMath::Clamp(P.Y, Card.Y + Edge, FMath::Max(Card.Y + Edge, Area.Y - Edge));
			return FMargin(P.X, P.Y, 0.f, 0.f);
		}))
		[
			SAssignNew(CardBox, SBox).Visibility(EVisibility::Collapsed)
		];
	Layer = Canvas;
	GVC->AddViewportWidgetContent(Canvas, DLSkillTooltipPrivate::LayerZOrder);
	LayerViewport = GVC;
	LayerWorld = PC->GetWorld();
}

void UDLSkillUISubsystem::RemoveLayer()
{
	if (Layer.IsValid())
	{
		if (UGameViewportClient* GVC = LayerViewport.Get()) GVC->RemoveViewportWidgetContent(Layer.ToSharedRef());
	}
	Layer.Reset();
	CardBox.Reset();
	LayerViewport.Reset();
	LayerWorld.Reset();
	Res.Reset();
	TextureRefs.Reset();
	HoverSlot.Reset();
	HoverSignature.Reset();
}

void UDLSkillUISubsystem::HideTooltip()
{
	if (CardBox.IsValid() && CardBox->GetVisibility() != EVisibility::Collapsed)
	{
		CardBox->SetVisibility(EVisibility::Collapsed);
		CardBox->SetContent(SNullWidget::NullWidget);
	}
	Res.Reset();
	TextureRefs.Reset();
	HoverSlot.Reset();
	HoverSignature.Reset();
	HoverTime = 0.f;
}

bool UDLSkillUISubsystem::IsSlotCovered(const UDLActionSlotWidget* SlotWidget, const FVector2D& CursorAbs, bool bWindowsOpen) const
{
	// Nothing can cover the HUD bars while no window is open (the HUD parts and the cursor trail take no clicks).
	if (!bWindowsOpen || !FSlateApplication::IsInitialized()) return false;
	// A window is open: the topmost hit-testable widget under the cursor must be the game viewport itself (or the slot).
	TArray<TSharedRef<SWindow>> Windows = FSlateApplication::Get().GetInteractiveTopLevelWindows();
	const FWidgetPath Path = FSlateApplication::Get().LocateWindowUnderMouse(CursorAbs, Windows, true);
	if (!Path.IsValid()) return false;
	const TSharedRef<SWidget> Leaf = Path.Widgets.Last().Widget;
	const FName Type = Leaf->GetType();
	if (Type == TEXT("SViewport") || Type == TEXT("SGameLayerManager") || Type == TEXT("SWindow")) return false;
	const TSharedPtr<SWidget> SlotSlate = SlotWidget ? SlotWidget->GetCachedWidget() : nullptr;
	return !(SlotSlate.IsValid() && Path.ContainsWidget(SlotSlate.Get()));
}

void UDLSkillUISubsystem::ShowTooltipFor(UDLActionSlotWidget* SlotWidget, APlayerController* PC)
{
	if (!SlotWidget || !CardBox.IsValid() || !Layer.IsValid()) return;
	const FDLActionSlotView& View = SlotWidget->GetView();
	const FName Skill = DLSkillTooltip::SkillFromAbilityId(View.AbilityId);
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PC);
	const int32 PickCount = (Skills && !Skill.IsNone()) ? Skills->GetPicksForSkill(Skill).Num() : 0;
	const FString Sig = FString::Printf(TEXT("%p|%s|%s|%d|%d|%d|%d|%s"), SlotWidget, *View.AbilityId.ToString(), *View.KeyLabel.ToString(), PickCount,
		View.bNotEnoughMana ? 1 : 0, View.CooldownRemaining > 0.05f ? FMath::CeilToInt(View.CooldownRemaining) : 0, View.bPairedUltimate ? 1 : 0, *DLLoc::CurrentLanguage());
	if (Sig != HoverSignature)
	{
		HoverSignature = Sig;
		Res.Reset();
		TArray<UTexture2D*> Used;
		TSharedRef<SWidget> Card = DLSkillTooltip::Build(PC, Skills, Skill, &View, 360.f, Res, Used, true);
		TextureRefs.Reset();
		for (UTexture2D* T : Used) TextureRefs.Add(T);
		CardBox->SetContent(Card);
	}
	// Anchor: centre top of the slot, in layer units, 10 units above it.
	const FGeometry& G = SlotWidget->GetCachedGeometry();
	const FVector2D TopCentreAbs = G.LocalToAbsolute(FVector2D(G.GetLocalSize().X * 0.5f, 0.f));
	CardAnchor = Layer->GetCachedGeometry().AbsoluteToLocal(TopCentreAbs) - FVector2D(0.f, 10.f);
	CardBox->SetVisibility(EVisibility::HitTestInvisible);
}

void UDLSkillUISubsystem::TickHover(APlayerController* PC, float DeltaTime)
{
	if (DLSkillTooltipPrivate::CVarSkillTooltips.GetValueOnGameThread() == 0 || !PC->ShouldShowMouseCursor() || !FSlateApplication::IsInitialized())
	{
		HideTooltip();
		return;
	}
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	if (const UDLHUDSubsystem* H = LP ? LP->GetSubsystem<UDLHUDSubsystem>() : nullptr) { if (H->IsEditing()) { HideTooltip(); return; } }
	EnsureLayer(PC);
	if (!Layer.IsValid()) return;

	const UWorld* World = PC->GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;
	if (Now - SlotCacheTime > DLSkillTooltipPrivate::SlotCacheSeconds || Now < SlotCacheTime)
	{
		SlotCacheTime = Now;
		SlotCache.Reset();
		ForEachObjectOfClass(UDLActionSlotWidget::StaticClass(), [this, PC](UObject* Obj)
		{
			UDLActionSlotWidget* W = Cast<UDLActionSlotWidget>(Obj);
			if (W && !W->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) && W->GetOwningPlayer() == PC) SlotCache.Add(W);
		}, true);
	}

	const FVector2D CursorAbs = FSlateApplication::Get().GetCursorPos();
	UDLActionSlotWidget* Over = nullptr;
	for (const TWeakObjectPtr<UDLActionSlotWidget>& Weak : SlotCache)
	{
		UDLActionSlotWidget* W = Weak.Get();
		if (!W) continue;
		if (!W->IsVisible() || W->GetView().bEmpty) continue;
		const TSharedPtr<SWidget> Slate = W->GetCachedWidget();
		if (!Slate.IsValid() || !Slate->GetVisibility().IsVisible()) continue;
		const FGeometry& G = W->GetCachedGeometry();
		if (G.GetLocalSize().X < 4.f) continue;
		if (G.IsUnderLocation(CursorAbs)) { Over = W; break; }
	}
	if (!Over)
	{
		HideTooltip();
		return;
	}
	const bool bWindows = OtherWantsCursor(PC);
	if (IsSlotCovered(Over, CursorAbs, bWindows))
	{
		HideTooltip();
		return;
	}
	if (HoverSlot.Get() != Over)
	{
		HideTooltip();
		HoverSlot = Over;
	}
	HoverTime += DeltaTime;
	if (HoverTime >= DLSkillTooltipPrivate::HoverDelay) ShowTooltipFor(Over, PC);
}

#undef LOCTEXT_NAMESPACE
