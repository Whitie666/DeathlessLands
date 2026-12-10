// Pure calendar math: real-UTC seasons and the seeded extreme-event schedule.
// No state, no UObjects: identical results on server, client and in tests.
#pragma once

#include "CoreMinimal.h"
#include "CoreSystems/DLCoreTypes.h"

struct FExtremeEventsRow;

struct FDLSeasonInfo
{
	EDLSeason Season = EDLSeason::Spring;
	/** Whole season-weeks since the epoch (can be negative before the epoch). Changes once per season. */
	int64 SeasonIndex = 0;
	int64 SeasonStartUnix = 0;
	int64 SeasonEndUnix = 0;

	double SecondsIntoSeason(int64 NowUnix) const { return double(NowUnix - SeasonStartUnix); }
	double DaysIntoSeason(int64 NowUnix) const { return SecondsIntoSeason(NowUnix) / 86400.0; }
	double Progress01(int64 NowUnix) const
	{
		const double Len = double(SeasonEndUnix - SeasonStartUnix);
		return Len > 0.0 ? FMath::Clamp(SecondsIntoSeason(NowUnix) / Len, 0.0, 1.0) : 0.0;
	}
};

struct FDLScheduledExtremeEvent
{
	FName Event;
	int64 StartUnix = 0;
	int64 EndUnix = 0;
	int32 WarningMinutes = 15;
};

struct DEATHLESSLANDS_API FDLSeasonCalendar
{
	/** Parses "2026-11-30T00:00:00Z". Returns false on bad input. */
	static bool ParseEpoch(const FString& Iso, int64& OutUnix);

	static int64 NowUnix() { return FDateTime::UtcNow().ToUnixTimestamp(); }

	/** Season = floor((now - epoch) / (days*86400)) mod 4. Spring at the epoch. */
	static FDLSeasonInfo Compute(int64 NowUnix, int64 EpochUnix, int32 DaysPerSeason);

	/**
	 * Deterministic schedule for one event type inside one season instance.
	 * Same inputs -> same times on every restart, so an event that fell while the server was off is simply missed.
	 * Count in [PerSeasonMin, PerSeasonMax], each in its own equal slice of the season, never overlapping.
	 */
	static void BuildSchedule(FName EventName, const FExtremeEventsRow& Row, const FDLSeasonInfo& Season, TArray<FDLScheduledExtremeEvent>& Out);

	/** Stable across runs (FName hashes are not). */
	static uint32 StableHash(FName Name) { return FCrc::StrCrc32(*Name.ToString().ToLower()); }

	static FName SeasonToName(EDLSeason S);
	static bool NameToSeason(FName Name, EDLSeason& Out);
};
