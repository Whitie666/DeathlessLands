#include "WorldSpawn/DLWorldSpawnTypes.h"

DEFINE_LOG_CATEGORY(LogDLWorldSpawn);

namespace DLWorldSpawnParsePrivate
{
	/** Every unsigned integer in Text, in order ("20-45 min" -> 20, 45). Stops after MaxCount numbers. */
	static void WorldSpawnScanInts(const FString& Text, TArray<int32>& Out, int32 MaxCount)
	{
		int32 Value = 0;
		bool bInNumber = false;
		for (const TCHAR C : Text)
		{
			if (FChar::IsDigit(C))
			{
				Value = Value * 10 + (C - TEXT('0'));
				bInNumber = true;
				continue;
			}
			if (bInNumber)
			{
				Out.Add(Value);
				if (Out.Num() >= MaxCount) { return; }
				Value = 0;
				bInNumber = false;
			}
		}
		if (bInNumber && Out.Num() < MaxCount)
		{
			Out.Add(Value);
		}
	}

	/** Bit for a season word, 0 when unknown. */
	static uint8 WorldSpawnSeasonBit(const FString& Word)
	{
		if (Word.Contains(TEXT("spring"))) { return 1 << 0; }
		if (Word.Contains(TEXT("summer"))) { return 1 << 1; }
		if (Word.Contains(TEXT("autumn")) || Word.Contains(TEXT("fall"))) { return 1 << 2; }
		if (Word.Contains(TEXT("winter"))) { return 1 << 3; }
		return 0;
	}
}

// ---------------------------------------------------------------------------------------------
// FDLWorldSpawnSchedule
// ---------------------------------------------------------------------------------------------

bool FDLWorldSpawnSchedule::IsActive(float Hour, bool bNight, bool bWeatherActive, int32 SeasonIndex, const FDLWorldSpawnDayParts& Parts) const
{
	if (SeasonIndex >= 0 && SeasonIndex < 8 && (SeasonMask & (1 << SeasonIndex)) == 0)
	{
		return false;
	}
	switch (Type)
	{
	case EDLWorldSpawnScheduleType::Always:    return true;
	case EDLWorldSpawnScheduleType::Day:       return !bNight;
	case EDLWorldSpawnScheduleType::Night:     return bNight;
	case EDLWorldSpawnScheduleType::Dawn:      return FDLWorldSpawnParse::IsHourInSpan(Hour, Parts.DawnStart, Parts.DawnEnd);
	case EDLWorldSpawnScheduleType::Dusk:      return FDLWorldSpawnParse::IsHourInSpan(Hour, Parts.DuskStart, Parts.DuskEnd);
	case EDLWorldSpawnScheduleType::DawnDusk:
		return FDLWorldSpawnParse::IsHourInSpan(Hour, Parts.DawnStart, Parts.DawnEnd) || FDLWorldSpawnParse::IsHourInSpan(Hour, Parts.DuskStart, Parts.DuskEnd);
	case EDLWorldSpawnScheduleType::DuskNight:
		return bNight || FDLWorldSpawnParse::IsHourInSpan(Hour, Parts.DuskStart, Parts.DuskEnd);
	case EDLWorldSpawnScheduleType::Hours:     return FDLWorldSpawnParse::IsHourInSpan(Hour, float(StartHour), float(EndHour));
	case EDLWorldSpawnScheduleType::Event:     return false;
	case EDLWorldSpawnScheduleType::Weather:   return bWeatherActive;
	default:                                   return true;
	}
}

// ---------------------------------------------------------------------------------------------
// FDLWorldSpawnParse
// ---------------------------------------------------------------------------------------------

bool FDLWorldSpawnParse::ParseRange(const FString& Text, int32& OutMin, int32& OutMax)
{
	const FString T = Text.TrimStartAndEnd();
	if (T.IsEmpty() || T.Contains(TEXT("/")))
	{
		return false;
	}
	TArray<int32> Nums;
	DLWorldSpawnParsePrivate::WorldSpawnScanInts(T, Nums, 2);
	if (Nums.Num() == 0)
	{
		return false;
	}
	OutMin = Nums[0];
	OutMax = Nums.Num() > 1 ? Nums[1] : Nums[0];
	if (OutMax < OutMin)
	{
		Swap(OutMin, OutMax);
	}
	return true;
}

bool FDLWorldSpawnParse::ParseDurationRange(const FString& Text, float& OutMinSeconds, float& OutMaxSeconds)
{
	int32 Min = 0, Max = 0;
	if (!ParseRange(Text, Min, Max))
	{
		return false;
	}
	const FString Lower = Text.ToLower();
	float Unit = 1.f;
	if (Lower.Contains(TEXT("min")))
	{
		Unit = 60.f;
	}
	else if (Lower.Contains(TEXT("h")))   // "2 h", "6 hours" (no other unit word contains an h)
	{
		Unit = 3600.f;
	}
	OutMinSeconds = float(Min) * Unit;
	OutMaxSeconds = float(Max) * Unit;
	return true;
}

bool FDLWorldSpawnParse::ParseDayNightCount(const FString& Text, int32& OutDay, int32& OutNight)
{
	FString Left, Right;
	const FString T = Text.TrimStartAndEnd();
	if (T.Split(TEXT("/"), &Left, &Right))
	{
		Left.TrimStartAndEndInline();
		Right.TrimStartAndEndInline();
		if (!Left.IsNumeric() || !Right.IsNumeric())
		{
			return false;
		}
		OutDay = FMath::Max(0, FCString::Atoi(*Left));
		OutNight = FMath::Max(0, FCString::Atoi(*Right));
		return true;
	}
	int32 Min = 0, Max = 0;
	if (!ParseRange(T, Min, Max))
	{
		return false;
	}
	OutDay = OutNight = Max;
	return true;
}

bool FDLWorldSpawnParse::IsHourInSpan(float Hour, float Start, float End)
{
	const float H = FMath::Fmod(FMath::Fmod(Hour, 24.f) + 24.f, 24.f);
	const float S = FMath::Fmod(FMath::Fmod(Start, 24.f) + 24.f, 24.f);
	const float E = FMath::Fmod(FMath::Fmod(End, 24.f) + 24.f, 24.f);
	if (FMath::IsNearlyEqual(S, E))
	{
		return true;   // "00-24", "06-06": all day
	}
	return S < E ? (H >= S && H < E) : (H >= S || H < E);
}

FDLWorldSpawnSchedule FDLWorldSpawnParse::ParseSchedule(const FString& Text)
{
	FDLWorldSpawnSchedule Out;
	FString Base = Text.TrimStartAndEnd().ToLower();
	if (Base.IsEmpty())
	{
		return Out;
	}

	// "(summer)", "(not winter)": season notes.
	int32 Open = INDEX_NONE;
	if (Base.FindChar(TEXT('('), Open))
	{
		int32 Close = INDEX_NONE;
		const FString Note = Base.FindChar(TEXT(')'), Close) && Close > Open ? Base.Mid(Open + 1, Close - Open - 1) : Base.Mid(Open + 1);
		Base = Base.Left(Open).TrimStartAndEnd();
		const uint8 Bit = DLWorldSpawnParsePrivate::WorldSpawnSeasonBit(Note);
		if (Bit != 0)
		{
			Out.SeasonMask = Note.Contains(TEXT("not")) ? uint8(0x0F & ~Bit) : Bit;
		}
	}
	// "Snow weather" -> "snow".
	if (Base.EndsWith(TEXT(" weather")))
	{
		Base.LeftChopInline(8);
		Base.TrimStartAndEndInline();
		Out.Type = EDLWorldSpawnScheduleType::Weather;
	}
	Base.ReplaceInline(TEXT(" "), TEXT(""));

	static const TCHAR* const WeatherWords[] = { TEXT("storm"), TEXT("sandstorm"), TEXT("snow"), TEXT("rain"), TEXT("fog"), TEXT("blizzard"), TEXT("thunderstorm") };
	bool bWeatherWord = false;
	for (const TCHAR* W : WeatherWords) { bWeatherWord |= (Base == W); }

	if (Out.Type == EDLWorldSpawnScheduleType::Weather || bWeatherWord)
	{
		Out.Type = EDLWorldSpawnScheduleType::Weather;
		FString Key = Base;
		if (Key.Len() > 0) { Key[0] = FChar::ToUpper(Key[0]); }
		Out.WeatherKeyword = Key.IsEmpty() ? FName(TEXT("Storm")) : FName(*Key);
		return Out;
	}

	if (Base == TEXT("always"))                                      { Out.Type = EDLWorldSpawnScheduleType::Always; }
	else if (Base == TEXT("day"))                                    { Out.Type = EDLWorldSpawnScheduleType::Day; }
	else if (Base == TEXT("night"))                                  { Out.Type = EDLWorldSpawnScheduleType::Night; }
	else if (Base == TEXT("dawn"))                                   { Out.Type = EDLWorldSpawnScheduleType::Dawn; }
	else if (Base == TEXT("dusk"))                                   { Out.Type = EDLWorldSpawnScheduleType::Dusk; }
	else if (Base == TEXT("dawn+dusk") || Base == TEXT("dusk+dawn") || Base == TEXT("dawn/dusk")) { Out.Type = EDLWorldSpawnScheduleType::DawnDusk; }
	else if (Base == TEXT("dusk+night") || Base == TEXT("dusk-night")) { Out.Type = EDLWorldSpawnScheduleType::DuskNight; }
	else if (Base == TEXT("event"))                                  { Out.Type = EDLWorldSpawnScheduleType::Event; }
	else if (const uint8 SeasonBit = DLWorldSpawnParsePrivate::WorldSpawnSeasonBit(Base); SeasonBit != 0 && Base.Len() <= 6)
	{
		// A season alone ("Spring", "Winter"): always, but only in that season.
		Out.Type = EDLWorldSpawnScheduleType::Always;
		Out.SeasonMask &= SeasonBit;
	}
	else
	{
		// Hour span "06-19" / "20-06".
		FString L, R;
		if (Base.Split(TEXT("-"), &L, &R) && L.IsNumeric() && R.IsNumeric())
		{
			Out.Type = EDLWorldSpawnScheduleType::Hours;
			Out.StartHour = FMath::Clamp(FCString::Atoi(*L), 0, 24);
			Out.EndHour = FMath::Clamp(FCString::Atoi(*R), 0, 24);
		}
		else
		{
			Out.Type = EDLWorldSpawnScheduleType::Always;
			Out.bRecognised = false;
		}
	}
	return Out;
}

void FDLWorldSpawnParse::ParseComposition(const FString& Label, int32 GroupMin, int32 GroupMax,
	TArray<FDLWorldSpawnCompositionEntry>& Out, TArray<FString>* OutSkipped)
{
	// Drop bracketed notes: "(3 waves of 4/6/8)", "(sequence)".
	FString Clean;
	Clean.Reserve(Label.Len());
	int32 Depth = 0;
	for (const TCHAR C : Label)
	{
		if (C == TEXT('(')) { ++Depth; continue; }
		if (C == TEXT(')')) { Depth = FMath::Max(0, Depth - 1); continue; }
		if (Depth == 0) { Clean.AppendChar(C == TEXT('+') ? TEXT(',') : C); }
	}

	TArray<FString> Parts;
	Clean.ParseIntoArray(Parts, TEXT(","), true);
	TArray<FString> Tokens;
	for (FString& P : Parts)
	{
		P.TrimStartAndEndInline();
		if (!P.IsEmpty()) { Tokens.Add(P); }
	}

	const int32 GMin = FMath::Max(1, GroupMin);
	const int32 GMax = FMath::Max(GMin, GroupMax);
	for (const FString& Tok : Tokens)
	{
		int32 i = 0;
		FString Id;
		while (i < Tok.Len() && (FChar::IsAlnum(Tok[i]) || Tok[i] == TEXT('_')))
		{
			Id.AppendChar(Tok[i]);
			++i;
		}
		if (Id.IsEmpty())
		{
			if (OutSkipped) { OutSkipped->Add(Tok); }
			continue;
		}
		if (Id.Equals(TEXT("elite"), ESearchCase::IgnoreCase))
		{
			if (OutSkipped) { OutSkipped->Add(Tok); }
			continue;
		}
		while (i < Tok.Len() && FChar::IsWhitespace(Tok[i])) { ++i; }
		int32 N = 0;
		bool bHasCount = false;
		if (i < Tok.Len() && (Tok[i] == TEXT('x') || Tok[i] == TEXT('X')))
		{
			++i;
			while (i < Tok.Len() && FChar::IsWhitespace(Tok[i])) { ++i; }
			while (i < Tok.Len() && FChar::IsDigit(Tok[i]))
			{
				N = N * 10 + (Tok[i] - TEXT('0'));
				bHasCount = true;
				++i;
			}
		}

		FDLWorldSpawnCompositionEntry& E = Out.AddDefaulted_GetRef();
		E.EnemyId = FName(*Id);
		E.bNamed = Id.StartsWith(TEXT("NM_"), ESearchCase::CaseSensitive);
		if (bHasCount && N > 0)
		{
			E.CountMin = E.CountMax = N;
		}
		else if (Tokens.Num() == 1)
		{
			E.CountMin = GMin;
			E.CountMax = GMax;
		}
		else
		{
			E.CountMin = E.CountMax = 1;
		}
	}
}

EDLIdleMode FDLWorldSpawnParse::RoleToIdleMode(const FString& Role)
{
	const FString R = Role.TrimStartAndEnd();
	if (R == TEXT("Roam") || R == TEXT("Scatter") || R == TEXT("Herd") || R == TEXT("Ambient") || R == TEXT("Patrol") || R == TEXT("Circuit"))
	{
		return EDLIdleMode::Wander;   // Patrol/Circuit rows carry no route points here: wander inside the radius
	}
	if (R == TEXT("Pack") || R == TEXT("Triad") || R == TEXT("Swarm"))
	{
		return EDLIdleMode::Pack;
	}
	if (R == TEXT("Ambush"))
	{
		return EDLIdleMode::Ambush;
	}
	return EDLIdleMode::Guard;        // Solo, Camp, Nest, Den, WorldBoss, Duel, Formation, Water, Wave, unknown
}

EDLWorldSpawnKind FDLWorldSpawnParse::ParseKind(const FString& Text)
{
	const FString T = Text.TrimStartAndEnd();
	if (T.Equals(TEXT("NPC"), ESearchCase::IgnoreCase))        { return EDLWorldSpawnKind::NPC; }
	if (T.Equals(TEXT("Crowd"), ESearchCase::IgnoreCase))      { return EDLWorldSpawnKind::Crowd; }
	if (T.Equals(TEXT("Group"), ESearchCase::IgnoreCase))      { return EDLWorldSpawnKind::Group; }
	if (T.Equals(TEXT("Named"), ESearchCase::IgnoreCase))      { return EDLWorldSpawnKind::Named; }
	if (T.Equals(TEXT("Settlement"), ESearchCase::IgnoreCase)) { return EDLWorldSpawnKind::Settlement; }
	if (T.Equals(TEXT("Wildlife"), ESearchCase::IgnoreCase))   { return EDLWorldSpawnKind::Wildlife; }
	if (T.Equals(TEXT("Objective"), ESearchCase::IgnoreCase))  { return EDLWorldSpawnKind::Objective; }
	return EDLWorldSpawnKind::Unknown;
}

bool FDLWorldSpawnParse::ParsePointTags(const TArray<FName>& Tags, FName SpawnTag, EDLWorldSpawnKind& OutKind, FName& OutId, FName& OutRegion)
{
	bool bHasSpawnTag = false;
	OutKind = EDLWorldSpawnKind::Unknown;
	OutId = NAME_None;
	OutRegion = NAME_None;
	for (const FName& Tag : Tags)
	{
		if (Tag == SpawnTag)
		{
			bHasSpawnTag = true;
			continue;
		}
		const FString S = Tag.ToString();
		if (S.StartsWith(TEXT("Kind:")))
		{
			OutKind = ParseKind(S.Mid(5));
		}
		else if (S.StartsWith(TEXT("Id:")))
		{
			const FString Id = S.Mid(3).TrimStartAndEnd();
			OutId = Id.IsEmpty() ? NAME_None : FName(*Id);
		}
		else if (S.StartsWith(TEXT("Region:")))
		{
			const FString Region = S.Mid(7).TrimStartAndEnd();
			OutRegion = Region.IsEmpty() ? NAME_None : FName(*Region);
		}
	}
	return bHasSpawnTag && !OutId.IsNone();
}

FString FDLWorldSpawnParse::SanitizeRowKey(const FString& Name)
{
	FString Out;
	Out.Reserve(Name.Len());
	for (const TCHAR C : Name)
	{
		// INVALID_NAME_CHARACTERS: the same set DataTableUtils::MakeValidName strips on CSV import.
		if (C == TEXT('"') || C == TEXT('\'') || C == TEXT(' ') || C == TEXT(',') || C == TEXT('\n') || C == TEXT('\r') || C == TEXT('\t'))
		{
			continue;
		}
		Out.AppendChar(C);
	}
	return Out;
}

FName FDLWorldSpawnParse::MakeRowKey(const FString& Name, const FString& Region, bool bNameUsedInSeveralRegions)
{
	const FString Clean = SanitizeRowKey(Name);
	return bNameUsedInSeveralRegions ? FName(*FString::Printf(TEXT("%s__%s"), *Clean, *SanitizeRowKey(Region))) : FName(*Clean);
}

bool FDLWorldSpawnParse::IsBodyPattern(const FString& Body)
{
	return Body.StartsWith(TEXT("@"));
}

bool FDLWorldSpawnParse::SplitBodyPattern(const FString& Body, FString& OutPackagePath, FString& OutNameWildcard)
{
	if (!IsBodyPattern(Body))
	{
		return false;
	}
	FString Rel = Body.Mid(1).TrimStartAndEnd();
	Rel.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (Rel.StartsWith(TEXT("/Game/")))
	{
		Rel = Rel.Mid(6);
	}
	Rel.RemoveFromStart(TEXT("/"));
	FString Folder, Wildcard;
	if (!Rel.Split(TEXT("/"), &Folder, &Wildcard, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || Folder.IsEmpty() || Wildcard.IsEmpty())
	{
		return false;
	}
	OutPackagePath = TEXT("/Game/") + Folder;
	OutNameWildcard = Wildcard;
	return true;
}

FString FDLWorldSpawnParse::ToObjectPath(const FString& PackageOrObjectPath)
{
	const FString P = PackageOrObjectPath.TrimStartAndEnd();
	if (P.IsEmpty() || P.Contains(TEXT(".")))
	{
		return P;
	}
	FString Left, AssetName;
	if (!P.Split(TEXT("/"), &Left, &AssetName, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || AssetName.IsEmpty())
	{
		return P;
	}
	return P + TEXT(".") + AssetName;
}
