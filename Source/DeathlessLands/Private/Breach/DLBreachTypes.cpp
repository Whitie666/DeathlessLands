#include "Breach/DLBreachTypes.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Breach/DLBreachSettings.h"
#include "CoreSystems/DLCoreTypes.h"

namespace DLBreach
{

bool ParseRole(const FString& S, EDLRaidRole& Out)
{
	const FString T = S.TrimStartAndEnd();
	if (T.Equals(TEXT("Fodder"), ESearchCase::IgnoreCase)) { Out = EDLRaidRole::Fodder; return true; }
	if (T.Equals(TEXT("Ranged"), ESearchCase::IgnoreCase)) { Out = EDLRaidRole::Ranged; return true; }
	if (T.Equals(TEXT("Caster"), ESearchCase::IgnoreCase)) { Out = EDLRaidRole::Caster; return true; }
	if (T.Equals(TEXT("Brute"), ESearchCase::IgnoreCase))  { Out = EDLRaidRole::Brute;  return true; }
	if (T.Equals(TEXT("Elite"), ESearchCase::IgnoreCase))  { Out = EDLRaidRole::Elite;  return true; }
	if (T.Equals(TEXT("Warden"), ESearchCase::IgnoreCase)) { Out = EDLRaidRole::Warden; return true; }
	if (T.Equals(TEXT("Paragon"), ESearchCase::IgnoreCase)) { Out = EDLRaidRole::Paragon; return true; }
	return false;
}

void ParseThemeEnemies(const FString& S, TArray<FDLThemeEnemy>& Out)
{
	Out.Reset();
	TArray<FString> Parts;
	S.ParseIntoArray(Parts, TEXT(";"));
	for (const FString& P : Parts)
	{
		FString Id, Role;
		if (!P.Split(TEXT(":"), &Id, &Role))
		{
			Id = P;
			Role = TEXT("Fodder");
		}
		FDLThemeEnemy E;
		E.EnemyId = FName(*Id.TrimStartAndEnd());
		if (E.EnemyId.IsNone()) { continue; }
		if (!ParseRole(Role, E.Role)) { E.Role = EDLRaidRole::Fodder; }
		Out.Add(E);
	}
}

void ParseNameList(const FString& S, TArray<FName>& Out)
{
	Out.Reset();
	TArray<FString> Parts;
	S.ParseIntoArray(Parts, TEXT(";"));
	for (const FString& P : Parts)
	{
		const FString T = P.TrimStartAndEnd();
		if (!T.IsEmpty()) { Out.Add(FName(*T)); }
	}
}

bool ListAllows(const FString& List, FName Region)
{
	const FString T = List.TrimStartAndEnd();
	if (T.IsEmpty() || T.Equals(TEXT("Any"), ESearchCase::IgnoreCase))
	{
		return true;
	}
	TArray<FName> Names;
	ParseNameList(T, Names);
	return Names.Contains(Region);
}

} // namespace DLBreach

// ---- Fast array callbacks (clients) --------------------------------------------------------------

void FDLWorldEventMarkerArray::PostReplicatedAdd(const TArrayView<int32>& AddedIndices, int32 FinalSize)
{
	if (Owner)
	{
		for (int32 i : AddedIndices) { Owner->ReceivedAt.Add(Items[i].Id, FPlatformTime::Seconds()); }
		Owner->NotifyMarkersChanged();
	}
}

void FDLWorldEventMarkerArray::PostReplicatedChange(const TArrayView<int32>& ChangedIndices, int32 FinalSize)
{
	if (Owner)
	{
		for (int32 i : ChangedIndices) { Owner->ReceivedAt.Add(Items[i].Id, FPlatformTime::Seconds()); }
		Owner->NotifyMarkersChanged();
	}
}

void FDLWorldEventMarkerArray::PreReplicatedRemove(const TArrayView<int32>& RemovedIndices, int32 FinalSize)
{
	if (Owner)
	{
		for (int32 i : RemovedIndices) { Owner->ReceivedAt.Remove(Items[i].Id); }
		Owner->NotifyMarkersChanged();
	}
}

// ---- UDLBreachSettings fallback (the settings class has no .cpp of its own) ----
FGameplayTag UDLBreachSettings::GetPlayerDeadTag() const
{
	return PlayerDeadTag.IsValid() ? PlayerDeadTag : DLTags::State_Dead.GetTag();
}
