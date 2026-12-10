#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "WorldSpawn/DLWorldSpawnTypes.h"

UDLWorldSpawnSettings::UDLWorldSpawnSettings()
{
	// enemy-ai/_generator/make_enemy_ai.py REGION_BY_CODE (DT_WorldRegions row names).
	RegionIdByCode.Add(TEXT("SA"), TEXT("R_Hearthmere"));
	RegionIdByCode.Add(TEXT("GV"), TEXT("R_Greenvale"));
	RegionIdByCode.Add(TEXT("MW"), TEXT("R_Mirewood"));
	RegionIdByCode.Add(TEXT("HC"), TEXT("R_Hanami"));
	RegionIdByCode.Add(TEXT("EF"), TEXT("R_Emberfall"));
	RegionIdByCode.Add(TEXT("FP"), TEXT("R_Frostpeak"));
	RegionIdByCode.Add(TEXT("SH"), TEXT("R_Highlands"));
	RegionIdByCode.Add(TEXT("SC"), TEXT("R_Scar"));
	RegionIdByCode.Add(TEXT("IW"), TEXT("R_Ironwood"));
	RegionIdByCode.Add(TEXT("BW"), TEXT("R_BrassWastes"));
	RegionIdByCode.Add(TEXT("TR"), TEXT("R_Thornreach"));
	RegionIdByCode.Add(TEXT("BM"), TEXT("R_Bloodmoon"));
	RegionIdByCode.Add(TEXT("KI"), TEXT("R_Kurayami"));
	RegionIdByCode.Add(TEXT("SI"), TEXT("R_Stormcrown"));
	RegionIdByCode.Add(TEXT("EV"), TEXT("R_Everfrost"));
	RegionIdByCode.Add(TEXT("GK"), TEXT("R_GreyKingdom"));

	// DT_WeatherTypes rows.
	FDLWorldSpawnWeatherKeyword& Storm = WeatherKeywords.AddDefaulted_GetRef();
	Storm.Keyword = TEXT("Storm");
	Storm.Weathers = { TEXT("W_Thunderstorm"), TEXT("W_SeaStorm"), TEXT("W_ScarStorm"), TEXT("W_Downpour") };
	FDLWorldSpawnWeatherKeyword& Sand = WeatherKeywords.AddDefaulted_GetRef();
	Sand.Keyword = TEXT("Sandstorm");
	Sand.Weathers = { TEXT("W_Sandstorm") };
	FDLWorldSpawnWeatherKeyword& Snow = WeatherKeywords.AddDefaulted_GetRef();
	Snow.Keyword = TEXT("Snow");
	Snow.Weathers = { TEXT("W_Snow"), TEXT("W_HeavySnow") };

	NonPlaceTargetPrefixes = {
		TEXT("NPC_"), TEXT("Mob_"), TEXT("Elite_"), TEXT("NM_"), TEXT("Boss_"), TEXT("WL_"), TEXT("SG_"), TEXT("AMB_"),
		TEXT("Item_"), TEXT("ITEM_"), TEXT("Mat_"), TEXT("D_"), TEXT("RAID_"), TEXT("Breach_"), TEXT("Ambient_"), TEXT("DEF_") };
	ObjectiveTypesWithoutPOI = {
		TEXT("Talk"), TEXT("Kill"), TEXT("Collect"), TEXT("Choice"), TEXT("Use"), TEXT("Emote"), TEXT("Survive"),
		TEXT("DefeatBoss"), TEXT("ClearDungeon"), TEXT("ClearRaid"), TEXT("CloseBreach"), TEXT("Escort"), TEXT("Follow"),
		TEXT("Chase"), TEXT("Avoid"), TEXT("Duel"), TEXT("Listen"), TEXT("Herd"), TEXT("Catch"), TEXT("Track") };
}

const FDLWorldSpawnAnimRule* UDLWorldSpawnSettings::FindAnimRule(const FString& MeshObjectPath) const
{
	const FDLWorldSpawnAnimRule* Best = nullptr;
	int32 BestLen = -1;
	for (const FDLWorldSpawnAnimRule& Rule : AnimRules)
	{
		if (!Rule.MeshPathPrefix.IsEmpty() && Rule.MeshPathPrefix.Len() > BestLen && MeshObjectPath.StartsWith(Rule.MeshPathPrefix, ESearchCase::IgnoreCase))
		{
			Best = &Rule;
			BestLen = Rule.MeshPathPrefix.Len();
		}
	}
	return Best;
}

bool UDLWorldSpawnSettings::WeatherMatchesKeyword(FName Keyword, FName Weather) const
{
	if (Keyword.IsNone() || Weather.IsNone())
	{
		return false;
	}
	for (const FDLWorldSpawnWeatherKeyword& K : WeatherKeywords)
	{
		if (K.Keyword == Keyword)   // FName compare ignores case
		{
			return K.Weathers.Contains(Weather);
		}
	}
	return Weather == FName(*(TEXT("W_") + Keyword.ToString()));
}

void UDLWorldSpawnSettings::GetBodyChoices(const FString& Body, TArray<FString>& OutObjectPaths) const
{
	const FString Trimmed = Body.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return;
	}
	OutObjectPaths.Add(FDLWorldSpawnParse::ToObjectPath(Trimmed));
	for (const FDLWorldSpawnBodyVariants& V : BodyVariants)
	{
		if (V.Body.TrimStartAndEnd().Equals(Trimmed, ESearchCase::IgnoreCase))
		{
			for (const FString& Alt : V.Alternatives)
			{
				const FString P = FDLWorldSpawnParse::ToObjectPath(Alt);
				if (!P.IsEmpty()) { OutObjectPaths.AddUnique(P); }
			}
			break;
		}
	}
}
