#include "Quests/DLQuestDatabase.h"
#include "Engine/Engine.h"
#include "Quests/DLQuestSettings.h"

#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLQuestData, Log, All);

namespace
{
	const TArray<FName> GEmptyNames;
	const TArray<const FDLDialogueRow*> GEmptyLines;

	UDataTable* LoadTable(const TSoftObjectPtr<UDataTable>& Soft, const TCHAR* What)
	{
		if (Soft.IsNull())
		{
			UE_LOG(LogDLQuestData, Warning, TEXT("Quest settings: table %s is not set (Project Settings > Game > DeathlessLands Quests)."), What);
			return nullptr;
		}
		UDataTable* T = Soft.LoadSynchronous();
		if (!T) { UE_LOG(LogDLQuestData, Error, TEXT("Quest settings: table %s failed to load."), What); }
		return T;
	}

	template <typename RowT, typename MapT>
	void IndexRows(UDataTable* T, MapT& Out, TArray<FName>* OutIds = nullptr)
	{
		if (!T) return;
		if (T->GetRowStruct() != RowT::StaticStruct())
		{
			UE_LOG(LogDLQuestData, Error, TEXT("%s uses row struct %s, expected %s."), *T->GetName(),
				*GetNameSafe(T->GetRowStruct()), *RowT::StaticStruct()->GetName());
			return;
		}
		T->ForeachRow<RowT>(TEXT("DLQuestDatabase"), [&](const FName& Key, const RowT& Row)
		{
			Out.Add(Key, &Row);
			if (OutIds) OutIds->Add(Key);
		});
	}

	void SplitIds(const FString& S, TArray<FName>& Out)
	{
		TArray<FString> Parts;
		S.ParseIntoArray(Parts, TEXT(";"), true);
		for (FString& P : Parts)
		{
			P.TrimStartAndEndInline();
			if (!P.IsEmpty()) Out.Add(FName(*P));
		}
	}
}

UDLQuestDatabase* UDLQuestDatabase::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLQuestDatabase>() : nullptr;
}

void UDLQuestDatabase::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadAll();
}

void UDLQuestDatabase::Deinitialize()
{
	QuestRows.Reset(); QuestsByGiver.Reset(); PoolOfQuest.Reset(); QuestsByPool.Reset(); PoolUnlockLevel.Reset();
	DialogueByQuest.Reset(); AmbientByNPC.Reset(); NPCRows.Reset(); ChoicesByQuest.Reset();
	POIRows.Reset(); LocationRows.Reset(); WaystoneRows.Reset(); WaystoneByTown.Reset(); AchievementRows.Reset(); LootRows.Reset();
	CellRegion.Empty(); KeepAlive.Reset();
	bLoaded = false;
	Super::Deinitialize();
}

void UDLQuestDatabase::LoadAll()
{
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	GroupTypes = TSet<FName>(S->GroupObjectiveTypes);
	ProximityTypes = TSet<FName>(S->ProximityObjectiveTypes);

	UDataTable* TQuests = LoadTable(S->Quests, TEXT("Quests"));
	UDataTable* TDialogue = LoadTable(S->Dialogue, TEXT("Dialogue"));
	UDataTable* TNPCs = LoadTable(S->NPCs, TEXT("NPCs"));
	UDataTable* TPOIs = LoadTable(S->POIs, TEXT("POIs"));
	UDataTable* TLocations = LoadTable(S->Locations, TEXT("Locations"));
	UDataTable* TWaystones = LoadTable(S->Waystones, TEXT("Waystones"));
	UDataTable* TAch = LoadTable(S->Achievements, TEXT("Achievements"));
	UDataTable* TChoices = LoadTable(S->Choices, TEXT("Choices"));
	UDataTable* TLoot = LoadTable(S->QuestLootTables, TEXT("QuestLootTables"));
	for (UDataTable* T : { TQuests, TDialogue, TNPCs, TPOIs, TLocations, TWaystones, TAch, TChoices, TLoot })
	{
		if (T) KeepAlive.Add(T);
	}

	IndexRows<FQuestRow>(TQuests, QuestRows, &AllQuestIds);
	for (const TPair<FName, const FQuestRow*>& P : QuestRows)
	{
		const FQuestRow& Q = *P.Value;
		if (!Q.Giver.IsNone()) QuestsByGiver.FindOrAdd(Q.Giver).Add(P.Key);

		TArray<FString> Tags;
		Q.Tags.ParseIntoArray(Tags, TEXT(";"), true);
		for (const FString& Tag : Tags)
		{
			if (Tag.StartsWith(TEXT("RedPool_")) || Tag.StartsWith(TEXT("BlackPool_")))
			{
				const FName Pool(*Tag);
				PoolOfQuest.Add(P.Key, Pool);
				QuestsByPool.FindOrAdd(Pool).Add(P.Key);
				int32& Lvl = PoolUnlockLevel.FindOrAdd(Pool, MAX_int32);
				Lvl = FMath::Min(Lvl, FMath::Max(1, Q.UnlockLevel));
			}
		}
	}

	if (TDialogue && TDialogue->GetRowStruct() == FDLDialogueRow::StaticStruct())
	{
		TDialogue->ForeachRow<FDLDialogueRow>(TEXT("DLQuestDatabase"), [&](const FName&, const FDLDialogueRow& Row)
		{
			if (Row.QuestId.IsNone() || Row.Stage == TEXT("Ambient"))
			{
				AmbientByNPC.FindOrAdd(Row.NPC).Add(&Row);
			}
			else
			{
				DialogueByQuest.FindOrAdd(Row.QuestId).FindOrAdd(Row.Stage).Add(&Row);
			}
		});
		for (TPair<FName, TMap<FName, TArray<const FDLDialogueRow*>>>& Q : DialogueByQuest)
		{
			for (TPair<FName, TArray<const FDLDialogueRow*>>& St : Q.Value)
			{
				St.Value.Sort([](const FDLDialogueRow& A, const FDLDialogueRow& B) { return A.Order < B.Order; });
			}
		}
	}

	IndexRows<FDLQuestNPCRow>(TNPCs, NPCRows);
	IndexRows<FDLQuestPOIRow>(TPOIs, POIRows);
	IndexRows<FWorldLocationsRow>(TLocations, LocationRows, &AllLocationIds);
	IndexRows<FDLWaystoneRow>(TWaystones, WaystoneRows, &AllWaystoneIds);
	for (const TPair<FName, const FDLWaystoneRow*>& W : WaystoneRows) WaystoneByTown.Add(W.Value->TownId, W.Key);
	IndexRows<FDLAchievementRow>(TAch, AchievementRows);
	IndexRows<FDLQuestLootTableRow>(TLoot, LootRows);

	if (TChoices && TChoices->GetRowStruct() == FDLQuestChoiceRow::StaticStruct())
	{
		TChoices->ForeachRow<FDLQuestChoiceRow>(TEXT("DLQuestDatabase"), [&](const FName&, const FDLQuestChoiceRow& Row)
		{
			ChoicesByQuest.FindOrAdd(Row.QuestId).Add(&Row);
		});
		for (TPair<FName, TArray<const FDLQuestChoiceRow*>>& C : ChoicesByQuest)
		{
			C.Value.Sort([](const FDLQuestChoiceRow& A, const FDLQuestChoiceRow& B) { return A.Letter < B.Letter; });
		}
	}

	BuildFog();

	bLoaded = TQuests != nullptr;
	UE_LOG(LogDLQuestData, Log, TEXT("Quest data: %d quests, %d dialogue quests, %d NPCs, %d POIs, %d locations, %d waystones, %d achievements, %d pools."),
		QuestRows.Num(), DialogueByQuest.Num(), NPCRows.Num(), POIRows.Num(), LocationRows.Num(), WaystoneRows.Num(), AchievementRows.Num(), QuestsByPool.Num());
}

void UDLQuestDatabase::BuildFog()
{
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	FogGridSize = FMath::Clamp(S->FogGridSize, 64, 2048);
	HalfSize_cm = S->WorldHalfSize_m * 100.f;
	CellSize_cm = (HalfSize_cm * 2.f) / FogGridSize;

	const int32 N = FogGridSize * FogGridSize;
	CellRegion.Init(254, N);   // default: land, no region (works without the table)
	FogRegionIds.Reset();
	RegionLandCells.Reset();
	TotalLandCells = N;

	UDataTable* Legend = S->FogRegionLegend.IsNull() ? nullptr : S->FogRegionLegend.LoadSynchronous();
	UDataTable* Cells = S->FogCells.IsNull() ? nullptr : S->FogCells.LoadSynchronous();
	if (!Legend || !Cells) return;
	KeepAlive.Add(Legend);

	TMap<TCHAR, uint8> LetterToIndex;
	Legend->ForeachRow<FDLFogRegionLegendRow>(TEXT("DLQuestDatabase"), [&](const FName& Key, const FDLFogRegionLegendRow& Row)
	{
		if (Row.Letter.Len() > 0 && FogRegionIds.Num() < 250)
		{
			LetterToIndex.Add(Row.Letter[0], (uint8)FogRegionIds.Num());
			FogRegionIds.Add(Key);
		}
	});
	RegionLandCells.Init(0, FogRegionIds.Num());
	TotalLandCells = 0;

	// Rows R000..R511, north edge first. Map Y (data north) = -UE Y, so row r covers UE Y from -Half + r*Cell.
	int32 RowsRead = 0;
	Cells->ForeachRow<FDLFogCellRow>(TEXT("DLQuestDatabase"), [&](const FName& Key, const FDLFogCellRow& Row)
	{
		const int32 R = FCString::Atoi(*Key.ToString().RightChop(1));
		if (R < 0 || R >= FogGridSize) return;
		++RowsRead;
		const int32 Len = FMath::Min(Row.Cells.Len(), FogGridSize);
		for (int32 C = 0; C < Len; ++C)
		{
			const TCHAR Ch = Row.Cells[C];
			uint8 V = 254;
			if (Ch == TEXT('.')) V = 255;
			else if (const uint8* Idx = LetterToIndex.Find(Ch)) V = *Idx;
			CellRegion[R * FogGridSize + C] = V;
			if (V != 255)
			{
				++TotalLandCells;
				if (V < 250) ++RegionLandCells[V];
			}
		}
	});
	if (RowsRead != FogGridSize)
	{
		UE_LOG(LogDLQuestData, Warning, TEXT("DT_FogCells has %d rows, FogGridSize is %d. Re-run make_quest_data.py with the same size."), RowsRead, FogGridSize);
	}
}

// ------------------------------------------------------------------------------------------------

const FQuestRow* UDLQuestDatabase::FindQuest(FName QuestId) const
{
	const FQuestRow* const* R = QuestRows.Find(QuestId);
	return R ? *R : nullptr;
}

const FQuestObjective* UDLQuestDatabase::FindObjective(FName QuestId, int32 Step) const
{
	const FQuestRow* Q = FindQuest(QuestId);
	return (Q && Q->Objectives.IsValidIndex(Step)) ? &Q->Objectives[Step] : nullptr;
}

int32 UDLQuestDatabase::NumObjectives(FName QuestId) const
{
	const FQuestRow* Q = FindQuest(QuestId);
	return Q ? Q->Objectives.Num() : 0;
}

const TArray<FName>& UDLQuestDatabase::GetQuestsByGiver(FName NPCId) const
{
	const TArray<FName>* L = QuestsByGiver.Find(NPCId);
	return L ? *L : GEmptyNames;
}

FName UDLQuestDatabase::GetPoolOf(FName QuestId) const
{
	const FName* P = PoolOfQuest.Find(QuestId);
	return P ? *P : NAME_None;
}

const TArray<FName>& UDLQuestDatabase::GetPoolQuests(FName Pool) const
{
	const TArray<FName>* L = QuestsByPool.Find(Pool);
	return L ? *L : GEmptyNames;
}

TArray<FName> UDLQuestDatabase::GetPrereqs(FName QuestId) const
{
	TArray<FName> Out;
	if (const FQuestRow* Q = FindQuest(QuestId)) SplitIds(Q->Prereqs, Out);
	return Out;
}

TArray<FName> UDLQuestDatabase::GetUnlocks(FName QuestId) const
{
	TArray<FName> Out;
	if (const FQuestRow* Q = FindQuest(QuestId)) SplitIds(Q->Rewards.Unlocks, Out);
	return Out;
}

bool UDLQuestDatabase::HasTag(FName QuestId, FName Tag) const
{
	const FQuestRow* Q = FindQuest(QuestId);
	if (!Q) return false;
	TArray<FName> Tags;
	SplitIds(Q->Tags, Tags);
	return Tags.Contains(Tag);
}

FText UDLQuestDatabase::GetQuestName(FName QuestId) const
{
	const FQuestRow* Q = FindQuest(QuestId);
	return Q ? Q->QuestName : FText::FromName(QuestId);
}

int64 UDLQuestDatabase::GetXPToNext(int32 Level) const
{
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	return (int64)FMath::RoundToDouble(S->XPToNextBase + S->XPToNextPerLevel * FMath::Max(0, Level - 1));
}

int64 UDLQuestDatabase::GetQuestXP(FName QuestId, int32 QuestLevel, int32 HeroLevel) const
{
	const FQuestRow* Q = FindQuest(QuestId);
	if (!Q) return 0;
	double XP = (double)Q->Rewards.XPFrac * (double)GetXPToNext(FMath::Max(1, QuestLevel));
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	// Big XP, but never a full level on its own (Whitie 4 Dec).
	XP = FMath::Min(XP, (double)S->QuestXPCapOfLevel * (double)GetXPToNext(FMath::Max(1, HeroLevel)));
	if (Q->LevelMode == EQuestLevelMode::Static && S->GreyQuestLevelGap > 0 && HeroLevel - QuestLevel >= S->GreyQuestLevelGap)
	{
		XP *= S->GreyQuestXPMult;
	}
	return (int64)FMath::RoundToDouble(XP);
}

const TArray<const FDLDialogueRow*>& UDLQuestDatabase::GetDialogue(FName QuestId, FName Stage) const
{
	if (const TMap<FName, TArray<const FDLDialogueRow*>>* Q = DialogueByQuest.Find(QuestId))
	{
		if (const TArray<const FDLDialogueRow*>* L = Q->Find(Stage)) return *L;
	}
	return GEmptyLines;
}

const TArray<const FDLDialogueRow*>& UDLQuestDatabase::GetAmbient(FName NPCId) const
{
	const TArray<const FDLDialogueRow*>* L = AmbientByNPC.Find(NPCId);
	return L ? *L : GEmptyLines;
}

const FDLQuestNPCRow* UDLQuestDatabase::FindNPC(FName NPCId) const
{
	const FDLQuestNPCRow* const* R = NPCRows.Find(NPCId);
	return R ? *R : nullptr;
}

FText UDLQuestDatabase::GetNPCName(FName NPCId) const
{
	const FDLQuestNPCRow* N = FindNPC(NPCId);
	return N ? N->NPCName : FText::FromName(NPCId);
}

TArray<const FDLQuestChoiceRow*> UDLQuestDatabase::GetStoryChoices(FName QuestId) const
{
	const TArray<const FDLQuestChoiceRow*>* L = ChoicesByQuest.Find(QuestId);
	return L ? *L : TArray<const FDLQuestChoiceRow*>();
}

const FDLQuestPOIRow* UDLQuestDatabase::FindPOI(FName Id) const
{
	const FDLQuestPOIRow* const* R = POIRows.Find(Id);
	return R ? *R : nullptr;
}

const FWorldLocationsRow* UDLQuestDatabase::FindLocation(FName LocationId) const
{
	const FWorldLocationsRow* const* R = LocationRows.Find(LocationId);
	return R ? *R : nullptr;
}

const FDLWaystoneRow* UDLQuestDatabase::FindWaystone(FName WaystoneId) const
{
	const FDLWaystoneRow* const* R = WaystoneRows.Find(WaystoneId);
	return R ? *R : nullptr;
}

FName UDLQuestDatabase::GetWaystoneOfTown(FName TownId) const
{
	const FName* W = WaystoneByTown.Find(TownId);
	return W ? *W : NAME_None;
}

const FDLAchievementRow* UDLQuestDatabase::FindAchievement(FName Id) const
{
	const FDLAchievementRow* const* R = AchievementRows.Find(Id);
	return R ? *R : nullptr;
}

const FDLQuestLootTableRow* UDLQuestDatabase::FindQuestLootTable(FName Id) const
{
	const FDLQuestLootTableRow* const* R = LootRows.Find(Id);
	return R ? *R : nullptr;
}

FIntPoint UDLQuestDatabase::WorldToCellXY(const FVector& WorldLocation) const
{
	const int32 X = FMath::FloorToInt32((WorldLocation.X + HalfSize_cm) / CellSize_cm);
	const int32 Y = FMath::FloorToInt32((WorldLocation.Y + HalfSize_cm) / CellSize_cm);
	return FIntPoint(X, Y);
}

int32 UDLQuestDatabase::WorldToCell(const FVector& WorldLocation) const
{
	const FIntPoint C = WorldToCellXY(WorldLocation);
	if (C.X < 0 || C.Y < 0 || C.X >= FogGridSize || C.Y >= FogGridSize) return INDEX_NONE;
	return C.Y * FogGridSize + C.X;
}

FVector UDLQuestDatabase::CellToWorld(int32 CellX, int32 CellY) const
{
	return FVector(-HalfSize_cm + (CellX + 0.5f) * CellSize_cm, -HalfSize_cm + (CellY + 0.5f) * CellSize_cm, 0.f);
}
