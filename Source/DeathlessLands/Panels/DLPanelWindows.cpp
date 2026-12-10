// DeathlessLands - ui_panels pack. See header.
#include "Panels/DLPanelWindows.h"
#include "UI/DLRoyalSlateStyle.h"
#include "HUD/DLHeroPortrait.h"   // hud_round2
#include "Components/Image.h"
#include "Engine/TextureRenderTarget2D.h"

#include "Abilities/DLAttributeSet.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLHeroCharacter.h"
#include "Inventory/DLInventoryComponent.h"
#include "Online/DLPartyComponent.h"
#include "Online/DLPartyUISubsystem.h"
#include "Online/DLSocialComponent.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLLeaderboardComponent.h"
#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialUILibrary.h"
#include "Social/DLTitleComponent.h"

#include "AbilitySystemComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

#define LOCTEXT_NAMESPACE "DLPanels"

namespace DLPanelWindowsPrivate
{
	enum class EFmt : uint8 { Int, Pct, Dec1, Dec2 };
	struct FAttrLine { FText Label; FGameplayAttribute Attr; EFmt Fmt; };

	static FText FormatAttr(float V, EFmt Fmt)
	{
		FNumberFormattingOptions O;
		O.SetUseGrouping(true);
		switch (Fmt)
		{
		case EFmt::Pct:  O.SetMaximumFractionalDigits(1); return FText::Format(LOCTEXT("Pct", "{0} %"), FText::AsNumber(V, &O));
		case EFmt::Dec1: O.SetMaximumFractionalDigits(1); return FText::AsNumber(V, &O);
		case EFmt::Dec2: O.SetMaximumFractionalDigits(2); return FText::AsNumber(V, &O);
		default:         O.SetMaximumFractionalDigits(0); return FText::AsNumber(FMath::RoundToDouble(V), &O);
		}
	}

	static FText FormatSeconds(int64 Seconds)
	{
		const int64 H = Seconds / 3600, M = (Seconds / 60) % 60;
		return FText::Format(LOCTEXT("HM", "{0} h {1} min"), FText::AsNumber(H), FText::AsNumber(M));
	}

	/** Hero name of a player (pawn display name), else the player name. */
	static FString HeroNameOf(const APlayerState* PS)
	{
		if (!PS) return FString();
		if (const ADLCharacterBase* C = Cast<ADLCharacterBase>(PS->GetPawn())) return C->GetDisplayName();
		return PS->GetPlayerName();
	}

	static float Attr(const UAbilitySystemComponent* ASC, const FGameplayAttribute& A)
	{
		return (ASC && A.IsValid()) ? ASC->GetNumericAttribute(A) : 0.f;
	}

	static const FLinearColor& Soft() { static const FLinearColor C = DLRoyalSlate::Dim() * FLinearColor(1.7f, 1.7f, 1.7f, 1.f); return C; }
}
using namespace DLPanelWindowsPrivate;

// ================================================================================================ character (C)

FText UDLCharacterWindow::GetWindowTitle() const { return LOCTEXT("CharProfileTitle", "PROFILE"); }   // hud_round2: C and P

void UDLCharacterWindow::OnShown(bool bInShown)
{
	// Portrait first: the base class rebuilds the content right away when shown.
	APlayerController* PC = GetOwningPlayer();
	if (bInShown && PC && PC->GetPawn())
	{
		if (!Portrait) { Portrait = NewObject<UDLHeroPortrait>(this); }
		Portrait->Watch(PC->GetPawn(), 256, 1.f);
		Portrait->CaptureNow();
	}
	else if (Portrait)
	{
		Portrait->Stop();
	}
	Super::OnShown(bInShown);
}

void UDLCharacterWindow::BuildTabs()
{
	AddTab(LOCTEXT("TabOverview", "Overview"), 0);
	AddTab(LOCTEXT("TabOffense", "Offense"), 1);
	AddTab(LOCTEXT("TabDefense", "Defense"), 2);
	AddTab(LOCTEXT("TabUtility", "Utility"), 3);
	AddTab(LOCTEXT("TabLifetime", "This life"), 4);
}

FString UDLCharacterWindow::GetSignature() const
{
	// Attribute values change all the time in a fight: the list only needs to be roughly current (0.5 s timer).
	const APlayerController* PC = GetOwningPlayer();
	const ADLCharacterBase* Hero = PC ? Cast<ADLCharacterBase>(PC->GetPawn()) : nullptr;
	const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
	FString Sig = FString::Printf(TEXT("%d|%p"), ActiveTab, Hero);
	if (ASC)
	{
		TArray<FGameplayAttribute> All;
		const_cast<UAbilitySystemComponent*>(ASC)->GetAllAttributes(All);   // UE 5.8: GetAllAttributes is non-const
		for (const FGameplayAttribute& A : All) Sig += FString::Printf(TEXT("|%.1f"), ASC->GetNumericAttribute(A));
	}
	if (const ADLHeroCharacter* H = Cast<ADLHeroCharacter>(Hero)) Sig += FString::Printf(TEXT("|xp%d"), H->GetXP());
	if (ActiveTab == 4) { if (const UDLHeroStatsComponent* St = UDLHeroStatsComponent::GetLocal(this)) Sig += FString::Printf(TEXT("|st%d"), St->GetAllStats().Num()); }
	return Sig;
}

void UDLCharacterWindow::Rebuild()
{
	APlayerController* PC = GetPC();
	ADLCharacterBase* Hero = PC ? Cast<ADLCharacterBase>(PC->GetPawn()) : nullptr;
	const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
	if (!Hero || !ASC)
	{
		AddLine(Text(LOCTEXT("NoHero", "No hero right now."), 14, Soft()));
		return;
	}
	using A = UDLAttributeSet;
	const FLinearColor Val = DLRoyalSlate::GoldBright();

	auto Lines = [&](const TArray<FAttrLine>& L)
	{
		for (const FAttrLine& Line : L) AddLabelValue(Line.Label, FormatAttr(Attr(ASC, Line.Attr), Line.Fmt), Val);
	};

	switch (ActiveTab)
	{
	case 0:
	{
		// hud_round2: profile header, a live round portrait of the hero next to the name.
		if (Portrait && Portrait->GetTarget())
		{
			if (Portrait->GetPawn() != Hero) { Portrait->Watch(Hero, 256, 1.f); }   // new body after the free revive
			UHorizontalBox* Head = AddRow(8.f);
			UImage* Face = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
			Face->SetBrush(UDLHeroPortrait::MakeRoundBrush(Portrait->GetTarget(), 112.f, 3.f));
			AddToRow(Head, Face, false, 16.f);
		}
		AddLine(Text(FText::FromString(Hero->GetDisplayName()), 22, DLRoyalSlate::GoldBright(), true), 2.f);
		if (const UDLTitleComponent* T = UDLTitleComponent::GetLocal(this))
		{
			if (!T->GetEquippedTitle().IsNone()) AddLine(Text(T->GetEquippedTitleText(), 14, T->GetEquippedTitleColor(), true), 8.f);
		}
		AddLabelValue(LOCTEXT("Level", "Level"), FormatAttr(Attr(ASC, A::GetLevelAttribute()), EFmt::Int), Val);
		if (const ADLHeroCharacter* H = Cast<ADLHeroCharacter>(Hero))
		{
			FNumberFormattingOptions O; O.SetUseGrouping(true);
			AddLabelValue(LOCTEXT("XP", "Experience"), FText::Format(LOCTEXT("XPOf", "{0} / {1}"), FText::AsNumber(H->GetXP(), &O), FText::AsNumber(H->GetXPToNextLevel(), &O)), Val);
		}
		AddLabelValue(LOCTEXT("Life", "Life"), FText::Format(LOCTEXT("Of", "{0} / {1}"), FormatAttr(Attr(ASC, A::GetHealthAttribute()), EFmt::Int), FormatAttr(Attr(ASC, A::GetLifeAttribute()), EFmt::Int)), Val);
		AddLabelValue(LOCTEXT("Mana", "Mana"), FText::Format(LOCTEXT("Of", "{0} / {1}"), FormatAttr(Attr(ASC, A::GetManaCurrentAttribute()), EFmt::Int), FormatAttr(Attr(ASC, A::GetManaAttribute()), EFmt::Int)), Val);
		AddLabelValue(LOCTEXT("Shield", "Shield"), FormatAttr(Attr(ASC, A::GetShieldAttribute()), EFmt::Int), Val);
		if (const APlayerState* PS = PC->PlayerState)
		{
			if (const UDLInventoryComponent* Inv = PS->FindComponentByClass<UDLInventoryComponent>())
			{
				FNumberFormattingOptions O; O.SetUseGrouping(true);
				AddLabelValue(LOCTEXT("Gold", "Gold"), FText::AsNumber(Inv->GetGoldAmount(), &O), Val);
			}
		}
		if (const UDLHeroStatsComponent* St = UDLHeroStatsComponent::GetLocal(this))
		{
			AddLabelValue(LOCTEXT("Played", "Time in this life"), FormatSeconds(St->GetPlayedSecondsLive()), Val);
		}
		AddGap(12.f);
		AddLine(Text(LOCTEXT("GearHint", "Your gear is in the inventory. Percent values are bonuses on top of the base."), 12, Soft(), false, true));
		break;
	}
	case 1:
		Lines({
			{ LOCTEXT("WeaponDamage", "Weapon damage"), A::GetWeaponDamageAttribute(), EFmt::Int },
			{ LOCTEXT("AttacksPerSecond", "Attacks per second"), A::GetAttacksPerSecondAttribute(), EFmt::Dec2 },
			{ LOCTEXT("AttackPower", "Attack power"), A::GetAttackPowerAttribute(), EFmt::Int },
			{ LOCTEXT("SpellPower", "Spell power"), A::GetSpellPowerAttribute(), EFmt::Int },
			{ LOCTEXT("PhysPct", "Physical damage"), A::GetPhysicalDamagePctAttribute(), EFmt::Pct },
			{ LOCTEXT("SpellPct", "Spell damage"), A::GetSpellDamagePctAttribute(), EFmt::Pct },
			{ LOCTEXT("Fire", "Fire damage"), A::GetFireDamageAttribute(), EFmt::Int },
			{ LOCTEXT("Cold", "Cold damage"), A::GetColdDamageAttribute(), EFmt::Int },
			{ LOCTEXT("Lightning", "Lightning damage"), A::GetLightningDamageAttribute(), EFmt::Int },
			{ LOCTEXT("Poison", "Poison damage"), A::GetPoisonDamageAttribute(), EFmt::Int },
			{ LOCTEXT("Shadow", "Shadow damage"), A::GetShadowDamageAttribute(), EFmt::Int },
			{ LOCTEXT("AtkSpeed", "Attack speed"), A::GetAttackSpeedPctAttribute(), EFmt::Pct },
			{ LOCTEXT("Crit", "Critical chance"), A::GetCritChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("CritMul", "Critical damage"), A::GetCritMultiplierAttribute(), EFmt::Pct },
			{ LOCTEXT("ArmorPen", "Armor penetration"), A::GetArmorPenAttribute(), EFmt::Int },
			{ LOCTEXT("Bleed", "Bleed chance"), A::GetBleedChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("PoisonCh", "Poison chance"), A::GetPoisonChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("Burn", "Burn chance"), A::GetBurnChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("Stun", "Stun chance"), A::GetStunChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("Multi", "Multistrike"), A::GetMultistrikeAttribute(), EFmt::Pct },
			{ LOCTEXT("Execute", "Execute damage"), A::GetExecuteDamageAttribute(), EFmt::Pct },
			{ LOCTEXT("Elite", "Damage vs elites and bosses"), A::GetDamageVsEliteBossAttribute(), EFmt::Pct },
			{ LOCTEXT("Area", "Area of effect"), A::GetAreaOfEffectAttribute(), EFmt::Pct },
			{ LOCTEXT("UltCharge", "Ultimate charge"), A::GetUltimateChargeAttribute(), EFmt::Pct },
			{ LOCTEXT("SpellLevel", "Granted spell level"), A::GetGrantedSpellLevelAttribute(), EFmt::Int } });
		break;
	case 2:
		Lines({
			{ LOCTEXT("Defense", "Armor"), A::GetDefenseAttribute(), EFmt::Int },
			{ LOCTEXT("DR", "Damage reduction"), A::GetDamageReductionAttribute(), EFmt::Pct },
			{ LOCTEXT("Block", "Block chance"), A::GetBlockChanceAttribute(), EFmt::Pct },
			{ LOCTEXT("FireRes", "Fire resistance"), A::GetFireResistAttribute(), EFmt::Int },
			{ LOCTEXT("ColdRes", "Cold resistance"), A::GetColdResistAttribute(), EFmt::Int },
			{ LOCTEXT("LightRes", "Lightning resistance"), A::GetLightningResistAttribute(), EFmt::Int },
			{ LOCTEXT("PoisonRes", "Poison resistance"), A::GetPoisonResistAttribute(), EFmt::Int },
			{ LOCTEXT("ShadowRes", "Shadow resistance"), A::GetShadowResistAttribute(), EFmt::Int },
			{ LOCTEXT("AllRes", "All resistances"), A::GetAllResistAttribute(), EFmt::Int },
			{ LOCTEXT("Tenacity", "Tenacity"), A::GetTenacityAttribute(), EFmt::Pct },
			{ LOCTEXT("Thorns", "Thorns"), A::GetThornsAttribute(), EFmt::Int },
			{ LOCTEXT("WinterWard", "Winter ward"), A::GetWinterWardAttribute(), EFmt::Int },
			{ LOCTEXT("LifeOnHit", "Life on hit"), A::GetLifeOnHitAttribute(), EFmt::Int },
			{ LOCTEXT("Lifesteal", "Lifesteal"), A::GetLifestealAttribute(), EFmt::Pct },
			{ LOCTEXT("SpellVamp", "Spell vamp"), A::GetSpellVampAttribute(), EFmt::Pct },
			{ LOCTEXT("LifeRegen", "Life regeneration"), A::GetLifeRegenAttribute(), EFmt::Dec1 },
			{ LOCTEXT("ManaRegen", "Mana regeneration"), A::GetManaRegenAttribute(), EFmt::Dec1 },
			{ LOCTEXT("ShieldKill", "Shield on kill"), A::GetShieldOnKillAttribute(), EFmt::Int } });
		break;
	case 3:
		Lines({
			{ LOCTEXT("Move", "Movement speed"), A::GetMoveSpeedAttribute(), EFmt::Pct },
			{ LOCTEXT("CDR", "Cooldown recovery"), A::GetCooldownRecoveryAttribute(), EFmt::Pct },
			{ LOCTEXT("Dodges", "Dodge charges"), A::GetDodgeChargesAttribute(), EFmt::Int },
			{ LOCTEXT("DodgeDist", "Dodge distance"), A::GetDodgeDistanceAttribute(), EFmt::Pct },
			{ LOCTEXT("Revive", "Revive speed"), A::GetReviveSpeedAttribute(), EFmt::Pct },
			{ LOCTEXT("Stealth", "Stealth"), A::GetStealthAttribute(), EFmt::Pct },
			{ LOCTEXT("Healing", "Healing done"), A::GetHealingDoneAttribute(), EFmt::Pct },
			{ LOCTEXT("MF", "Magic find"), A::GetMagicFindAttribute(), EFmt::Pct },
			{ LOCTEXT("GF", "Gold find"), A::GetGoldFindAttribute(), EFmt::Pct },
			{ LOCTEXT("XPGain", "Experience gain"), A::GetXPGainAttribute(), EFmt::Pct },
			{ LOCTEXT("MatFind", "Material find"), A::GetMaterialFindAttribute(), EFmt::Pct } });
		break;
	default:
	{
		const UDLHeroStatsComponent* St = UDLHeroStatsComponent::GetLocal(this);
		const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
		if (!St || !D) { AddLine(Text(LOCTEXT("NoStats", "No statistics yet."), 14, Soft())); break; }
		for (const FName& Id : D->GetProfileStatIds())
		{
			const FDLSocialStatRow* Row = D->GetStat(Id);
			const FText Label = (Row && !Row->DisplayName.IsEmpty()) ? Row->DisplayName : FText::FromName(Id);
			AddLabelValue(Label, UDLSocialUILibrary::FormatStat(this, Id, St->GetStat(Id)), Val);
		}
		break;
	}
	}
}

// ================================================================================================ party (O)

FText UDLPartyWindow::GetWindowTitle() const { return LOCTEXT("PartyTitle", "PARTY AND ALLIANCE"); }

void UDLPartyWindow::BuildTabs()
{
	AddTab(LOCTEXT("TabParty", "Party"), 0);
	AddTab(LOCTEXT("TabAlliance", "Alliance"), 1);
}

FString UDLPartyWindow::GetSignature() const
{
	const APlayerController* PC = GetOwningPlayer();
	const APlayerState* Me = PC ? PC->PlayerState : nullptr;
	FString Sig = FString::Printf(TEXT("%d"), ActiveTab);
	if (const UDLPartyUISubsystem* UI = UDLPartyUISubsystem::GetFor(PC)) Sig += UI->HasPendingInvite() ? TEXT("|inv") : TEXT("|-");
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
	if (!Parties || !Me) return Sig;
	APlayerState* MeMutable = const_cast<APlayerState*>(Me);
	for (const APlayerState* PS : Parties->GetGroupMembers(MeMutable, true))
	{
		if (!PS) continue;
		// Name, leader, rough distance (25 m steps): enough to keep the list current without rebuilding every frame.
		const APawn* P = PS->GetPawn();
		const APawn* MyPawn = Me->GetPawn();
		const int32 D25 = (P && MyPawn) ? FMath::RoundToInt(FVector::Dist(P->GetActorLocation(), MyPawn->GetActorLocation()) / 2500.f) : -1;
		Sig += FString::Printf(TEXT("|%s%d%d"), *HeroNameOf(PS), Parties->IsPartyLeader(PS) ? 1 : 0, D25);
	}
	return Sig;
}

void UDLPartyWindow::AddMemberRow(APlayerState* PS, bool bLeader, bool bIAmLeader, bool bSelf)
{
	UHorizontalBox* Row = AddRow(6.f);
	AddToRow(Row, Text(FText::FromString(bLeader ? TEXT("♛") : TEXT("  ")), 14, DLRoyalSlate::GoldBright(), true), false, 6.f);   // crown
	AddToRow(Row, Text(FText::FromString(HeroNameOf(PS)), 14, bSelf ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Parchment(), true), true);

	const ADLCharacterBase* C = Cast<ADLCharacterBase>(PS->GetPawn());
	const UAbilitySystemComponent* ASC = C ? C->GetAbilitySystemComponent() : nullptr;
	if (ASC) AddToRow(Row, Text(FText::Format(LOCTEXT("Lv", "Lv {0}"), FormatAttr(Attr(ASC, UDLAttributeSet::GetLevelAttribute()), EFmt::Int)), 13, DLRoyalSlate::Parchment()));
	const APlayerController* PC = GetOwningPlayer();
	const APawn* Mine = PC ? PC->GetPawn() : nullptr;
	if (!bSelf && C && Mine)
	{
		const int32 M = FMath::RoundToInt(FVector::Dist(C->GetActorLocation(), Mine->GetActorLocation()) / 100.f);
		AddToRow(Row, Text(FText::Format(LOCTEXT("Meters", "{0} m"), FText::AsNumber(M)), 12, Soft()));
	}
	if (bIAmLeader && !bSelf)
	{
		TWeakObjectPtr<APlayerState> Weak(PS);
		TWeakObjectPtr<APlayerController> WeakPC(GetPC());
		AddToRow(Row, Button(LOCTEXT("Promote", "Make leader"), [Weak, WeakPC]()
		{
			if (UDLSocialComponent* S = WeakPC.IsValid() ? WeakPC->FindComponentByClass<UDLSocialComponent>() : nullptr) { if (Weak.IsValid()) S->Server_PromoteToLeader(Weak.Get()); }
		}), false, 6.f);
		AddToRow(Row, Button(LOCTEXT("Kick", "Remove"), [Weak, WeakPC]()
		{
			if (UDLSocialComponent* S = WeakPC.IsValid() ? WeakPC->FindComponentByClass<UDLSocialComponent>() : nullptr) { if (Weak.IsValid()) S->Server_KickFromParty(Weak.Get()); }
		}), false, 0.f);
	}
}

void UDLPartyWindow::Rebuild()
{
	APlayerController* PC = GetPC();
	APlayerState* Me = PC ? PC->PlayerState : nullptr;
	UDLPartyUISubsystem* UI = UDLPartyUISubsystem::GetFor(PC);
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
	TWeakObjectPtr<UDLPartyUISubsystem> WeakUI(UI);
	TWeakObjectPtr<UDLPartyWindow> Self(this);

	if (UI && UI->HasPendingInvite())
	{
		UHorizontalBox* Row = AddRow(10.f);
		const FString From = HeroNameOf(UI->GetPendingInviteFrom());
		AddToRow(Row, Text(FText::Format(LOCTEXT("InviteFrom", "{0} invites you to a group."), FText::FromString(From)), 14, DLRoyalSlate::GoldBright(), true), true);
		AddToRow(Row, Button(LOCTEXT("Accept", "Accept"), [WeakUI, Self]() { if (WeakUI.IsValid()) WeakUI->AnswerPendingInvite(true); if (Self.IsValid()) Self->MarkDirty(); }), false, 6.f);
		AddToRow(Row, Button(LOCTEXT("Decline", "Decline"), [WeakUI, Self]() { if (WeakUI.IsValid()) WeakUI->AnswerPendingInvite(false); if (Self.IsValid()) Self->MarkDirty(); }), false, 0.f);
	}

	bool bFound = false;
	const FDLParty MyParty = (Parties && Me) ? Parties->GetPartyOf(Me, bFound) : FDLParty();
	const bool bIAmLeader = bFound && MyParty.Leader == Me;

	if (ActiveTab == 0)
	{
		AddLine(Heading(LOCTEXT("YourParty", "YOUR PARTY")), 8.f);
		if (!bFound)
		{
			AddLine(Text(LOCTEXT("Solo", "You are not in a party. Type a name below, or target a hero and press \"Invite target\"."), 13, Soft(), false, true));
		}
		else
		{
			for (APlayerState* PS : MyParty.Members) if (PS) AddMemberRow(PS, PS == MyParty.Leader, bIAmLeader, PS == Me);
			AddGap(6.f);
			AddLine(Text(FText::Format(LOCTEXT("PartyCount", "{0} / 4 heroes"), FText::AsNumber(MyParty.Members.Num())), 12, Soft()));
		}
	}
	else
	{
		AddLine(Heading(LOCTEXT("YourAlliance", "YOUR ALLIANCE")), 8.f);
		const FDLAlliance* Al = (bFound && MyParty.AllianceId.IsValid() && Parties) ? Parties->FindAlliance(MyParty.AllianceId) : nullptr;
		if (!Al)
		{
			AddLine(Text(LOCTEXT("NoAlliance", "Your party is not in an alliance. A party leader can invite another party's leader (up to 4 parties, 16 heroes)."), 13, Soft(), false, true));
		}
		else
		{
			int32 N = 0;
			for (const FGuid& Pid : Al->PartyIds)
			{
				const FDLParty* P = Parties->FindParty(Pid);
				if (!P) continue;
				++N;
				AddLine(Text(FText::Format(LOCTEXT("PartyN", "Party {0}{1}"), FText::AsNumber(N), Pid == Al->LeaderPartyId ? LOCTEXT("Lead", "  (alliance leader)") : FText::GetEmpty()), 13, DLRoyalSlate::Gold(), true), 4.f);
				for (APlayerState* PS : P->Members) if (PS) AddMemberRow(PS, PS == P->Leader, false, PS == Me);
				AddGap(6.f);
			}
		}
	}

	// Footer: invite by name (kept across rebuilds), invite target, leave.
	if (!NameInput)
	{
		NameInput = NewObject<UDLRoyalTextInput>(this);
		NameInput->Hint = LOCTEXT("NameHint", "Hero name");
		NameInput->OnCommit = [Self, WeakUI](const FString& Name, bool bEnter)
		{
			if (bEnter && WeakUI.IsValid() && !Name.TrimStartAndEnd().IsEmpty() && Self.IsValid())
			{
				WeakUI->InviteByName(Name.TrimStartAndEnd(), Self->ActiveTab == 1);
				Self->NameInput->SetText(FString());
			}
		};
	}
	USizeBox* InputBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	InputBox->SetWidthOverride(220.f);
	InputBox->SetContent(NameInput);
	AddFooter(InputBox);
	AddFooter(Button(ActiveTab == 1 ? LOCTEXT("InviteAl", "Invite to alliance") : LOCTEXT("Invite", "Invite"), [Self, WeakUI]()
	{
		if (!Self.IsValid() || !WeakUI.IsValid() || !Self->NameInput) return;
		const FString Name = Self->NameInput->GetText().TrimStartAndEnd();
		if (!Name.IsEmpty()) { WeakUI->InviteByName(Name, Self->ActiveTab == 1); Self->NameInput->SetText(FString()); }
	}));
	AddFooter(Button(LOCTEXT("InviteTarget", "Invite target"), [WeakUI]() { if (WeakUI.IsValid()) WeakUI->InviteNearestOrTarget(); }));
	if (bFound)
	{
		AddFooter(Button(LOCTEXT("Leave", "Leave party"), [WeakUI, Self]() { if (WeakUI.IsValid()) WeakUI->LeaveParty(); if (Self.IsValid()) Self->MarkDirty(); }));
		if (MyParty.AllianceId.IsValid())
		{
			AddFooter(Button(LOCTEXT("LeaveAl", "Leave alliance"), [WeakUI, Self]() { if (WeakUI.IsValid()) WeakUI->LeaveAlliance(); if (Self.IsValid()) Self->MarkDirty(); }));
		}
	}
}

// ================================================================================================ titles (Y)

FText UDLTitlesWindow::GetWindowTitle() const { return LOCTEXT("TitlesTitle", "TITLES AND ACHIEVEMENTS"); }

void UDLTitlesWindow::BuildTabs()
{
	AddTab(LOCTEXT("TabAllTitles", "All"), 0);
	AddTab(LOCTEXT("TabOwned", "Earned"), 1);
}

void UDLTitlesWindow::OnShown(bool bInShown)
{
	if (bInShown && !bBound)
	{
		if (UDLTitleComponent* T = UDLTitleComponent::GetLocal(this))
		{
			T->OnEquipFailed.AddUniqueDynamic(this, &UDLTitlesWindow::HandleEquipFailed);
			bBound = true;
		}
	}
	if (bInShown) Status = FText::GetEmpty();
	Super::OnShown(bInShown);
}

void UDLTitlesWindow::HandleEquipFailed(FName TitleId, FText Reason)
{
	Status = Reason;
	MarkDirty();
}

FString UDLTitlesWindow::GetSignature() const
{
	const UDLTitleComponent* T = UDLTitleComponent::GetLocal(this);
	if (!T) return TEXT("none");
	const int32 Cd = FMath::CeilToInt(T->GetSwapCooldownRemaining());
	return FString::Printf(TEXT("%d|%s|%d|%d|%d|%s"), ActiveTab, *T->GetEquippedTitle().ToString(), T->GetOwnedTitles().Num(), T->IsBonusActive() ? 1 : 0, Cd, *Status.ToString());
}

void UDLTitlesWindow::Rebuild()
{
	UDLTitleComponent* T = UDLTitleComponent::GetLocal(this);
	if (!T) { AddLine(Text(LOCTEXT("NoTitles", "Titles are not available here."), 14, Soft())); return; }
	TWeakObjectPtr<UDLTitleComponent> WeakT(T);
	TWeakObjectPtr<UDLTitlesWindow> Self(this);

	// Header: equipped title, its bonus state, swap cooldown.
	{
		UHorizontalBox* Row = AddRow(4.f);
		AddToRow(Row, Text(LOCTEXT("Equipped", "Equipped:"), 14, DLRoyalSlate::Parchment()), false, 8.f);
		if (T->GetEquippedTitle().IsNone()) AddToRow(Row, Text(LOCTEXT("NoneEq", "none"), 14, Soft()), true);
		else AddToRow(Row, Text(T->GetEquippedTitleText(), 15, T->GetEquippedTitleColor(), true), true);
		if (!T->GetEquippedTitle().IsNone())
		{
			AddToRow(Row, Button(LOCTEXT("Remove", "Remove title"), [WeakT, Self]() { if (WeakT.IsValid()) WeakT->RequestEquip(NAME_None); if (Self.IsValid()) Self->MarkDirty(); }), false, 0.f);
		}
		if (!T->GetEquippedTitle().IsNone())
		{
			AddLine(Text(T->IsBonusActive() ? LOCTEXT("BonusOn", "Bonus active.") : LOCTEXT("BonusOff", "Bonus inactive right now (its condition is not met)."), 12, T->IsBonusActive() ? DLRoyalSlate::Gold() : Soft()), 2.f);
		}
		const float Cd = T->GetSwapCooldownRemaining();
		if (Cd > 0.f) AddLine(Text(FText::Format(LOCTEXT("Cooldown", "You can change titles again in {0} s."), FText::AsNumber(FMath::CeilToInt(Cd))), 12, Soft()), 2.f);
		if (!Status.IsEmpty()) AddLine(Text(Status, 12, FLinearColor(0.85f, 0.25f, 0.2f, 1.f)), 2.f);
		AddLine(Text(FText::Format(LOCTEXT("OwnedCount", "{0} titles earned. Only the equipped title gives its bonus."), FText::AsNumber(T->GetOwnedTitles().Num())), 12, Soft()), 10.f);
	}

	const TArray<FDLTitleView> Views = T->GetTitleViews(NAME_None, ActiveTab == 1);
	if (Views.Num() == 0) AddLine(Text(LOCTEXT("NoneYet", "No titles yet. They come from achievements: explore, fight, survive."), 13, Soft(), false, true));
	for (const FDLTitleView& V : Views)
	{
		const FLinearColor TierCol = UDLTitleComponent::GetTierColor(V.Row.Tier);
		UHorizontalBox* Row = AddRow(1.f);
		AddToRow(Row, Text(V.Row.Title, 15, V.bOwned ? TierCol : TierCol * FLinearColor(0.55f, 0.55f, 0.55f, 1.f), true), true);
		if (V.bEquipped) AddToRow(Row, Text(LOCTEXT("EquippedTag", "EQUIPPED"), 12, DLRoyalSlate::GoldBright(), true), false, 0.f);
		else if (V.bOwned)
		{
			const FName Id = V.TitleId;
			AddToRow(Row, Button(LOCTEXT("Equip", "Equip"), [WeakT, Self, Id]() { if (WeakT.IsValid()) WeakT->RequestEquip(Id); if (Self.IsValid()) Self->MarkDirty(); }), false, 0.f);
		}
		else if (V.Row.ProgressTarget > 0)
		{
			FNumberFormattingOptions O; O.SetUseGrouping(true);
			AddToRow(Row, Text(FText::Format(LOCTEXT("Progress", "{0} / {1}"), FText::AsNumber(FMath::Min(V.Progress, V.Row.ProgressTarget), &O), FText::AsNumber(V.Row.ProgressTarget, &O)), 12, Soft()), false, 0.f);
		}
		if (!V.Row.Achievement.IsEmpty() || !V.Row.Condition.IsEmpty())
		{
			AddLine(Text(FText::Format(LOCTEXT("AchLine", "{0}: {1}"), V.Row.Achievement, V.Row.Condition), 12, DLRoyalSlate::Parchment(), false, true), 1.f);
		}
		if (!V.Row.EquipBonus.IsEmpty()) AddLine(Text(FText::Format(LOCTEXT("BonusLine", "When equipped: {0}"), V.Row.EquipBonus), 12, DLRoyalSlate::Gold(), false, true), 10.f);
		else AddGap(8.f);
	}
}

// ================================================================================================ leaderboards (L)

FText UDLLeaderboardWindow::GetWindowTitle() const { return LOCTEXT("BoardsTitle", "LEADERBOARDS"); }

void UDLLeaderboardWindow::BuildTabs()
{
	TabIds.Reset();
	if (const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this)) TabIds = D->GetBoardTabs();
	if (!TabIds.Contains(FName(TEXT("Fallen")))) TabIds.Add(FName(TEXT("Fallen")));
	for (int32 i = 0; i < TabIds.Num(); ++i)
	{
		const FName Id = TabIds[i];
		AddTab(Id == FName(TEXT("Fallen")) ? LOCTEXT("TabFallen", "Hall of the Fallen") : FText::FromName(Id), i);
	}
}

FName UDLLeaderboardWindow::TabName(int32 Index) const { return TabIds.IsValidIndex(Index) ? TabIds[Index] : NAME_None; }
bool UDLLeaderboardWindow::IsFallenTab() const { return TabName(ActiveTab) == FName(TEXT("Fallen")); }

void UDLLeaderboardWindow::OnShown(bool bInShown)
{
	if (bInShown && !bBound)
	{
		if (UDLLeaderboardComponent* L = UDLLeaderboardComponent::GetLocal(this))
		{
			L->OnBoardPage.AddUniqueDynamic(this, &UDLLeaderboardWindow::HandleBoardPage);
			L->OnFallenPage.AddUniqueDynamic(this, &UDLLeaderboardWindow::HandleFallenPage);
			bBound = true;
		}
	}
	if (bInShown) LastTab = -1;   // ask the server again: boards change while the window is closed
	Super::OnShown(bInShown);
}

void UDLLeaderboardWindow::HandleBoardPage(const FDLLeaderboardPage& Page)
{
	if (Page.BoardId != Board) return;
	BoardPage = Page;
	++Serial;
	MarkDirty();
}

void UDLLeaderboardWindow::HandleFallenPage(const FDLFallenPage& Page)
{
	FallenPage = Page;
	++Serial;
	MarkDirty();
}

void UDLLeaderboardWindow::SelectBoard(FName BoardId, int32 InOffset)
{
	Board = BoardId;
	Offset = FMath::Max(0, InOffset);
	BoardPage = FDLLeaderboardPage();
	FDLLeaderboardPage Cached;
	if (Offset == 0 && UDLLeaderboardComponent::LoadCachedBoard(BoardId, Cached)) BoardPage = Cached;   // shown until the server answers
	if (UDLLeaderboardComponent* L = UDLLeaderboardComponent::GetLocal(this)) L->RequestBoard(BoardId, Offset, PageSize);
	++Serial;
	MarkDirty();
}

void UDLLeaderboardWindow::SelectFallen(EDLFallenSort Sort, int32 InOffset)
{
	FallenSort = Sort;
	Offset = FMath::Max(0, InOffset);
	FDLFallenPage Cached;
	if (Offset == 0 && UDLLeaderboardComponent::LoadCachedFallen(Cached) && Cached.Sort == Sort) FallenPage = Cached;
	if (UDLLeaderboardComponent* L = UDLLeaderboardComponent::GetLocal(this)) L->RequestFallen(Sort, Offset, PageSize);
	++Serial;
	MarkDirty();
}

FString UDLLeaderboardWindow::GetSignature() const
{
	return FString::Printf(TEXT("%d|%s|%d|%d|%d"), ActiveTab, *Board.ToString(), Offset, static_cast<int32>(FallenSort), Serial);
}

void UDLLeaderboardWindow::Rebuild()
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	TWeakObjectPtr<UDLLeaderboardWindow> Self(this);

	// A new tab (or a reopened window): pick its first board / the newest fallen and ask the server.
	if (LastTab != ActiveTab)
	{
		LastTab = ActiveTab;
		if (IsFallenTab()) { SelectFallen(FallenSort, 0); return; }
		const TArray<FName> Boards = D ? D->GetBoardsInTab(TabName(ActiveTab)) : TArray<FName>();
		if (Boards.Num() > 0) { SelectBoard(Boards.Contains(Board) ? Board : Boards[0], 0); return; }
	}

	if (IsFallenTab())
	{
		UHorizontalBox* Sorts = AddRow(10.f);
		auto SortButton = [this, Self, Sorts](const FText& Label, EDLFallenSort S)
		{
			UButton* B = Button(Label, [Self, S]() { if (Self.IsValid()) Self->SelectFallen(S, 0); });
			AddToRow(Sorts, B, false, 8.f);
			if (UTextBlock* T = Cast<UTextBlock>(B->GetChildAt(0))) T->SetColorAndOpacity(FSlateColor(S == FallenSort ? DLRoyalSlate::GoldBright() : Soft()));
		};
		SortButton(LOCTEXT("Newest", "Newest"), EDLFallenSort::Newest);
		SortButton(LOCTEXT("HighestLevel", "Highest level"), EDLFallenSort::HighestLevel);
		SortButton(LOCTEXT("LongestLife", "Longest life"), EDLFallenSort::LongestLife);
		if (FallenPage.Records.Num() == 0) AddLine(Text(LOCTEXT("NoFallen", "No hero has fallen yet. Keep it that way."), 13, Soft()));
		int32 Rank = FallenPage.Offset;
		for (const FDLFallenRecord& R : FallenPage.Records)
		{
			++Rank;
			UHorizontalBox* Row = AddRow(1.f);
			AddToRow(Row, Text(FText::AsNumber(Rank), 13, Soft()), false, 10.f);
			AddToRow(Row, Text(FText::FromString(R.HeroName), 14, DLRoyalSlate::Parchment(), true), true);
			AddToRow(Row, Text(FText::Format(LOCTEXT("Lv", "Lv {0}"), FText::AsNumber(R.Level)), 13, DLRoyalSlate::Gold()));
			AddToRow(Row, Text(FormatSeconds(R.PlayedSeconds), 12, Soft()));
			AddToRow(Row, Text(UDLSocialUILibrary::FormatAgo(R.DiedUtcTicks), 12, Soft()), false, 0.f);
			AddLine(Text(UDLSocialUILibrary::DescribeDeath(R), 12, Soft(), false, true), 8.f);
		}
	}
	else
	{
		// Board buttons of this tab.
		UHorizontalBox* Boards = AddRow(10.f);
		const TArray<FName> Ids = D ? D->GetBoardsInTab(TabName(ActiveTab)) : TArray<FName>();
		for (const FName& Id : Ids)
		{
			FDLLeaderboardRow Row;
			const FText Label = (D && D->GetBoardRow(Id, Row) && !Row.DisplayName.IsEmpty()) ? Row.DisplayName : FText::FromName(Id);
			UButton* B = Button(Label, [Self, Id]() { if (Self.IsValid()) Self->SelectBoard(Id, 0); }, 11);
			AddToRow(Boards, B, false, 6.f);
			if (UTextBlock* T = Cast<UTextBlock>(B->GetChildAt(0))) T->SetColorAndOpacity(FSlateColor(Id == Board ? DLRoyalSlate::GoldBright() : Soft()));
		}
		FDLLeaderboardRow Info;
		if (D && D->GetBoardRow(Board, Info) && !Info.Description.IsEmpty()) AddLine(Text(Info.Description, 12, Soft(), false, true), 8.f);

		if (BoardPage.Entries.Num() == 0) AddLine(Text(LOCTEXT("Empty", "Nobody on this board yet."), 13, Soft()));
		for (const FDLLeaderboardEntry& E : BoardPage.Entries)
		{
			UHorizontalBox* Row = AddRow(3.f);
			const FLinearColor NameCol = E.bIsMe ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Parchment();
			USizeBox* RankBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			RankBox->SetWidthOverride(48.f);
			RankBox->SetContent(Text(FText::AsNumber(E.Rank), 14, UDLSocialUILibrary::GetRankColor(E.Rank), true));
			AddToRow(Row, RankBox, false, 6.f);
			const FString Name = E.bFallen ? E.Name + TEXT("  †") : E.Name;   // dagger = fallen
			AddToRow(Row, Text(FText::FromString(Name), 14, NameCol, true), true);
			if (!E.TitleId.IsNone()) AddToRow(Row, Text(UDLSocialUILibrary::GetTitleText(this, E.TitleId), 12, UDLSocialUILibrary::GetTitleColor(this, E.TitleId)));
			AddToRow(Row, Text(UDLSocialUILibrary::FormatAccount(E.AccountName, E.AccountPlatform), 12, Soft()));
			if (E.Level > 0) AddToRow(Row, Text(FText::Format(LOCTEXT("Lv", "Lv {0}"), FText::AsNumber(E.Level)), 12, DLRoyalSlate::Gold()));
			AddToRow(Row, Text(UDLSocialUILibrary::FormatBoardValue(this, Board, E.Value), 14, DLRoyalSlate::GoldBright(), true), false, 0.f);
		}
		if (BoardPage.Mine.Rank > 0)
		{
			AddGap(8.f);
			AddLine(Text(FText::Format(LOCTEXT("Mine", "You: #{0}  ({1})"), FText::AsNumber(BoardPage.Mine.Rank), UDLSocialUILibrary::FormatBoardValue(this, Board, BoardPage.Mine.Value)), 13, DLRoyalSlate::GoldBright(), true));
		}
	}

	// Paging.
	const int32 Total = IsFallenTab() ? FallenPage.Total : BoardPage.Total;
	const bool bPrev = Offset > 0;
	const bool bNext = Offset + PageSize < Total;
	AddFooter(Button(LOCTEXT("Prev", "Previous"), [Self]()
	{
		if (!Self.IsValid()) return;
		if (Self->IsFallenTab()) Self->SelectFallen(Self->FallenSort, Self->Offset - PageSize); else Self->SelectBoard(Self->Board, Self->Offset - PageSize);
	}, 12, bPrev));
	AddFooter(Button(LOCTEXT("Next", "Next"), [Self]()
	{
		if (!Self.IsValid()) return;
		if (Self->IsFallenTab()) Self->SelectFallen(Self->FallenSort, Self->Offset + PageSize); else Self->SelectBoard(Self->Board, Self->Offset + PageSize);
	}, 12, bNext));
	if (Total > 0)
	{
		AddFooter(Text(FText::Format(LOCTEXT("Range", "{0}-{1} of {2}"), FText::AsNumber(Offset + 1), FText::AsNumber(FMath::Min(Offset + PageSize, Total)), FText::AsNumber(Total)), 12, Soft()));
	}
}

#undef LOCTEXT_NAMESPACE
