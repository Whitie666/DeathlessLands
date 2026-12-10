#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLGameplayAbility_Skill.h"
#include "CoreSystems/Death/DLGameplayAbility_Revive.h"
#include "AbilitySystemComponent.h"
#include "Engine/DataTable.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#if __has_include("Crafting/DLSkillSupportComponent.h")
#include "Crafting/DLSkillSupportComponent.h"   // support gems (crafting pack)
#include "RedUltimates/DLRedUltimateRuntime.h"   // boss_ultimates
#define DL_WITH_SUPPORT_GEMS 1
#else
#define DL_WITH_SUPPORT_GEMS 0
#endif

namespace
{
	template<typename T>
	const T* FindRowFast(const UDataTable* Table, FName Row)
	{
		return Table ? Table->FindRow<T>(Row, TEXT(""), /*bWarnIfRowMissing*/ false) : nullptr;
	}

	FName NameOrNone(const FString& S) { return S.IsEmpty() ? NAME_None : FName(*S); }
}

void UDLSkillDataSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	// Small tables (DT_SkillCards is ~4 MB of CSV, loads in well under a second). Loaded once per game instance.
	Tuning = S->SkillTuningTable.LoadSynchronous();
	SkillCards = S->SkillCardsTable.LoadSynchronous();
	GeneralCards = S->GeneralCardsTable.LoadSynchronous();
	CursedCards = S->CursedCardsTable.LoadSynchronous();
	UltUpgrades = S->UltimateUpgradeTable.LoadSynchronous();
	Quality = S->CardQualityTable.LoadSynchronous();
	Schedule = S->LevelScheduleTable.LoadSynchronous();
	Statuses = S->StatusEffectsTable.LoadSynchronous();
	VFXSlots = S->VFXSlotsTable.LoadSynchronous();
	VFXOverrides = S->SkillVFXOverridesTable.LoadSynchronous();
	DefaultAbility = S->DefaultSkillAbility.LoadSynchronous();
	if (!DefaultAbility) { DefaultAbility = UDLGameplayAbility_Skill::StaticClass(); }
	BuildIndexes();
	PreloadVFXSlots();
}

void UDLSkillDataSubsystem::PreloadVFXSlots()
{
	if (IsRunningDedicatedServer() || !VFXSlots || !UAssetManager::IsInitialized()) { return; }
	TArray<FSoftObjectPath> Paths;
	VFXSlots->ForeachRow<FDLVFXSlotRow>(TEXT("PreloadVFXSlots"), [&Paths](const FName&, const FDLVFXSlotRow& Row)
	{
		if (!Row.Asset.IsNull()) { Paths.AddUnique(Row.Asset.ToSoftObjectPath()); }
	});
	if (Paths.Num() > 0)
	{
		VFXPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(),
			FStreamableManager::DefaultAsyncLoadPriority);
	}
}

void UDLSkillDataSubsystem::Deinitialize()
{
	if (VFXPreloadHandle.IsValid()) { VFXPreloadHandle->ReleaseHandle(); VFXPreloadHandle.Reset(); }
	CardsBySkill.Empty();
	CardFlagCache.Empty();
	AbilityClassCache.Empty();
	Super::Deinitialize();
}

UDLSkillDataSubsystem* UDLSkillDataSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* GI = UGameplayStatics::GetGameInstance(WorldContext);
	return GI ? GI->GetSubsystem<UDLSkillDataSubsystem>() : nullptr;
}

void UDLSkillDataSubsystem::BuildIndexes()
{
	if (Tuning)
	{
		AllSkills = Tuning->GetRowNames();
		for (const FName& Name : AllSkills)
		{
			const FDLSkillTuningRow* R = Tuning->FindRow<FDLSkillTuningRow>(Name, TEXT(""));
			if (!R) { continue; }
			if (R->Pool == TEXT("Starting"))
			{
				StartingByWeapon.FindOrAdd(R->Weapon).Add(Name);
				WeaponPoolByWeapon.FindOrAdd(R->Weapon).Add(Name); // starting spells are also in the weapon's pool later
				AllStarting.Add(Name);
				AllWeaponPool.Add(Name);
			}
			else if (R->Pool == TEXT("Weapon"))
			{
				WeaponPoolByWeapon.FindOrAdd(R->Weapon).Add(Name);
				AllWeaponPool.Add(Name);
			}
			else if (R->Pool == TEXT("General"))
			{
				GeneralPool.Add(Name);
			}
			else if (R->Pool == TEXT("Core") && UDLAbilitySettings::Get()->CoreSkillsInUnlockPool.Contains(Name))
			{
				GeneralPool.Add(Name); // Revive: in every weapon's random pool
			}
			else if (R->Source == EDLSkillSource::Ultimate && !R->UltimateBoss.IsNone())
			{
				UltimatesByBoss.FindOrAdd(R->UltimateBoss).Add(Name);
			}
		}
	}
	if (SkillCards)
	{
		SkillCards->ForeachRow<FDLSkillCardRow>(TEXT("Index"), [this](const FName& Key, const FDLSkillCardRow& Row)
		{
			CardsBySkill.FindOrAdd(Row.Skill).Add(Key);
			FGameplayTagContainer Flags;
			if (!Row.Flags.IsEmpty()) { DLAbilityTags::ParseTagList(Row.Flags, Flags); }
			CardFlagCache.Add(Key, Flags);
		});
	}
	if (UltUpgrades)
	{
		UltUpgrades->ForeachRow<FDLUltimateUpgradeRow>(TEXT("Index"), [this](const FName& Key, const FDLUltimateUpgradeRow& Row)
		{
			FGameplayTagContainer Flags;
			if (!Row.Flags.IsEmpty()) { DLAbilityTags::ParseTagList(Row.Flags, Flags); }
			CardFlagCache.Add(Key, Flags);
		});
	}
	if (GeneralCards) { GeneralCardRows = GeneralCards->GetRowNames(); }
	if (CursedCards) { CursedCardRows = CursedCards->GetRowNames(); }

	QualityByEnum.SetNum(int32(EDLCardQuality::Cursed) + 1);
	if (Quality)
	{
		const UEnum* E = StaticEnum<EDLCardQuality>();
		for (int32 i = 0; i < QualityByEnum.Num(); ++i)
		{
			const FName RowName(*E->GetNameStringByIndex(i));
			if (const FDLCardQualityRow* R = Quality->FindRow<FDLCardQualityRow>(RowName, TEXT(""), false))
			{
				QualityByEnum[i] = *R;
			}
		}
	}
	UE_LOG(LogDLAbilities, Log, TEXT("Skill data: %d skills, %d skill-card pools, %d general, %d cursed cards"),
		AllSkills.Num(), CardsBySkill.Num(), GeneralCardRows.Num(), CursedCardRows.Num());
}

// ------------------------------------------------------------------------------------------------ rows

const FDLSkillTuningRow* UDLSkillDataSubsystem::GetTuning(FName Skill) const { return FindRowFast<FDLSkillTuningRow>(Tuning, Skill); }
const FDLSkillCardRow* UDLSkillDataSubsystem::GetSkillCard(FName Row) const { return FindRowFast<FDLSkillCardRow>(SkillCards, Row); }
const FDLGeneralCardRow* UDLSkillDataSubsystem::GetGeneralCard(FName Row) const { return FindRowFast<FDLGeneralCardRow>(GeneralCards, Row); }
const FDLCursedCardRow* UDLSkillDataSubsystem::GetCursedCard(FName Row) const { return FindRowFast<FDLCursedCardRow>(CursedCards, Row); }
const FDLUltimateUpgradeRow* UDLSkillDataSubsystem::GetUltimateUpgrade(FName Row) const { return FindRowFast<FDLUltimateUpgradeRow>(UltUpgrades, Row); }
const FDLStatusEffectRow* UDLSkillDataSubsystem::GetStatus(FName Status) const { return FindRowFast<FDLStatusEffectRow>(Statuses, Status); }
const FDLVFXSlotRow* UDLSkillDataSubsystem::GetVFXSlot(FName Slot) const { return FindRowFast<FDLVFXSlotRow>(VFXSlots, Slot); }
const FDLSkillVFXOverrideRow* UDLSkillDataSubsystem::GetVFXOverride(FName Skill) const { return FindRowFast<FDLSkillVFXOverrideRow>(VFXOverrides, Skill); }

const FDLCardQualityRow* UDLSkillDataSubsystem::GetQuality(EDLCardQuality Q) const
{
	return QualityByEnum.IsValidIndex(int32(Q)) ? &QualityByEnum[int32(Q)] : nullptr;
}

const TArray<FName>& UDLSkillDataSubsystem::GetCardsForSkill(FName Skill) const
{
	const TArray<FName>* Found = CardsBySkill.Find(Skill);
	return Found ? *Found : NoCards;
}

FText UDLSkillDataSubsystem::GetSkillDisplayName(FName Skill) const
{
	const FDLSkillTuningRow* R = GetTuning(Skill);
	return R ? R->DisplayName : FText::FromName(Skill);
}

TSoftObjectPtr<UTexture2D> UDLSkillDataSubsystem::GetSkillIcon(FName Skill) const
{
	const FDLSkillTuningRow* R = GetTuning(Skill);
	if (!R || R->IconPath.IsEmpty()) { return nullptr; }
	FString Path = R->IconPath;
	Path.RemoveFromEnd(TEXT(".png"));
	const FString Asset = FPaths::GetBaseFilename(Path);
	return TSoftObjectPtr<UTexture2D>(FSoftObjectPath(UDLAbilitySettings::Get()->IconRoot + Path + TEXT(".") + Asset));
}

FLinearColor UDLSkillDataSubsystem::GetQualityColour(EDLCardQuality Q) const
{
	const FDLCardQualityRow* R = GetQuality(Q);
	return R && !R->Colour.IsEmpty() ? FLinearColor(FColor::FromHex(R->Colour)) : FLinearColor::White;
}

TSubclassOf<UGameplayAbility> UDLSkillDataSubsystem::GetAbilityClass(FName Skill) const
{
	if (const TSubclassOf<UGameplayAbility>* Cached = AbilityClassCache.Find(Skill)) { return *Cached; }
	TSubclassOf<UGameplayAbility> Result = DefaultAbility;
	if (const FDLSkillTuningRow* R = GetTuning(Skill))
	{
		if (!R->AbilityClassOverride.IsNull())
		{
			if (UClass* C = R->AbilityClassOverride.LoadSynchronous()) { Result = C; }
			else if (Skill == FName(TEXT("Revive")))
			{
				// GA_Revive BP not made yet: the native channel still revives (the generic skill would only heal).
				Result = UDLGameplayAbility_Revive::StaticClass();
				UE_LOG(LogDLAbilities, Warning, TEXT("Revive: AbilityClassOverride %s not found, using UDLGameplayAbility_Revive"), *R->AbilityClassOverride.ToString());
			}
			else { UE_LOG(LogDLAbilities, Warning, TEXT("%s: AbilityClassOverride %s not found, using the generic skill ability"), *Skill.ToString(), *R->AbilityClassOverride.ToString()); }
		}
	}
	AbilityClassCache.Add(Skill, Result);
	return Result;
}

// ------------------------------------------------------------------------------------------------ pools

TArray<FName> UDLSkillDataSubsystem::GetStartingPool(FName Weapon) const
{
	if (Weapon.IsNone() || Weapon == UDLAbilitySettings::Get()->RandomArchetypeName) { return AllStarting; }
	const TArray<FName>* P = StartingByWeapon.Find(Weapon);
	return P ? *P : AllStarting;
}

TArray<FName> UDLSkillDataSubsystem::GetUnlockPool(FName Weapon) const
{
	TArray<FName> Out = GeneralPool;
	if (Weapon.IsNone() || Weapon == UDLAbilitySettings::Get()->RandomArchetypeName) { Out.Append(AllWeaponPool); }
	else if (const TArray<FName>* P = WeaponPoolByWeapon.Find(Weapon)) { Out.Append(*P); }
	return Out;
}

TArray<FName> UDLSkillDataSubsystem::GetUltimatesForBoss(FName BossId) const
{
	const TArray<FName>* P = UltimatesByBoss.Find(BossId);
	return P ? *P : TArray<FName>();
}

TArray<FName> UDLSkillDataSubsystem::RollSkillChoices(FName Weapon, int32 Count, const TSet<FName>& Known, FRandomStream& Rng) const
{
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	TArray<TPair<FName, float>> Weighted;
	for (const FName& N : GetUnlockPool(Weapon))
	{
		if (Known.Contains(N)) { continue; }
		const FDLSkillTuningRow* R = GetTuning(N);
		const float W = (R && R->Pool == TEXT("General")) ? S->GeneralPoolWeight : S->WeaponPoolWeight;
		if (W > 0.f) { Weighted.Emplace(N, W); }
	}
	TArray<FName> Out;
	while (Out.Num() < Count && Weighted.Num() > 0)
	{
		float Total = 0.f;
		for (const auto& P : Weighted) { Total += P.Value; }
		float Pick = Rng.FRandRange(0.f, Total);
		int32 Idx = 0;
		for (; Idx < Weighted.Num() - 1; ++Idx) { Pick -= Weighted[Idx].Value; if (Pick <= 0.f) { break; } }
		Out.Add(Weighted[Idx].Key);
		Weighted.RemoveAtSwap(Idx);
	}
	return Out;
}

// ------------------------------------------------------------------------------------------------ schedule

TArray<FDLLevelReward> UDLSkillDataSubsystem::GetRewardsForLevel(int32 Level) const
{
	TArray<FDLLevelReward> Out;
	if (!Schedule) { return Out; }
	const UEnum* QEnum = StaticEnum<EDLCardQuality>();
	Schedule->ForeachRow<FDLLevelScheduleRow>(TEXT("Schedule"), [&](const FName&, const FDLLevelScheduleRow& R)
	{
		if (Level < R.FromLevel || (R.ToLevel > 0 && Level > R.ToLevel)) { return; }
		if (R.Every > 1 && (Level - R.FromLevel) % R.Every != 0) { return; }
		FDLLevelReward Reward;
		Reward.Level = Level;
		Reward.Event = R.Event;
		Reward.Choices = FMath::Max(1, R.Choices);
		const int64 Q = R.MinQuality.IsEmpty() ? INDEX_NONE : QEnum->GetValueByNameString(R.MinQuality);
		Reward.MinQuality = Q == INDEX_NONE ? EDLCardQuality::Magic : EDLCardQuality(Q);
		Out.Add(Reward);
	});
	return Out;
}

// ------------------------------------------------------------------------------------------------ cards

EDLCardQuality UDLSkillDataSubsystem::RollQuality(EDLCardQuality MinQuality, FRandomStream& Rng) const
{
	float Total = 0.f;
	for (int32 i = int32(MinQuality); i < int32(EDLCardQuality::Cursed); ++i) { Total += QualityByEnum[i].Weight; }
	if (Total <= 0.f) { return MinQuality; }
	float Pick = Rng.FRandRange(0.f, Total);
	for (int32 i = int32(MinQuality); i < int32(EDLCardQuality::Cursed); ++i)
	{
		Pick -= QualityByEnum[i].Weight;
		if (Pick <= 0.f) { return EDLCardQuality(i); }
	}
	return EDLCardQuality::Legendary;
}

TArray<FDLCardOffer> UDLSkillDataSubsystem::RollCards(FName Skill, int32 Count, EDLCardQuality MinQuality, FRandomStream& Rng) const
{
	TArray<FDLCardOffer> Out;
	TSet<FName> Used;
	const bool bGeneral = Skill.IsNone();
	const TArray<FName>& Pool = bGeneral ? GeneralCardRows : GetCardsForSkill(Skill);
	if (Pool.Num() == 0) { return Out; }

	for (int32 n = 0; n < Count; ++n)
	{
		const EDLCardQuality Q = RollQuality(MinQuality, Rng);
		// candidates allowed at this quality
		TArray<TPair<FName, float>> Cand;
		for (const FName& Row : Pool)
		{
			if (Used.Contains(Row)) { continue; }
			EDLCardQuality RowMin = EDLCardQuality::Magic;
			float W = 1.f;
			if (bGeneral) { if (const FDLGeneralCardRow* G = GetGeneralCard(Row)) { RowMin = G->MinQuality; } }
			else if (const FDLSkillCardRow* C = GetSkillCard(Row)) { RowMin = C->MinQuality; W = C->Weight; }
			if (int32(RowMin) <= int32(Q) && W > 0.f) { Cand.Emplace(Row, W); }
		}
		if (Cand.Num() == 0) { continue; }
		float Total = 0.f;
		for (const auto& P : Cand) { Total += P.Value; }
		float Pick = Rng.FRandRange(0.f, Total);
		int32 Idx = 0;
		for (; Idx < Cand.Num() - 1; ++Idx) { Pick -= Cand[Idx].Value; if (Pick <= 0.f) { break; } }

		FDLCardOffer Offer;
		Offer.CardRow = Cand[Idx].Key;
		Offer.Quality = Q;
		Offer.Table = bGeneral ? 1 : 0;
		Used.Add(Offer.CardRow);
		Out.Add(Offer);
	}
	return Out;
}

TArray<FDLCardOffer> UDLSkillDataSubsystem::RerollCards(FName Skill, int32 Count, EDLCardQuality MinQuality, FRandomStream& Rng) const
{
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	TArray<FDLCardOffer> Out = RollCards(Skill, Count, MinQuality, Rng);
	if (Out.Num() == 0) { return Out; }
	// One roll per reroll (Whitie 2 Dec: "15% chance at least one card is higher quality, 15% chance of a cursed card").
	if (Rng.FRand() < S->RerollQualityUpChance)
	{
		TArray<int32> Up;
		for (int32 i = 0; i < Out.Num(); ++i) { if (Out[i].Quality < EDLCardQuality::Legendary) { Up.Add(i); } }
		if (Up.Num() > 0)
		{
			FDLCardOffer& O = Out[Up[Rng.RandHelper(Up.Num())]];
			O.Quality = EDLCardQuality(int32(O.Quality) + 1);
		}
	}
	// The cursed card is an optional extra next to the normal cards, never a replacement (owner decision 4 Dec).
	if (Rng.FRand() < S->RerollCursedChance) { AddOptionalCursedOffer(Out, Rng); }
	return Out;
}

bool UDLSkillDataSubsystem::AddOptionalCursedOffer(TArray<FDLCardOffer>& Offers, FRandomStream& Rng) const
{
	if (CursedCardRows.Num() == 0) { return false; }
	TSet<FName> Offered;
	bool bAnyNormal = false;
	for (const FDLCardOffer& O : Offers)
	{
		Offered.Add(O.CardRow);
		bAnyNormal |= !(O.bCursed || O.Table == 2);
	}
	if (!bAnyNormal) { return false; }
	TArray<FName> Pool;
	for (const FName& Row : CursedCardRows) { if (!Offered.Contains(Row)) { Pool.Add(Row); } }
	if (Pool.Num() == 0) { return false; }
	FDLCardOffer& C = Offers.AddDefaulted_GetRef(); // last: auto-pick and the gamepad focus start on a normal card
	C.CardRow = Pool[Rng.RandHelper(Pool.Num())];
	C.Quality = EDLCardQuality::Cursed;
	C.Table = 2;
	C.bCursed = true;
	return true;
}

bool UDLSkillDataSubsystem::IsCountStat(EDLSkillStat Stat)
{
	switch (Stat)
	{
	case EDLSkillStat::ProjectileCount: case EDLSkillStat::Pierce: case EDLSkillStat::Chain: case EDLSkillStat::Split:
	case EDLSkillStat::Charges: case EDLSkillStat::ExtraHits: case EDLSkillStat::SummonCount: case EDLSkillStat::StatusSpread:
		return true;
	default:
		return false;
	}
}

float UDLSkillDataSubsystem::ScaleModValue(EDLSkillStat Stat, float MagicValue, bool bScales, EDLCardQuality Q) const
{
	if (!bScales || Q == EDLCardQuality::Cursed) { return MagicValue; }
	const FDLCardQualityRow* R = GetQuality(Q);
	const float Mult = R ? R->ValueMult : 1.f;
	if (IsCountStat(Stat))
	{
		const float Sign = MagicValue < 0.f ? -1.f : 1.f;
		return Sign * (FMath::Max(1.f, FMath::FloorToFloat(FMath::Abs(MagicValue) * Mult)) + (R ? R->CountBonus : 0));
	}
	return FMath::RoundToFloat(MagicValue * Mult * 10.f) / 10.f;
}

FText UDLSkillDataSubsystem::GetCardName(FName CardRow, uint8 Table) const
{
	switch (Table)
	{
	case 0: if (const FDLSkillCardRow* C = GetSkillCard(CardRow)) { return C->DisplayName; } break;
	case 1: if (const FDLGeneralCardRow* G = GetGeneralCard(CardRow)) { return G->DisplayName; } break;
	case 2: if (const FDLCursedCardRow* X = GetCursedCard(CardRow)) { return X->DisplayName; } break;
	case 3: if (const FDLUltimateUpgradeRow* U = GetUltimateUpgrade(CardRow)) { return U->DisplayName; } break;
	default: break;
	}
	return FText::FromName(CardRow);
}

FText UDLSkillDataSubsystem::FormatCardText(FName CardRow, uint8 Table, EDLCardQuality Q) const
{
	auto Num = [](float V) { return FText::AsNumber(FMath::Abs(V), &FNumberFormattingOptions::DefaultNoGrouping()); };
	if (Table == 0)
	{
		if (const FDLSkillCardRow* C = GetSkillCard(CardRow))
		{
			return FText::Format(C->Description,
				Num(ScaleModValue(C->Mod1Stat, C->Mod1Value, C->Mod1Scales, Q)),
				Num(ScaleModValue(C->Mod2Stat, C->Mod2Value, C->Mod2Scales, Q)),
				Num(ScaleModValue(C->Mod3Stat, C->Mod3Value, C->Mod3Scales, Q)));
		}
	}
	else if (Table == 1)
	{
		if (const FDLGeneralCardRow* G = GetGeneralCard(CardRow))
		{
			return FText::Format(G->Description, Num(ScaleModValue(EDLSkillStat::None, G->Value, true, Q)));
		}
	}
	else if (Table == 2)
	{
		if (const FDLCursedCardRow* X = GetCursedCard(CardRow)) { return X->Description; }
	}
	else if (Table == 3)
	{
		if (const FDLUltimateUpgradeRow* U = GetUltimateUpgrade(CardRow)) { return U->Description; }
	}
	return FText::GetEmpty();
}

// ------------------------------------------------------------------------------------------------ ResolveParams

FDLSkillParams UDLSkillDataSubsystem::ResolveParams(FName Skill, const TArray<FDLCardPick>& AllPicks, const UAbilitySystemComponent* ASC) const
{
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	FDLSkillParams P;
	P.Skill = Skill;
	const FDLSkillTuningRow* T = GetTuning(Skill);
	if (!T) { return P; }

	P.Element = T->Element.IsNone() ? FName(TEXT("phys")) : T->Element;
	P.Kind = T->Kind;
	P.CastType = T->CastType;
	P.WeaponDamagePct = T->WeaponDamagePct;
	P.FlatDamage = T->FlatDamage;
	P.CooldownSec = T->CooldownSec;
	P.ManaCost = T->ManaCost;
	P.CastTimeSec = T->CastTimeSec;
	P.ChannelSec = T->ChannelSec;
	P.RangeCm = T->RangeM * 100.f;
	P.RadiusCm = T->RadiusM * 100.f;
	P.AngleDeg = T->AngleDeg;
	P.DurationSec = T->DurationSec;
	P.Ticks = FMath::Max(1, T->Ticks);
	P.ProjectileCount = T->ProjectileCount;
	P.ProjectileSpeed = T->ProjectileSpeed;
	P.Pierce = T->Pierce;
	P.Chain = T->Chain;
	P.MaxCharges = FMath::Max(1, T->MaxCharges);
	P.bMobileWhileCasting = T->bMobileWhileCasting;
	P.bLocksOtherSkills = T->bLocksOtherSkills;
	if (!T->Status1.IsNone()) { P.Statuses.Add(T->Status1, T->Status1Chance); }
	if (!T->Status2.IsNone()) { P.Statuses.Add(T->Status2, T->Status2Chance); }

	// Sum every mod from every pick on this skill (cards stack).
	float Sum[int32(EDLSkillStat::MAX)] = {};
	float AreaPct = 0.f;
	int32 AreaPicks = 0;

	auto AddMod = [&](EDLSkillStat Stat, float Value)
	{
		if (Stat == EDLSkillStat::None || Stat == EDLSkillStat::MAX) { return; }
		if (Stat == EDLSkillStat::Area && Value > 0.f)
		{
			// Whitie: area growth is uncapped; increments shrink but each pick is at least +10%.
			const float Step = FMath::Max(S->MinAreaStepPct, Value * FMath::Pow(S->AreaFalloff, float(AreaPicks)));
			AreaPct += Step;
			++AreaPicks;
			return;
		}
		Sum[int32(Stat)] += Value;
	};

	for (const FDLCardPick& Pick : AllPicks)
	{
		if (Pick.Skill != Skill) { continue; }
		if (const FDLSkillCardRow* C = GetSkillCard(Pick.CardRow))
		{
			AddMod(C->Mod1Stat, ScaleModValue(C->Mod1Stat, C->Mod1Value, C->Mod1Scales, Pick.Quality));
			AddMod(C->Mod2Stat, ScaleModValue(C->Mod2Stat, C->Mod2Value, C->Mod2Scales, Pick.Quality));
			AddMod(C->Mod3Stat, ScaleModValue(C->Mod3Stat, C->Mod3Value, C->Mod3Scales, Pick.Quality));
			if (!C->ElementOverride.IsNone()) { P.Element = C->ElementOverride; } // latest element card wins
			if (!C->AddStatus.IsNone() && !P.Statuses.Contains(C->AddStatus))
			{
				// Status cards carry their chance in StatusChance mod 1; element cards give a 20% base chance.
				const bool bStatusCard = C->Mod1Stat == EDLSkillStat::StatusChance;
				const float Chance = bStatusCard ? ScaleModValue(C->Mod1Stat, C->Mod1Value, C->Mod1Scales, Pick.Quality) : 20.f;
				P.Statuses.Add(C->AddStatus, Chance);
				if (bStatusCard) { Sum[int32(EDLSkillStat::StatusChance)] -= Chance; } // don't double count
			}
			if (const FGameplayTagContainer* Flags = CardFlagCache.Find(Pick.CardRow)) { P.Flags.AppendTags(*Flags); }
		}
		else if (const FDLUltimateUpgradeRow* U = GetUltimateUpgrade(Pick.CardRow))
		{
			AddMod(U->Mod1Stat, U->Mod1Value);
			AddMod(U->Mod2Stat, U->Mod2Value);
			AddMod(U->Mod3Stat, U->Mod3Value);
			if (!U->AddStatus.IsNone() && !P.Statuses.Contains(U->AddStatus)) { P.Statuses.Add(U->AddStatus, 35.f); }
			if (const FGameplayTagContainer* Flags = CardFlagCache.Find(Pick.CardRow)) { P.Flags.AppendTags(*Flags); }
		}
	}

	// Gear attributes that act on every skill.
	float GearAreaPct = 0.f, GearCdr = 0.f;
	if (ASC)
	{
		if (const UDLAttributeSet* A = ASC->GetSet<UDLAttributeSet>())
		{
			GearAreaPct = A->GetAreaOfEffect();
			GearCdr = A->GetCooldownRecovery();
			if (T->Source == EDLSkillSource::WeaponLegendary || T->Source == EDLSkillSource::Named)
			{
				// +level to granted spells: +5% damage per level.
				Sum[int32(EDLSkillStat::Damage)] += A->GetGrantedSpellLevel() * 5.f;
			}
		}
	}

	// Support gems (crafting pack, UDLSkillSupportComponent on the hero): folded into the same sums so
	// combat, tooltips and the Skills tab all show one number. Keys = DT_SupportGems Mod*Key.
	float GemCooldownPct = 0.f, GemManaMult = 1.f;
#if DL_WITH_SUPPORT_GEMS
	if (const AActor* Hero = ASC ? ASC->GetAvatarActor() : nullptr)
	{
		if (const UDLSkillSupportComponent* Sup = Hero->FindComponentByClass<UDLSkillSupportComponent>())
		{
			auto G = [&](const TCHAR* Key) { return Sup->GetModValue(Skill, FName(Key)); };
			const bool bArea = T->RadiusM > 0.f;
			const bool bPhys = (P.Element == TEXT("phys") || P.Element == TEXT("guard") || P.Element == TEXT("blood"));
			GearAreaPct += G(TEXT("AreaPct"));
			Sum[int32(EDLSkillStat::Damage)] += G(TEXT("DamageMorePct")) + (bArea ? G(TEXT("AreaDamagePct")) : 0.f)
				+ (T->Kind == EDLSkillKind::Projectile ? G(TEXT("ProjectileDamagePct")) : 0.f)
				+ (bPhys ? G(TEXT("PhysicalDamageMorePct")) : G(TEXT("ElementalDamageMorePct")))
				+ G(TEXT("AddedFirePct")) + G(TEXT("AddedColdPct")) + G(TEXT("AddedLightningPct"))
				+ G(TEXT("AddedPoisonPct")) + G(TEXT("AddedShadowPct"));
			if (G(TEXT("NoElementalDamage")) > 0.f) // R5: Brutality deals no elemental damage: no Added* share, element -> physical
			{
				Sum[int32(EDLSkillStat::Damage)] -= G(TEXT("AddedFirePct")) + G(TEXT("AddedColdPct")) + G(TEXT("AddedLightningPct")) + G(TEXT("AddedPoisonPct")) + G(TEXT("AddedShadowPct"));
				if (!bPhys) { Sum[int32(EDLSkillStat::Damage)] += G(TEXT("PhysicalDamageMorePct")) - G(TEXT("ElementalDamageMorePct")); P.Element = TEXT("phys"); }
			}
			Sum[int32(EDLSkillStat::CastSpeed)] += G(TEXT("CastSpeedPct")) + G(TEXT("AttackSpeedPct"));
			Sum[int32(EDLSkillStat::Chain)] += G(TEXT("ChainCount"));
			Sum[int32(EDLSkillStat::Split)] += G(TEXT("ForkCount"));
			Sum[int32(EDLSkillStat::Pierce)] += G(TEXT("PierceCount"));
			Sum[int32(EDLSkillStat::ProjectileCount)] += G(TEXT("ExtraProjectiles"));
			Sum[int32(EDLSkillStat::ExtraHits)] += G(TEXT("RepeatCount"));
			Sum[int32(EDLSkillStat::EchoChance)] += G(TEXT("EchoCount")) * 100.f;
			Sum[int32(EDLSkillStat::Lifesteal)] += G(TEXT("LeechPct"));
			Sum[int32(EDLSkillStat::CritChance)] += G(TEXT("CritChanceAdd"));
			Sum[int32(EDLSkillStat::CritDamage)] += G(TEXT("CritMultiplierAdd"));
			Sum[int32(EDLSkillStat::Duration)] += G(TEXT("DurationPct"));
			Sum[int32(EDLSkillStat::UltimateCharge)] += G(TEXT("UltimateChargePct"));
			Sum[int32(EDLSkillStat::MoveSpeedAfterCast)] += G(TEXT("MoveSpeedAfterUsePct"));
			if (const float Cull = G(TEXT("CullThresholdPct")); Cull > 0.f)
			{
				Sum[int32(EDLSkillStat::ExecuteThreshold)] = FMath::Max(Sum[int32(EDLSkillStat::ExecuteThreshold)], Cull);
				Sum[int32(EDLSkillStat::ExecuteDamage)] += 10000.f; // cull = kill outright below the threshold
			}
			if (const float Kb = G(TEXT("KnockbackM")); Kb > 0.f) { P.Statuses.FindOrAdd(TEXT("Knockback")) = 100.f; Sum[int32(EDLSkillStat::Knockback)] += Kb * 100.f / 6.f; }
			auto GemStatus = [&](const TCHAR* Key, const TCHAR* Status)
			{
				if (const float C = G(Key); C > 0.f) { float& Ch = P.Statuses.FindOrAdd(FName(Status)); Ch = FMath::Max(Ch, C); }
			};
			GemStatus(TEXT("BleedChancePct"), TEXT("Bleed"));
			GemStatus(TEXT("ChillChancePct"), TEXT("Chill"));
			GemStatus(TEXT("PoisonChancePct"), TEXT("Poison"));
			GemStatus(TEXT("ShockChancePct"), TEXT("Shock"));
			GemStatus(TEXT("StunChancePct"), TEXT("Stun"));
			if (G(TEXT("NoAilments")) > 0.f) { P.Statuses.Empty(); }
			// RandomElementEachCast is rolled per cast by UDLGameplayAbility_Skill::ActivateAbility (these params are cached).
			GemCooldownPct = G(TEXT("CooldownPct"));
			GemManaMult = Sup->GetManaMultiplier(Skill);
			// Trigger/TwinSoul/Mirror/StormStrike/NearAlly/CostsLife... keys are read by the ability via
			// UDLGameplayAbility_Skill::GetSupportValue (see README "Support gems").
		}
	}
#endif

	auto V = [&](EDLSkillStat Stat) { return Sum[int32(Stat)]; };

	P.WeaponDamagePct *= FMath::Max(0.1f, 1.f + V(EDLSkillStat::Damage) / 100.f);
	P.FlatDamage *= FMath::Max(0.1f, 1.f + V(EDLSkillStat::Damage) / 100.f);

	const float Cdr = V(EDLSkillStat::CooldownRecovery) + GearCdr;
	P.CooldownSec = Cdr >= 0.f ? P.CooldownSec / (1.f + Cdr / 100.f) : P.CooldownSec * (1.f - Cdr / 100.f);
	P.CooldownSec = FMath::Max(T->CooldownSec > 0.f ? S->MinCooldownSec : 0.f, P.CooldownSec);
	if (GemCooldownPct != 0.f) { P.CooldownSec = FMath::Max(0.05f, P.CooldownSec * FMath::Max(0.f, 1.f + GemCooldownPct / 100.f)); }

	const float CostPct = V(EDLSkillStat::ManaCost);
	P.ManaCost = CostPct <= -100.f ? 0.f : P.ManaCost * FMath::Max(1.f - S->MaxManaCostReductionPct / 100.f, 1.f + CostPct / 100.f);
	P.ManaCost *= GemManaMult;

	const float CastSpd = V(EDLSkillStat::CastSpeed);
	P.CastTimeSec = CastSpd >= 0.f ? P.CastTimeSec / (1.f + CastSpd / 100.f) : P.CastTimeSec * (1.f - CastSpd / 100.f);

	P.RangeCm *= FMath::Max(0.25f, 1.f + V(EDLSkillStat::Range) / 100.f);
	if (P.Kind == EDLSkillKind::Dash || P.Kind == EDLSkillKind::Leap || P.Kind == EDLSkillKind::Blink)
	{
		P.RangeCm *= FMath::Max(0.25f, 1.f + V(EDLSkillStat::DashDistance) / 100.f);
	}
	const float TotalArea = AreaPct + GearAreaPct;
	P.RadiusCm *= FMath::Max(0.25f, 1.f + TotalArea / 100.f);
	if (P.Kind == EDLSkillKind::MeleeArc) { P.RangeCm *= FMath::Max(0.25f, 1.f + TotalArea / 100.f); }
	P.VisualScale = FMath::Pow(FMath::Max(0.25f, 1.f + TotalArea / 100.f), S->VisualAreaExponent);

	const float DurMult = FMath::Max(0.1f, 1.f + V(EDLSkillStat::Duration) / 100.f);
	P.DurationSec *= DurMult;
	P.ChannelSec *= DurMult;
	P.Ticks = FMath::Max(1, FMath::RoundToInt(P.Ticks * DurMult * (1.f + V(EDLSkillStat::Ticks) / 100.f)));

	P.ProjectileCount += FMath::RoundToInt(V(EDLSkillStat::ProjectileCount));
	P.ProjectileSpeed *= FMath::Max(0.25f, 1.f + V(EDLSkillStat::ProjectileSpeed) / 100.f);
	P.Pierce += FMath::RoundToInt(V(EDLSkillStat::Pierce));
	P.Chain += FMath::RoundToInt(V(EDLSkillStat::Chain));
	P.Split += FMath::RoundToInt(V(EDLSkillStat::Split));
	P.MaxCharges += FMath::RoundToInt(V(EDLSkillStat::Charges));

	const float StChance = V(EDLSkillStat::StatusChance);
	for (TPair<FName, float>& St : P.Statuses) { St.Value = FMath::Clamp(St.Value + StChance, 0.f, 100.f); }

	if (P.Flags.HasTag(DLAbilityTags::Card_Flag_Mobile)) { P.bMobileWhileCasting = true; }

	// Everything else is read by the ability as a flat sum.
	static const EDLSkillStat Passthrough[] = {
		EDLSkillStat::RampDamage, EDLSkillStat::GroundDamage, EDLSkillStat::StatusPotency, EDLSkillStat::StatusDuration,
		EDLSkillStat::StatusSpread, EDLSkillStat::CritChance, EDLSkillStat::CritDamage, EDLSkillStat::Lifesteal,
		EDLSkillStat::Knockback, EDLSkillStat::EchoChance, EDLSkillStat::ExtraHits, EDLSkillStat::ResetOnKill,
		EDLSkillStat::ExecuteThreshold, EDLSkillStat::ExecuteDamage, EDLSkillStat::BonusVsElite, EDLSkillStat::BonusVsControlled,
		EDLSkillStat::BonusFromBehind, EDLSkillStat::HealOnHit, EDLSkillStat::HealOnCast, EDLSkillStat::ManaOnHit,
		EDLSkillStat::ManaOnCast, EDLSkillStat::ShieldOnCast, EDLSkillStat::SummonCount, EDLSkillStat::SummonDuration,
		EDLSkillStat::SummonPower, EDLSkillStat::BuffPotency, EDLSkillStat::HealPower, EDLSkillStat::ShieldPower,
		EDLSkillStat::Reflect, EDLSkillStat::AttackSpeedAfterCast, EDLSkillStat::MoveSpeedAfterCast,
		EDLSkillStat::CritAfterCast, EDLSkillStat::TenacityAfterCast, EDLSkillStat::DamageReduction,
		EDLSkillStat::UltimateCharge, EDLSkillStat::DamageTakenWhileCasting };
	for (EDLSkillStat Stat : Passthrough)
	{
		if (V(Stat) != 0.f) { P.Extra.Add(Stat, V(Stat)); }
	}
	P.Extra.Add(EDLSkillStat::Area, TotalArea);
	FDLRedUltRuntime::AdjustParams(Skill, AllPicks, ASC, P); // boss_ultimates: red ultimate Param_* rows (no-op for other skills)
	return P;
}
