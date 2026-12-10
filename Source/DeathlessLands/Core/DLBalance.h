// Balance formulas decided by Whitie on 4 Dec 2026 (balance/CODE_CHANGES.md, constants from balance/datatables/DT_BalanceGlobals.csv).
// One place for the XP curve and XP rewards, so the hero, the quest database, discovery, kills and Breach rewards all agree.
#pragma once

#include "CoreMinimal.h"

class APawn;
class AActor;
class ADLHeroCharacter;

namespace DLBalance
{
	// DT_BalanceGlobals
	constexpr double XPToNextBase = 1000.0;        // curve A, kept
	constexpr double XPToNextPerLevel = 470.0;
	constexpr double XPUnit = 1000.0;              // flat XP unit: kills (XPFracAtLevel), discovery (DiscoverXPFrac), Breach clears (ClearXPLevelFrac)
	constexpr double PartyXPBonusPerExtra = 0.25;  // KillXP / N x (1 + 0.25 x (N - 1))
	constexpr double QuestXPCapOfLevel = 0.75;     // a quest never pays a full level
	constexpr double WeatherProtectedXPMult = 1.2; // DT_ExtremeEvents reward: +20% kill XP while State.Weather.Protected (outdoors, protected)
	constexpr float PartyCreditRange_m = 120.f;
	constexpr int32 MaxPartySize = 4;

	/** XP needed from Level to Level + 1: 1000 + 470 x (L - 1). */
	inline int64 XPToNext(int32 Level)
	{
		return (int64)FMath::RoundToDouble(XPToNextBase + XPToNextPerLevel * FMath::Max(0, Level - 1));
	}

	/** DT_XPLevelDiff: Diff = content level - hero level. */
	inline double LevelDiffMult(int32 Diff)
	{
		if (Diff <= -10) return 0.25;
		if (Diff <= -5) return 0.6;
		if (Diff <= -1) return 0.9;
		if (Diff == 0) return 1.0;
		if (Diff >= 5) return 1.25;
		return 1.0 + 0.05 * Diff;   // +1 1.05, +2 1.1, +3 1.15, +4 1.2
	}

	/** Flat XP for Units (XPFracAtLevel, DiscoverXPFrac, ClearXPLevelFrac) at a content level, for one hero. ContentLevel <= 0 = no level difference. */
	inline int64 FlatXP(double Units, int32 ContentLevel, int32 HeroLevel)
	{
		const double Mult = ContentLevel > 0 ? LevelDiffMult(ContentLevel - HeroLevel) : 1.0;
		return (int64)FMath::RoundToDouble(FMath::Max(0.0, Units) * XPUnit * Mult);
	}

	/** Share of one kill's XP for each of N party members in range: KillXP / N x (1 + 0.25 x (N - 1)). */
	inline double PartyShare(int32 N)
	{
		N = FMath::Clamp(N, 1, MaxPartySize);
		return (1.0 + PartyXPBonusPerExtra * (N - 1)) / N;
	}

	/** Server: kill XP for every hero who earns it (the killer, plus the killer's party members within PartyCreditRange_m of the enemy).
	 *  Each hero uses their own level for the level-difference multiplier. No killer hero: every living hero within 40 m, solo share. */
	DEATHLESSLANDS_API void GrantKillXP(const AActor* Enemy, ADLHeroCharacter* KillerHero, float XPFracAtLevel, int32 EnemyLevel);

	/** Server: Breach clear / town-raid victory XP (the FDLXPRewardEvent payload). Units x XPUnit x LevelDiffMult(Level - hero level). */
	DEATHLESSLANDS_API void GrantFlatXPToPawns(const TArray<APawn*>& Players, int32 Level, float Units);
}
