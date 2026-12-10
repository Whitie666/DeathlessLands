// DeathlessLands - skills_ui pack (8 Dec 2026). See header.
#include "Panels/DLSkillsWindow.h"
#include "Panels/DLPanelsSubsystem.h"

#include "UI/DLDraftHost.h"
#include "UI/DLRoyalSlateStyle.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/UI/DLSkillLibrary.h"
#include "Localization/DLLoc.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "InputCoreTypes.h"
#include "Input/DLKeybindSubsystem.h"

#define LOCTEXT_NAMESPACE "DLSkillsWindow"

namespace DLSkillsWindowPrivate
{
	enum class EGroup : uint8 { Spells, Ultimate, Weapon, Relics, Other };

	static EGroup GroupFor(int32 Slot)
	{
		if (Slot >= 1 && Slot <= 11) return EGroup::Spells;
		if (Slot == 12) return EGroup::Ultimate;
		if (Slot >= 21 && Slot <= 25) return EGroup::Weapon;
		if (Slot >= 101 && Slot <= 108) return EGroup::Relics;
		return EGroup::Other;
	}

	static FText GroupTitle(EGroup G)
	{
		switch (G)
		{
		case EGroup::Spells:   return LOCTEXT("GSpells", "SPELLS");
		case EGroup::Ultimate: return LOCTEXT("GUlt", "ULTIMATE");
		case EGroup::Weapon:   return LOCTEXT("GWeapon", "WEAPON AND ARMOUR SPELLS");
		case EGroup::Relics:   return LOCTEXT("GRelics", "RELIC SPELLS");
		default:               return LOCTEXT("GOther", "OTHER");
		}
	}

	static constexpr float CardWidth = 492.f;
	static constexpr float TileWidth = 318.f;

	/** One card tile of the collection: quality strip, name + copies, quality, text. */
	static TSharedRef<SWidget> CollectionTile(const FDLCardView& V, int32 Copies)
	{
		FLinearColor Strip = V.QualityColour;
		Strip.A = 0.9f;
		const FText Name = Copies > 1 ? FText::Format(LOCTEXT("TileCopies", "{0}  x{1}"), V.Name, Copies) : V.Name;
		FText Meta = V.bCursed ? FText::Format(LOCTEXT("TileCursed", "{0}  -  cursed"), V.QualityName) : V.QualityName;
		TSharedRef<SVerticalBox> Col = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
			[
				SNew(SBox).HeightOverride(3.f)[ SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(FSlateColor(Strip)) ]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(Name).Font(DLRoyalSlate::BodyFont(14, true)).ColorAndOpacity(FSlateColor(V.QualityColour))
					.AutoWrapText(true).WrapTextAt(TileWidth - 28.f)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(Meta).Font(DLRoyalSlate::BodyFont(11, false)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Dim() * FLinearColor(1.9f, 1.9f, 1.9f, 1.f)))
			];
		if (!V.Body.IsEmpty())
		{
			Col->AddSlot().AutoHeight().Padding(0.f, 5.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(V.Body).Font(DLRoyalSlate::BodyFont(12, false)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()))
					.AutoWrapText(true).WrapTextAt(TileWidth - 28.f)
			];
		}
		return SNew(SBox).WidthOverride(TileWidth)[ DLRoyalSlate::Frame(Col, FMargin(12.f, 8.f, 12.f, 10.f)) ];
	}
}

FText UDLSkillsWindow::GetWindowTitle() const
{
	return LOCTEXT("Title", "SKILLS AND CARDS");
}

void UDLSkillsWindow::BuildTabs()
{
	// skills_ui v2: K shows the card collection first (Whitie 8 Dec).
	AddTab(LOCTEXT("TabCards", "Cards"), 0);
	AddTab(LOCTEXT("TabSpells", "Spells"), 1);
	AddTab(LOCTEXT("TabHistory", "History"), 2);
}

void UDLSkillsWindow::OnShown(bool bInShown)
{
	Super::OnShown(bInShown);
	if (!bInShown)
	{
		// Free the icon brushes while closed (the next open rebuilds).
		Res.Reset();
		TextureRefs.Reset();
	}
}

UDLSkillComponent* UDLSkillsWindow::GetSkills() const
{
	const APlayerController* PC = GetOwningPlayer();
	return PC ? UDLSkillComponent::FindFor(PC) : nullptr;
}

FString UDLSkillsWindow::GetSignature() const
{
	const UDLSkillComponent* S = GetSkills();
	if (!S) return TEXT("none");
	FString Sig = FString::Printf(TEXT("%d|%d|%d|%d|%d|%s|"), ActiveTab, S->GetPicks().Num(), S->GetQueuedDraftCount(), S->GetPendingRewardCount(),
		S->GetRerollCrystals(), *DLLoc::CurrentLanguage());
	for (const FDLLearnedSkill& L : S->GetLearnedSkills()) { Sig += FString::Printf(TEXT("%s@%d,"), *L.Skill.ToString(), L.Slot); }
	return Sig;
}

void UDLSkillsWindow::OpenDraft()
{
	UDLSkillComponent* S = GetSkills();
	if (!S) return;
	S->RequestOpenNextDraft();
	// The card window opens over the world; this window steps aside.
	if (UDLPanelsSubsystem* P = UDLPanelsSubsystem::GetFor(GetOwningPlayer())) P->SetPanelOpen(EDLPanel::Skills, false);
}

void UDLSkillsWindow::Rebuild()
{
	Res.Reset();
	TextureRefs.Reset();
	UDLSkillComponent* Skills = GetSkills();
	if (!Skills)
	{
		AddLine(Text(LOCTEXT("NoHero", "No hero in the world yet."), 14, DLRoyalSlate::Parchment()));
		return;
	}

	// Banner: a stored draft waits.
	const int32 Waiting = Skills->GetQueuedDraftCount() + Skills->GetPendingRewardCount();
	if (Waiting > 0 && !Skills->IsDraftOpen())
	{
		UHorizontalBox* Row = AddRow(12.f);
		AddToRow(Row, Text(FText::Format(LOCTEXT("DraftWaits", "Card draft waiting for you  ({0})"), Waiting), 15, DLRoyalSlate::GoldBright(), true), true);
		TWeakObjectPtr<UDLSkillsWindow> Self(this);
		AddToRow(Row, Button(LOCTEXT("OpenDraft", "Open card draft"), [Self]() { if (Self.IsValid()) Self->OpenDraft(); }, 13), false, 0.f);
	}

	if (ActiveTab == 1) BuildSpells(Skills);
	else if (ActiveTab == 2) BuildHistory(Skills);
	else BuildCollection(Skills);
	BuildFooter(Skills);
}

void UDLSkillsWindow::BuildSpells(UDLSkillComponent* Skills)
{
	using namespace DLSkillsWindowPrivate;
	TArray<FDLLearnedSkill> Learned = Skills->GetLearnedSkills();
	Learned.RemoveAll([](const FDLLearnedSkill& L) { return L.Skill.IsNone(); });
	if (Learned.Num() == 0)
	{
		AddLine(Text(LOCTEXT("NoSpells", "No spells learned yet. Every other level brings a card draft with a new spell."), 14, DLRoyalSlate::Parchment(), false, true));
		return;
	}
	Learned.Sort([](const FDLLearnedSkill& A, const FDLLearnedSkill& B) { return A.Slot < B.Slot; });

	const EGroup Order[] = { EGroup::Spells, EGroup::Ultimate, EGroup::Weapon, EGroup::Relics, EGroup::Other };
	for (const EGroup G : Order)
	{
		TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).PreferredSize(CardWidth * 2.f + 40.f).UseAllottedSize(false);
		int32 Count = 0;
		for (const FDLLearnedSkill& L : Learned)
		{
			if (GroupFor(L.Slot) != G) continue;
			TArray<UTexture2D*> Used;
			TSharedRef<SWidget> Card = DLSkillTooltip::Build(this, Skills, L.Skill, nullptr, CardWidth, Res, Used, false);
			for (UTexture2D* T : Used) TextureRefs.Add(T);
			Wrap->AddSlot().Padding(0.f, 0.f, 14.f, 14.f)[ Card ];
			++Count;
		}
		if (Count == 0) continue;
		AddLine(Heading(FText::Format(LOCTEXT("GroupCount", "{0}  ({1})"), GroupTitle(G), Count)), 8.f);
		UDLDraftSlateHost* Host = WidgetTree->ConstructWidget<UDLDraftSlateHost>(UDLDraftSlateHost::StaticClass());
		Host->SetContent(Wrap);
		AddLine(Host, 8.f);
	}
}

void UDLSkillsWindow::BuildCollection(UDLSkillComponent* Skills)
{
	using namespace DLSkillsWindowPrivate;
	const TArray<FDLCardPick>& Picks = Skills->GetPicks();
	if (Picks.Num() == 0)
	{
		AddLine(Text(LOCTEXT("NoCollection", "No cards on this hero yet. Card drafts come with level-ups, quests and some NPCs."), 14, DLRoyalSlate::Parchment(), false, true));
		return;
	}

	// Where each spell sits now (bar order); a spell that is not learned any more keeps its cards on its weapon item.
	TMap<FName, int32> SlotOf;
	for (const FDLLearnedSkill& L : Skills->GetLearnedSkills())
	{
		if (L.Skill.IsNone()) continue;
		int32& SkillSlot = SlotOf.FindOrAdd(L.Skill, L.Slot);
		SkillSlot = FMath::Min(SkillSlot, L.Slot);
	}

	struct FTile { FDLCardView View; int32 Copies = 0; };
	struct FGroup { FText Title; int64 Order = 0; TArray<FTile> Tiles; };
	TMap<FName, FGroup> Groups;
	static const FName GeneralKey(TEXT("__General")), CursedKey(TEXT("__Cursed")), StoredKey(TEXT("__Stored"));
	for (const FDLCardPick& P : Picks)
	{
		const FDLCardView V = UDLSkillLibrary::MakePickView(Skills, P);
		FName Key;
		FText Title;
		int64 Order = 0;
		if (P.Skill.IsNone())
		{
			Key = V.bCursed ? CursedKey : GeneralKey;
			Title = V.bCursed ? LOCTEXT("CollCursed", "CURSED CARDS") : LOCTEXT("CollGeneral", "GENERAL CARDS  (whole hero)");
			Order = V.bCursed ? 2001 : 2000;
		}
		else if (const int32* SkillSlot = SlotOf.Find(P.Skill))
		{
			Key = P.Skill;
			Title = V.SkillName.IsEmpty() ? FText::FromName(P.Skill) : V.SkillName;
			Order = *SkillSlot;
		}
		else
		{
			Key = StoredKey;
			Title = LOCTEXT("CollStored", "ON WEAPONS NOT EQUIPPED");
			Order = 3000;
		}
		FGroup& G = Groups.FindOrAdd(Key);
		G.Title = Title;
		G.Order = Order;
		FTile* Same = G.Tiles.FindByPredicate([&V](const FTile& T) { return T.View.CardRow == V.CardRow && T.View.Quality == V.Quality && T.View.Skill == V.Skill; });
		if (Same) { ++Same->Copies; }
		else { G.Tiles.Add({ V, 1 }); }
	}

	TArray<FGroup> Sorted;
	Groups.GenerateValueArray(Sorted);
	Sorted.Sort([](const FGroup& A, const FGroup& B) { return A.Order < B.Order; });

	AddLine(Heading(FText::Format(LOCTEXT("CollHead", "CARDS ON THIS HERO  ({0})"), Picks.Num())), 10.f);
	for (FGroup& G : Sorted)
	{
		// Best quality first inside a spell.
		G.Tiles.Sort([](const FTile& A, const FTile& B) { return (int32)A.View.Quality > (int32)B.View.Quality; });
		int32 Count = 0;
		TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).PreferredSize(TileWidth * 3.f + 40.f).UseAllottedSize(false);
		for (const FTile& T : G.Tiles)
		{
			Wrap->AddSlot().Padding(0.f, 0.f, 12.f, 12.f)[ CollectionTile(T.View, T.Copies) ];
			Count += T.Copies;
		}
		AddLine(Text(FText::Format(LOCTEXT("CollGroup", "{0}  ({1})"), G.Title, Count), 15, DLRoyalSlate::GoldBright(), true), 6.f);
		UDLDraftSlateHost* Host = WidgetTree->ConstructWidget<UDLDraftSlateHost>(UDLDraftSlateHost::StaticClass());
		Host->SetContent(Wrap);
		AddLine(Host, 8.f);
	}
}

void UDLSkillsWindow::BuildHistory(UDLSkillComponent* Skills)
{
	const TArray<FDLCardView> History = UDLSkillLibrary::GetCardHistory(Skills);
	if (History.Num() == 0)
	{
		AddLine(Text(LOCTEXT("NoCards", "No cards picked yet. Card drafts come with level-ups, quests and some NPCs."), 14, DLRoyalSlate::Parchment(), false, true));
		return;
	}
	AddLine(Heading(FText::Format(LOCTEXT("CardsHead", "CARDS THIS LIFE  ({0})"), History.Num())), 8.f);
	// Newest first: the last pick is what the player wants to check.
	for (int32 i = History.Num() - 1; i >= 0; --i)
	{
		const FDLCardView& V = History[i];
		UHorizontalBox* Row = AddRow(2.f);
		AddToRow(Row, Text(FText::Format(LOCTEXT("Lv", "Lv {0}"), V.PickedLevel), 12, DLRoyalSlate::Dim() * FLinearColor(1.8f, 1.8f, 1.8f, 1.f)), false, 10.f);
		AddToRow(Row, Text(V.Name, 13, V.QualityColour, true), false, 10.f);
		AddToRow(Row, Text(FText::Format(LOCTEXT("CardMeta", "{0}  -  {1}{2}"), V.QualityName, V.SkillName,
			V.bRerolled ? LOCTEXT("Rerolled", "  (rerolled)") : FText::GetEmpty()), 12, DLRoyalSlate::Parchment()), true, 0.f);
		if (!V.Body.IsEmpty())
		{
			AddLine(Text(V.Body, 12, DLRoyalSlate::Dim() * FLinearColor(2.1f, 2.1f, 2.1f, 1.f), false, true), 10.f);
		}
	}
}

void UDLSkillsWindow::BuildFooter(UDLSkillComponent* Skills)
{
	AddFooter(Text(FText::Format(LOCTEXT("Crystals", "Reroll Crystals: {0}"), Skills->GetRerollCrystals()), 13, DLRoyalSlate::Gold(), true));
	const int32 Waiting = Skills->GetQueuedDraftCount() + Skills->GetPendingRewardCount();
	AddFooter(Text(FText::Format(LOCTEXT("Waiting", "Card drafts waiting: {0}"), Waiting), 13, Waiting > 0 ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Parchment(), true));
	{
		// skills_ui v2: the card draft has its own key (V unless rebound).
		FText KeyLabel;
		const APlayerController* PC = GetOwningPlayer();
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		if (Keys && Keys->HasMappableRows() && Keys->GetKeyForDevice(TEXT("UI.CardDraft"), false).IsValid()) KeyLabel = Keys->GetPromptText(TEXT("UI.CardDraft"), false);
		if (KeyLabel.IsEmpty()) KeyLabel = UDLSkillUISettings::Get()->CardDraftKey.GetDisplayName(false);
		AddFooter(Text(FText::Format(LOCTEXT("DraftKeyHint", "Card draft: {0}.  Hover the skill bar for spell details."), KeyLabel), 11, DLRoyalSlate::Dim() * FLinearColor(1.8f, 1.8f, 1.8f, 1.f)));
	}
}

#undef LOCTEXT_NAMESPACE
