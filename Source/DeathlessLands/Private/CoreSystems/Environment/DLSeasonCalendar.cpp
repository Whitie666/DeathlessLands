#include "CoreSystems/Environment/DLSeasonCalendar.h"
#include "World/WorldTypes.h" // world/cpp/WorldTypes.h (FExtremeEventsRow)
#include "Math/RandomStream.h"

bool FDLSeasonCalendar::ParseEpoch(const FString& Iso, int64& OutUnix)
{
	FDateTime Parsed;
	if (FDateTime::ParseIso8601(*Iso, Parsed))
	{
		OutUnix = Parsed.ToUnixTimestamp();
		return true;
	}
	return false;
}

static int64 FloorDiv(int64 A, int64 B)
{
	int64 Q = A / B;
	if ((A % B != 0) && ((A < 0) != (B < 0))) --Q;
	return Q;
}

FDLSeasonInfo FDLSeasonCalendar::Compute(int64 NowUnix, int64 EpochUnix, int32 DaysPerSeason)
{
	const int64 Len = int64(FMath::Max(1, DaysPerSeason)) * 86400;
	FDLSeasonInfo Info;
	Info.SeasonIndex = FloorDiv(NowUnix - EpochUnix, Len);
	const int64 Mod = ((Info.SeasonIndex % 4) + 4) % 4;
	Info.Season = static_cast<EDLSeason>(Mod);
	Info.SeasonStartUnix = EpochUnix + Info.SeasonIndex * Len;
	Info.SeasonEndUnix = Info.SeasonStartUnix + Len;
	return Info;
}

void FDLSeasonCalendar::BuildSchedule(FName EventName, const FExtremeEventsRow& Row, const FDLSeasonInfo& Season, TArray<FDLScheduledExtremeEvent>& Out)
{
	EDLSeason EventSeason;
	if (!NameToSeason(Row.Season, EventSeason) || EventSeason != Season.Season) return;

	// Seed: event name + which season instance. Changing the epoch or the table reshuffles; restarts do not.
	const uint32 Seed = HashCombine(StableHash(EventName), GetTypeHash(Season.SeasonIndex));
	FRandomStream Rng(static_cast<int32>(Seed));

	const int32 Count = Rng.RandRange(FMath::Max(0, Row.PerSeasonMin), FMath::Max(Row.PerSeasonMin, Row.PerSeasonMax));
	if (Count <= 0) return;

	const int64 SeasonLen = Season.SeasonEndUnix - Season.SeasonStartUnix;
	const int64 Slice = SeasonLen / Count;
	for (int32 i = 0; i < Count; ++i)
	{
		const int64 MinDur = int64(FMath::Max(1, Row.DurationMin_h)) * 3600;
		const int64 MaxDur = int64(FMath::Max(Row.DurationMin_h, Row.DurationMax_h)) * 3600;
		const int64 Dur = MinDur + int64(Rng.FRand() * double(MaxDur - MinDur));
		const int64 SliceStart = Season.SeasonStartUnix + i * Slice;
		const int64 Room = FMath::Max<int64>(0, Slice - Dur);

		FDLScheduledExtremeEvent E;
		E.Event = EventName;
		E.StartUnix = SliceStart + int64(Rng.FRand() * double(Room));
		E.EndUnix = E.StartUnix + Dur;
		E.WarningMinutes = Row.WarningMinutes;
		Out.Add(E);
	}
}

FName FDLSeasonCalendar::SeasonToName(EDLSeason S)
{
	switch (S)
	{
	case EDLSeason::Spring: return TEXT("Spring");
	case EDLSeason::Summer: return TEXT("Summer");
	case EDLSeason::Fall:   return TEXT("Fall");
	default:                return TEXT("Winter");
	}
}

bool FDLSeasonCalendar::NameToSeason(FName Name, EDLSeason& Out)
{
	if (Name == TEXT("Spring")) { Out = EDLSeason::Spring; return true; }
	if (Name == TEXT("Summer")) { Out = EDLSeason::Summer; return true; }
	if (Name == TEXT("Fall") || Name == TEXT("Autumn")) { Out = EDLSeason::Fall; return true; }
	if (Name == TEXT("Winter")) { Out = EDLSeason::Winter; return true; }
	return false;
}
