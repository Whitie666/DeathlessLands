// DeathlessLands - map_icons_8dec pack. See header.
#include "Map/DLMapServices.h"
#include "Map/DLMapData.h"

#include "WorldSpawn/DLTownNPC.h"
#include "WorldSpawn/DLWorldSpawnTypes.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "Quests/DLQuestUILibrary.h"

#include "Engine/DataTable.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"

#define LOCTEXT_NAMESPACE "DLMapServices"

namespace DLMapServicesPrivate
{
	static const FString TableContext(TEXT("DLMapServices"));
	constexpr double RefreshSeconds = 1.0;
	constexpr double PointScanUntilFound = 20.0;
	constexpr double PointScanAfterFound = 120.0;
}

UDLMapServicesSubsystem* UDLMapServicesSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLMapServicesSubsystem>() : nullptr;
}

bool UDLMapServicesSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || !World->IsGameWorld()) return false;
	return !IsRunningDedicatedServer();
}

bool UDLMapServicesSubsystem::IsServiceKind(EDLMinimapMarkerKind Kind)
{
	switch (Kind)
	{
	case EDLMinimapMarkerKind::Vendor:
	case EDLMinimapMarkerKind::Blacksmith:
	case EDLMinimapMarkerKind::Enchanter:
	case EDLMinimapMarkerKind::Crafter:
	case EDLMinimapMarkerKind::Stable:
	case EDLMinimapMarkerKind::Inn:
	case EDLMinimapMarkerKind::Travel:
		return true;
	default:
		return false;
	}
}

bool UDLMapServicesSubsystem::ClassifyServices(const FString& Services, EDLMinimapMarkerKind& OutKind)
{
	if (Services.IsEmpty()) return false;
	TArray<FString> Tokens;
	Services.ParseIntoArray(Tokens, TEXT(";"), true);
	auto Has = [&Tokens](std::initializer_list<const TCHAR*> Names)
	{
		for (const FString& T : Tokens)
		{
			const FString Tt = T.TrimStartAndEnd();
			for (const TCHAR* N : Names) { if (Tt.Equals(N, ESearchCase::IgnoreCase)) return true; }
		}
		return false;
	};
	// Priority: the rarer, more specific service wins (a smith who also sells is a smith on the map).
	if (Has({ TEXT("Enchant"), TEXT("Enchanter"), TEXT("Enchanting") }))                 { OutKind = EDLMinimapMarkerKind::Enchanter; return true; }
	if (Has({ TEXT("Craft"), TEXT("Blacksmith"), TEXT("Smith"), TEXT("Forge"), TEXT("Repair") })) { OutKind = EDLMinimapMarkerKind::Blacksmith; return true; }
	if (Has({ TEXT("DefenceCraft"), TEXT("DefenseCraft"), TEXT("Socket"), TEXT("Gems"), TEXT("Dye"), TEXT("Tailor"), TEXT("Alchemy") })) { OutKind = EDLMinimapMarkerKind::Crafter; return true; }
	if (Has({ TEXT("Stable"), TEXT("Mounts"), TEXT("Pets") }))                           { OutKind = EDLMinimapMarkerKind::Stable; return true; }
	if (Has({ TEXT("Rest"), TEXT("Inn"), TEXT("Tavern") }))                              { OutKind = EDLMinimapMarkerKind::Inn; return true; }
	if (Has({ TEXT("Vendor"), TEXT("BuyBack"), TEXT("Shop"), TEXT("Merchant"), TEXT("Blessing") })) { OutKind = EDLMinimapMarkerKind::Vendor; return true; }
	if (Has({ TEXT("Ferry"), TEXT("Travel"), TEXT("Flight"), TEXT("Boat") }))            { OutKind = EDLMinimapMarkerKind::Travel; return true; }
	return false;
}

FText UDLMapServicesSubsystem::ServiceName(EDLMinimapMarkerKind Kind)
{
	switch (Kind)
	{
	case EDLMinimapMarkerKind::Vendor:     return LOCTEXT("Merchant", "Merchant");
	case EDLMinimapMarkerKind::Blacksmith: return LOCTEXT("Blacksmith", "Blacksmith");
	case EDLMinimapMarkerKind::Enchanter:  return LOCTEXT("Enchanter", "Enchanter");
	case EDLMinimapMarkerKind::Crafter:    return LOCTEXT("Crafter", "Crafter");
	case EDLMinimapMarkerKind::Stable:     return LOCTEXT("Stable", "Stable");
	case EDLMinimapMarkerKind::Inn:        return LOCTEXT("Inn", "Inn");
	case EDLMinimapMarkerKind::Travel:     return LOCTEXT("Travel", "Travel");
	default:                               return FText::GetEmpty();
	}
}

void UDLMapServicesSubsystem::Add(FName Id, const FVector& Location, const FString& Services, const FString& FallbackLabel)
{
	EDLMinimapMarkerKind Kind;
	if (Id.IsNone() || !ClassifyServices(Services, Kind)) return;
	FText Name = UDLQuestUILibrary::GetDisplayName(this, Id);
	if (Name.IsEmpty() || Name.ToString() == Id.ToString())
	{
		Name = FallbackLabel.IsEmpty() ? FText::FromName(Id) : FText::FromString(FallbackLabel);
	}
	FDLMapService& S = ById.FindOrAdd(Id);
	S.Id = Id;
	S.Location = Location;
	S.Kind = Kind;
	S.Label = FText::Format(LOCTEXT("ServiceLabel", "{0} · {1}"), Name, ServiceName(Kind));
}

void UDLMapServicesSubsystem::ScanSpawnPoints()
{
	UWorld* World = GetWorld();
	if (!World) return;
	const UDLWorldSpawnSettings* Settings = UDLWorldSpawnSettings::Get();
	if (!bTableTried)
	{
		bTableTried = true;
		SpawnTable = Settings->WorldSpawnsTable.LoadSynchronous();   // /Game/Data (always cooked); once per world
	}
	if (!SpawnTable) return;

	const FName Tag = Settings->SpawnPointTag;
	int32 Found = 0;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		ATargetPoint* TP = *It;
		if (!TP || !TP->ActorHasTag(Tag)) continue;
		EDLWorldSpawnKind Kind; FName Id, Region;
		if (!FDLWorldSpawnParse::ParsePointTags(TP->Tags, Tag, Kind, Id, Region)) continue;
		// Same row lookup as the spawner: plain name first, "<Name>__<Region>" for names used in several regions.
		const FName Plain = FDLWorldSpawnParse::MakeRowKey(Id.ToString(), FString(), false);
		const FDLWorldSpawnRow* Row = SpawnTable->FindRow<FDLWorldSpawnRow>(Plain, DLMapServicesPrivate::TableContext, false);
		if ((!Row || (!Region.IsNone() && !Row->Region.IsNone() && Row->Region != Region)) && !Region.IsNone())
		{
			const FName Keyed = FDLWorldSpawnParse::MakeRowKey(Id.ToString(), Region.ToString(), true);
			if (const FDLWorldSpawnRow* R2 = SpawnTable->FindRow<FDLWorldSpawnRow>(Keyed, DLMapServicesPrivate::TableContext, false)) Row = R2;
		}
		if (!Row || Row->Services.IsEmpty()) continue;
		++Found;
		Add(Id, TP->GetActorLocation(), Row->Services, Row->Label);
	}
	bPointsFound = bPointsFound || Found > 0;
}

void UDLMapServicesSubsystem::Refresh()
{
	UWorld* World = GetWorld();
	if (!World) return;
	const double Now = World->GetRealTimeSeconds();
	if (Now >= NextPointScan)
	{
		ScanSpawnPoints();
		NextPointScan = Now + (bPointsFound ? DLMapServicesPrivate::PointScanAfterFound : DLMapServicesPrivate::PointScanUntilFound);
	}
	// Live NPCs win: their position is where they actually stand (after spawning / schedules).
	for (TActorIterator<ADLTownNPC> It(World); It; ++It)
	{
		const ADLTownNPC* NPC = *It;
		if (!NPC || NPC->IsTownsfolk()) continue;
		Add(NPC->GetNPCId(), NPC->GetActorLocation(), NPC->GetServices(), NPC->GetSpawnLabel());
	}
	Cached.Reset(ById.Num());
	for (const TPair<FName, FDLMapService>& P : ById) Cached.Add(P.Value);
}

const TArray<FDLMapService>& UDLMapServicesSubsystem::GetServices()
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;
	if (Now >= NextRefresh)
	{
		NextRefresh = Now + DLMapServicesPrivate::RefreshSeconds;
		Refresh();
	}
	return Cached;
}

void UDLMapServicesSubsystem::AppendServiceMarkers(const UObject* WorldContext, TArray<FDLHUDMapMarker>& Out)
{
	UDLMapServicesSubsystem* Sub = Get(WorldContext);
	if (!Sub) return;
	UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(WorldContext);
	for (const FDLMapService& S : Sub->GetServices())
	{
		if (MapData && !MapData->IsRevealedAt(S.Location)) continue;
		FDLHUDMapMarker& M = Out.AddDefaulted_GetRef();
		M.Location = S.Location;
		M.Kind = S.Kind;
		M.Color = FLinearColor::White;
		M.bTracked = false;
	}
}

#undef LOCTEXT_NAMESPACE
