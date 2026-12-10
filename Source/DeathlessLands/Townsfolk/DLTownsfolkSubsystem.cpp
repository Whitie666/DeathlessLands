#include "Townsfolk/DLTownsfolkSubsystem.h"
#include "Townsfolk/DLTownsfolkAppearanceComponent.h"
#include "Townsfolk/DLTownsfolkGalleryActor.h"
#include "Townsfolk/DLTownsfolkSettings.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "Gear/DLGearVisualSettings.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

namespace DLTownsfolkSubsystemPrivate
{
	// perf_p3: A/B switch for profiling runs (dl.Townsfolk.Sleep_m 0 = never sleep, 150 = sleep past 150 m).
	static TAutoConsoleVariable<float> CVarTownsfolkSleepM(
		TEXT("dl.Townsfolk.Sleep_m"), -1.f,
		TEXT("Townsfolk farther than this (m) sleep: no ticks, culled by max draw distance. -1 = DLTownsfolkSettings::SleepDistance_m, 0 = never."),
		ECVF_Default);

	const TCHAR* TownsfolkHairMaterial = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/MI_Hair.MI_Hair");

	bool TownsfolkAssetExists(const FSoftObjectPath& Path)
	{
		if (Path.IsNull())
		{
			return false;
		}
		if (Path.ResolveObject())
		{
			return true;
		}
		const IAssetRegistry* AR = IAssetRegistry::Get();
		if (AR && AR->GetAssetByObjectPath(Path).IsValid())
		{
			return true;
		}
		// 6 Dec: in -game runs of the editor build the registry is still scanning when the world spawns start, so it
		// answered "missing" and early spawns kept the old citizen bodies. The package file check works at any time.
		return FPackageName::DoesPackageExist(Path.GetLongPackageName());
	}

	APlayerController* TownsfolkLocalPC(UWorld* World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalController())
			{
				return PC;
			}
		}
		return nullptr;
	}

	FString TownsfolkDescribe(const FName Profile, const FDLTownsfolkLook& Look)
	{
		const FDLAppearance& A = Look.Appearance;
		const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
		FString Gear;
		for (const FDLGearPieceDesc& P : Look.Gear)
		{
			const UEnum* SlotEnum = StaticEnum<EDLGearSlot>();
			const UEnum* ClassEnum = StaticEnum<EDLArmorClass>();
			Gear += FString::Printf(TEXT("%s%s:%s"), Gear.IsEmpty() ? TEXT("") : TEXT(" "),
				*SlotEnum->GetNameStringByValue((int64)P.Slot).Left(5), *ClassEnum->GetNameStringByValue((int64)P.ArmorClass).Left(4));
		}
		return FString::Printf(TEXT("%s %s, %s\n%s"), *Profile.ToString(), A.bFemale ? TEXT("F") : TEXT("M"),
			Styles.IsValidIndex(A.HairStyle) ? Styles[A.HairStyle].Label : TEXT("?"), *Gear);
	}
}

using namespace DLTownsfolkSubsystemPrivate;

UDLTownsfolkSubsystem* UDLTownsfolkSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLTownsfolkSubsystem>() : nullptr;
}

bool UDLTownsfolkSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && Super::ShouldCreateSubsystem(Outer);
}

void UDLTownsfolkSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UDLTownsfolkSubsystem::Deinitialize()
{
	Queue.Reset();
	Dressed.Reset();
	ClearGallery();
	for (TPair<FSoftObjectPath, TSharedPtr<FStreamableHandle>>& H : AssetHandles)
	{
		if (H.Value.IsValid()) { H.Value->ReleaseHandle(); }
	}
	AssetHandles.Reset();
	if (CoreHandle.IsValid())
	{
		CoreHandle->ReleaseHandle();
		CoreHandle.Reset();
	}
	Super::Deinitialize();
}

TStatId UDLTownsfolkSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLTownsfolkSubsystem, STATGROUP_Tickables);
}

bool UDLTownsfolkSubsystem::IsVisualMachine() const
{
	return GetWorld() && GetWorld()->GetNetMode() != NM_DedicatedServer;
}

// ---------------------------------------------------------------------------------------------
// Tables and asset checks
// ---------------------------------------------------------------------------------------------

bool UDLTownsfolkSubsystem::LoadTables()
{
	if (bTablesTried)
	{
		return bTablesOk;
	}
	bTablesTried = true;
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	SpawnsTable = S->SpawnsTable.LoadSynchronous();     // small tables: a sync load at first use is fine
	ProfilesTable = S->ProfilesTable.LoadSynchronous();
	RegionsTable = S->RegionsTable.LoadSynchronous();   // optional
	bTablesOk = SpawnsTable && ProfilesTable;
	if (!bTablesOk)
	{
		Reason = TEXT("DT_TownsfolkSpawns or DT_TownsfolkProfiles is not imported (see townsfolk README)");
		UE_LOG(LogDLTownsfolk, Warning, TEXT("Townsfolk: %s. Town NPCs keep their Body meshes."), *Reason);
	}
	return bTablesOk;
}

bool UDLTownsfolkSubsystem::BodiesExist()
{
	if (BodiesState >= 0)
	{
		return BodiesState == 1;
	}
	bool bOk = true;   // TownsfolkAssetExists falls back to the package file, so no wait for the registry scan
	for (const bool bFemale : { true, false })
	{
		bOk &= TownsfolkAssetExists(FSoftObjectPath(DLCreator::GetHumanBodyMeshPath(bFemale)));
		bOk &= TownsfolkAssetExists(FSoftObjectPath(DLCreator::GetHumanHeadMeshPath(bFemale)));
	}
	BodiesState = bOk ? 1 : 0;
	if (!bOk)
	{
		Reason = TEXT("the creator's MetaHuman bodies/heads are not in this build");
		UE_LOG(LogDLTownsfolk, Warning, TEXT("Townsfolk: %s. Town NPCs keep their Body meshes."), *Reason);
	}
	return bOk;
}

bool UDLTownsfolkSubsystem::ClothesExist()
{
	if (!UDLTownsfolkSettings::Get()->bRequireClothes)
	{
		return true;
	}
	if (ClothesState >= 0)
	{
		return ClothesState == 1;
	}
	const IAssetRegistry* AR = IAssetRegistry::Get();
	if (AR && AR->IsLoadingAssets())
	{
		return false;
	}
	const UDataTable* Looks = UDLGearVisualSettings::Get()->Looks.LoadSynchronous();
	bool bOk = Looks != nullptr;
	for (const bool bFemale : { true, false })
	{
		for (const EDLGearSlot Slot : { EDLGearSlot::Chest, EDLGearSlot::Legs })
		{
			bool bFound = false;
			if (Looks)
			{
				Looks->ForeachRow<FDLGearLookRow>(TEXT("DLTownsfolk"), [&](const FName&, const FDLGearLookRow& R)
				{
					if (bFound || R.Slot != Slot || !R.SetId.IsNone() || R.MinRarity != EDLGearRarity::Common
						|| (R.ArmorClass != EDLArmorClass::Cloth && R.ArmorClass != EDLArmorClass::Leather))
					{
						return;
					}
					bFound = TownsfolkAssetExists((bFemale ? R.MeshFemale : R.MeshMale).ToSoftObjectPath()) || TownsfolkAssetExists(R.RigidMesh.ToSoftObjectPath());
				});
			}
			bOk &= bFound;
		}
	}
	ClothesState = bOk ? 1 : 0;
	if (!bOk)
	{
		Reason = TEXT("no Common cloth/leather Chest and Legs models are imported yet (armor import pending; bRequireClothes)");
		UE_LOG(LogDLTownsfolk, Log, TEXT("Townsfolk: %s. Town NPCs keep their Body meshes."), *Reason);
	}
	return bOk;
}

FString UDLTownsfolkSubsystem::GetStatusText()
{
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	const bool bOn = S->bEnabled && LoadTables() && BodiesExist() && ClothesExist();
	int32 Alive = 0;
	for (const TWeakObjectPtr<UDLTownsfolkAppearanceComponent>& W : Dressed) { Alive += W.IsValid() ? 1 : 0; }
	return FString::Printf(TEXT("Townsfolk: %s%s | dressed now %d (total %d), queued %d, core assets %s, strand hair shown %d (full %d)"),
		bOn ? TEXT("creator looks ON") : TEXT("creator looks OFF"), bOn ? TEXT("") : *FString::Printf(TEXT(" (%s)"), S->bEnabled ? *Reason : TEXT("switched off")),
		Alive, NumDressedTotal, Queue.Num(), bCoreReady ? TEXT("loaded") : TEXT("loading"), NumGroomsShown, NumFullGrooms);
}

// ---------------------------------------------------------------------------------------------
// Server: keys
// ---------------------------------------------------------------------------------------------

bool UDLTownsfolkSubsystem::MakeKeyForSpawn(FName RowKey, FName Id, FName RegionCode, bool bCrowd, int32 Slot, FDLTownsfolkKey& OutKey)
{
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	if (!S->bEnabled || (bCrowd ? !S->bCrowds : !S->bTownNPCs) || !LoadTables() || !BodiesExist() || !ClothesExist())
	{
		return false;
	}
	FName Found;
	const FDLTownsfolkSpawnRow* Row = nullptr;
	const FName Candidates[] = { RowKey, Id, Id.IsNone() ? NAME_None : FName(*FString::Printf(TEXT("%s__%s"), *Id.ToString(), *RegionCode.ToString())) };
	for (const FName& C : Candidates)
	{
		if (!C.IsNone() && (Row = SpawnsTable->FindRow<FDLTownsfolkSpawnRow>(C, TEXT("DLTownsfolk"), false)) != nullptr)
		{
			Found = C;
			break;
		}
	}
	bool bDefaultRow = false;
	if (!Row && !bCrowd && !Id.IsNone() && !S->DefaultNPCSpawnRow.IsNone() && !S->KeepBodyNPCIds.Contains(Id))
	{
		// A person NPC with no row of its own (added after the tables were generated): default creator look, never the old body.
		if ((Row = SpawnsTable->FindRow<FDLTownsfolkSpawnRow>(S->DefaultNPCSpawnRow, TEXT("DLTownsfolk"), false)) != nullptr)
		{
			Found = S->DefaultNPCSpawnRow;
			bDefaultRow = true;
			UE_LOG(LogDLTownsfolk, Verbose, TEXT("Townsfolk: NPC %s has no DT_TownsfolkSpawns row; using %s (add a row in the generator)."), *Id.ToString(), *Found.ToString());
		}
	}
	if (!Row || !ProfilesTable->FindRow<FDLTownsfolkProfileRow>(Row->Profile, TEXT("DLTownsfolk"), false))
	{
		return false;   // not a person (animals, swarms, Paragon-only rows): keep the Body mesh
	}
	OutKey.SpawnRow = Found;
	OutKey.Region = Row->Region.IsNone() ? RegionCode : Row->Region;
	// Default-row NPCs seed from their own id so they do not all share one face.
	OutKey.Seed = DLTownsfolk::MakeSeed(bDefaultRow ? Id : Found, Slot, S->GlobalSalt);
	return true;
}

bool UDLTownsfolkSubsystem::CanMakeLooks()
{
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	return S->bEnabled && LoadTables() && BodiesExist() && ClothesExist();
}

bool UDLTownsfolkSubsystem::RollLook(const FDLTownsfolkKey& Key, FDLTownsfolkLook& Out)
{
	if (!LoadTables())
	{
		return false;
	}
	const FDLTownsfolkSpawnRow* Spawn = SpawnsTable->FindRow<FDLTownsfolkSpawnRow>(Key.SpawnRow, TEXT("DLTownsfolk"), false);
	const FDLTownsfolkProfileRow* Profile = Spawn ? ProfilesTable->FindRow<FDLTownsfolkProfileRow>(Spawn->Profile, TEXT("DLTownsfolk"), false) : nullptr;
	if (!Profile)
	{
		return false;
	}
	const FDLTownsfolkRegionRow* Region = RegionsTable ? RegionsTable->FindRow<FDLTownsfolkRegionRow>(Key.Region, TEXT("DLTownsfolk"), false) : nullptr;
	DLTownsfolk::Roll(Key.Seed, *Spawn, *Profile, Region, Out);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Rendering machines: queue, preload, dress
// ---------------------------------------------------------------------------------------------

bool UDLTownsfolkSubsystem::Enqueue(AActor* Actor, USkeletalMeshComponent* Body, const FDLTownsfolkKey& Key, bool bCrowd)
{
	if (!IsVisualMachine() || !Actor || !Body || !Key.IsValid() || !LoadTables() || !BodiesExist()
		|| !SpawnsTable->FindRow<FDLTownsfolkSpawnRow>(Key.SpawnRow, TEXT("DLTownsfolk"), false))
	{
		return false;
	}
	FPending& P = Queue.AddDefaulted_GetRef();
	P.Actor = Actor;
	P.Body = Body;
	P.Key = Key;
	P.bCrowd = bCrowd;
	StartCorePreload();
	return true;
}

void UDLTownsfolkSubsystem::StartCorePreload()
{
	if (CoreHandle.IsValid() || bCoreReady)
	{
		return;
	}
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	const UDLGearVisualSettings* G = UDLGearVisualSettings::Get();
	TArray<FSoftObjectPath> Paths;
	auto Add = [&Paths](const FSoftObjectPath& P) { if (!P.IsNull()) { Paths.AddUnique(P); } };
	for (const bool bFemale : { true, false })
	{
		Add(FSoftObjectPath(DLCreator::GetHumanBodyMeshPath(bFemale)));
		Add(FSoftObjectPath(DLCreator::GetHumanHeadMeshPath(bFemale)));
		if (DLCreator::GetBrowsGroom().Name)
		{
			Add(FSoftObjectPath(DLCreator::GetGroomPath(DLCreator::GetBrowsGroom().Name, bFemale, false)));
			Add(FSoftObjectPath(DLCreator::GetGroomPath(DLCreator::GetBrowsGroom().Name, bFemale, true)));
		}
	}
	Add(S->IdleFemale.ToSoftObjectPath());
	Add(S->WalkFemale.ToSoftObjectPath());
	Add(S->IdleMale.ToSoftObjectPath());
	Add(S->WalkMale.ToSoftObjectPath());
	Add(G->Looks.ToSoftObjectPath());
	Add(G->Palettes.ToSoftObjectPath());
	Add(FSoftObjectPath(TownsfolkHairMaterial));
	Paths.RemoveAll([](const FSoftObjectPath& P) { return P.ResolveObject() != nullptr; });
	if (Paths.Num() == 0)
	{
		bCoreReady = true;
		return;
	}
	CoreHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
	if (!CoreHandle.IsValid())
	{
		bCoreReady = true;   // nothing could be requested: dress anyway, the appearance component loads what it needs
	}
}

void UDLTownsfolkSubsystem::GatherLookAssets(const FDLTownsfolkLook& Look, TArray<FSoftObjectPath>& Out) const
{
	const FDLAppearance& A = Look.Appearance;
	const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
	if (Styles.IsValidIndex(A.HairStyle) && Styles[A.HairStyle].IsMeshHair())
	{
		// creator_mesh_hair: a skinned mesh (its material and textures come with it)
		Out.AddUnique(FSoftObjectPath(DLCreator::GetMeshHairPath(Styles[A.HairStyle].Name, A.bFemale)));
	}
	else if (Styles.IsValidIndex(A.HairStyle) && Styles[A.HairStyle].Name)
	{
		Out.AddUnique(FSoftObjectPath(DLCreator::GetGroomPath(Styles[A.HairStyle].Name, A.bFemale, false)));
		Out.AddUnique(FSoftObjectPath(DLCreator::GetGroomPath(Styles[A.HairStyle].Name, A.bFemale, true)));
	}
	const TArray<DLCreator::FAccessory>& Acc = DLCreator::GetAccessories();
	for (int32 i = 0; i < Acc.Num() && i < 8; ++i)
	{
		if (A.Accessories & (1u << i))
		{
			for (const TCHAR* Piece : Acc[i].Pieces)
			{
				Out.AddUnique(FSoftObjectPath(DLCreator::GetAccessoryMeshPath(Piece)));
			}
		}
	}
}

bool UDLTownsfolkSubsystem::EnsureLoaded(const TArray<FSoftObjectPath>& Paths)
{
	bool bAll = true;
	for (const FSoftObjectPath& Path : Paths)
	{
		if (Path.ResolveObject())
		{
			continue;
		}
		if (const TSharedPtr<FStreamableHandle>* Handle = AssetHandles.Find(Path))
		{
			// Finished but still not in memory = the asset does not exist; the appearance component skips it quietly.
			bAll &= !Handle->IsValid() || (*Handle)->HasLoadCompleted() || (*Handle)->WasCanceled();
			continue;
		}
		AssetHandles.Add(Path, UAssetManager::GetStreamableManager().RequestAsyncLoad(Path, FStreamableDelegate()));
		bAll = false;
	}
	return bAll;
}

void UDLTownsfolkSubsystem::Dress(FPending& P)
{
	AActor* Actor = P.Actor.Get();
	USkeletalMeshComponent* Body = P.Body.Get();
	if (!Actor || !Body)
	{
		return;
	}
	UDLTownsfolkAppearanceComponent* Comp = NewObject<UDLTownsfolkAppearanceComponent>(Actor, NAME_None, RF_Transient);
	Comp->Setup(P.Key, P.Look, Body, P.bCrowd);
	Actor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();   // the actor has begun play, so this runs BeginPlay (applies the look)
	++NumDressedTotal;
	if (ADLTownsfolkGalleryActor* G = Cast<ADLTownsfolkGalleryActor>(Actor))
	{
		G->SetLabel(P.Label);
	}
}

void UDLTownsfolkSubsystem::RegisterDressed(UDLTownsfolkAppearanceComponent* Comp)
{
	Dressed.AddUnique(Comp);
	BudgetTimer = 0.f;   // give it its detail level on the next frame
}

void UDLTownsfolkSubsystem::UnregisterDressed(UDLTownsfolkAppearanceComponent* Comp)
{
	Dressed.RemoveSwap(Comp);
}

void UDLTownsfolkSubsystem::Tick(float DeltaTime)
{
	if (!IsVisualMachine())
	{
		return;
	}
	if (!bCoreReady && CoreHandle.IsValid() && (CoreHandle->HasLoadCompleted() || CoreHandle->WasCanceled()))
	{
		bCoreReady = true;
	}
	if (bCoreReady && Queue.Num() > 0)
	{
		int32 Budget = FMath::Max(1, UDLTownsfolkSettings::Get()->DressPerFrame);
		for (int32 i = 0; i < Queue.Num() && Budget > 0;)
		{
			FPending& P = Queue[i];
			if (!P.Actor.IsValid() || !P.Body.IsValid())
			{
				Queue.RemoveAt(i);
				continue;
			}
			if (!P.bRolled)
			{
				if (!RollLook(P.Key, P.Look))
				{
					Queue.RemoveAt(i);
					continue;
				}
				P.bRolled = true;
				GatherLookAssets(P.Look, P.Needs);
				--Budget;   // a roll costs about as much as a dress
			}
			if (!EnsureLoaded(P.Needs))
			{
				++i;
				continue;
			}
			Dress(P);
			Queue.RemoveAt(i);
			--Budget;
		}
	}
	BudgetTimer -= DeltaTime;
	if (BudgetTimer <= 0.f)
	{
		BudgetTimer = FMath::Max(0.05f, UDLTownsfolkSettings::Get()->DetailInterval_s);
		UpdateBudget();
	}
}

void UDLTownsfolkSubsystem::UpdateBudget()
{
	Dressed.RemoveAll([](const TWeakObjectPtr<UDLTownsfolkAppearanceComponent>& W) { return !W.IsValid(); });
	if (Dressed.Num() == 0)
	{
		return;
	}
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	APlayerController* PC = TownsfolkLocalPC(GetWorld());
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();

	struct FEntry { UDLTownsfolkAppearanceComponent* Comp; float DistM; };
	TArray<FEntry> Entries;
	Entries.Reserve(Dressed.Num());
	for (const TWeakObjectPtr<UDLTownsfolkAppearanceComponent>& W : Dressed)
	{
		UDLTownsfolkAppearanceComponent* C = W.Get();
		const AActor* Owner = C->GetOwner();
		if (Owner)
		{
			Entries.Add({ C, float(FVector::Dist(Cam, Owner->GetActorLocation())) / 100.f });
		}
	}
	Entries.Sort([](const FEntry& A, const FEntry& B) { return A.DistM < B.DistM; });

	NumGroomsShown = 0;
	NumFullGrooms = 0;
	const float SleepCVar = DLTownsfolkSubsystemPrivate::CVarTownsfolkSleepM.GetValueOnGameThread();
	const float SleepM = SleepCVar >= 0.f ? SleepCVar : S->SleepDistance_m;
	for (const FEntry& E : Entries)
	{
		// perf_p3: far townsfolk sleep (no ticks, culled); wake 10% closer so the edge does not flicker.
		const bool bWasAwake = E.Comp->IsAwake();
		const bool bAwake = !bBudgetEnabled || SleepM <= 0.f || E.DistM < (bWasAwake ? SleepM : SleepM * 0.9f);
		E.Comp->SetAwake(bAwake, SleepM > 0.f ? SleepM * 100.f : 0.f);
		if (!bAwake)
		{
			continue;   // asleep: culled and not ticking; keep its last detail, it gets a fresh one on waking
		}
		if (!bBudgetEnabled)
		{
			E.Comp->ApplyDetail(true, -1, true, true, true);
			continue;
		}
		bool bGroom = false;
		int32 LOD = S->FarGroomLOD;
		if (E.Comp->HasStrandHair() && E.DistM < S->GroomDistance_m && NumGroomsShown < S->MaxGrooms)
		{
			bGroom = true;
			++NumGroomsShown;
			if (E.DistM < S->FullGroomDistance_m && NumFullGrooms < S->MaxFullGrooms)
			{
				LOD = -1;
				++NumFullGrooms;
			}
		}
		const bool bShadows = S->ShadowDistance_m <= 0.f || E.DistM < S->ShadowDistance_m;
		const bool bMorphs = S->MorphDistance_m <= 0.f || E.DistM < S->MorphDistance_m;
		E.Comp->ApplyDetail(bGroom, LOD, E.DistM < S->BrowsDistance_m, bShadows, bMorphs);
	}
}

// ---------------------------------------------------------------------------------------------
// QA gallery
// ---------------------------------------------------------------------------------------------

void UDLTownsfolkSubsystem::ClearGallery()
{
	for (const TWeakObjectPtr<AActor>& W : Gallery)
	{
		if (AActor* A = W.Get()) { A->Destroy(); }
	}
	Gallery.Reset();
}

void UDLTownsfolkSubsystem::SpawnGallery(int32 Count, FName Profile, FName Region, int32 SeedOffset)
{
	ClearGallery();
	UWorld* World = GetWorld();
	APlayerController* PC = World ? TownsfolkLocalPC(World) : nullptr;
	if (Count <= 0 || !PC || !IsVisualMachine() || !LoadTables() || !BodiesExist())
	{
		UE_LOG(LogDLTownsfolk, Display, TEXT("%s"), *GetStatusText());
		return;
	}
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	TArray<FName> Profiles;
	if (!Profile.IsNone() && ProfilesTable->FindRow<FDLTownsfolkProfileRow>(Profile, TEXT("DLTownsfolk"), false))
	{
		Profiles.Add(Profile);
	}
	else
	{
		Profiles = ProfilesTable->GetRowNames();
		Profiles.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	}
	if (Region.IsNone()) { Region = TEXT("SA"); }
	const FDLTownsfolkRegionRow* RegionRow = RegionsTable ? RegionsTable->FindRow<FDLTownsfolkRegionRow>(Region, TEXT("DLTownsfolk"), false) : nullptr;

	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FRotator Yaw(0.f, ViewRot.Yaw, 0.f);
	const FVector Fwd = Yaw.Vector();
	const FVector Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	const int32 PerRow = FMath::Max(1, S->GalleryPerRow);
	for (int32 i = 0; i < Count; ++i)
	{
		const int32 Row = i / PerRow, Col = i % PerRow;
		FVector Loc = ViewLoc + Fwd * (350.f + Row * 260.f) + Right * ((Col - (PerRow - 1) * 0.5f) * S->GallerySpacing_cm);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Loc + FVector(0, 0, 500.f), Loc - FVector(0, 0, 3000.f), ECC_Visibility))
		{
			Loc = Hit.ImpactPoint;
		}
		ADLTownsfolkGalleryActor* Actor = World->SpawnActor<ADLTownsfolkGalleryActor>(Loc, FRotator(0.f, ViewRot.Yaw + 180.f, 0.f));
		if (!Actor)
		{
			continue;
		}
		Gallery.Add(Actor);
		const FName ProfileName = Profiles[i % Profiles.Num()];
		const FDLTownsfolkProfileRow* ProfileRow = ProfilesTable->FindRow<FDLTownsfolkProfileRow>(ProfileName, TEXT("DLTownsfolk"), false);
		FDLTownsfolkSpawnRow SpawnRow;
		SpawnRow.Profile = ProfileName;
		SpawnRow.Region = Region;
		FPending& P = Queue.AddDefaulted_GetRef();
		P.Actor = Actor;
		P.Body = Actor->GetBody();
		P.Key.SpawnRow = FName(*FString::Printf(TEXT("Gallery_%s"), *ProfileName.ToString()));
		P.Key.Region = Region;
		P.Key.Seed = DLTownsfolk::MakeSeed(TEXT("Gallery"), i + SeedOffset * 1000, S->GlobalSalt);
		DLTownsfolk::Roll(P.Key.Seed, SpawnRow, *ProfileRow, RegionRow, P.Look);
		P.bRolled = true;
		GatherLookAssets(P.Look, P.Needs);
		P.Label = FString::Printf(TEXT("#%d %s"), i, *TownsfolkDescribe(ProfileName, P.Look));
	}
	StartCorePreload();
	UE_LOG(LogDLTownsfolk, Display, TEXT("Townsfolk gallery: %d in %d rows, region %s, seed offset %d."), Gallery.Num(), (Count + PerRow - 1) / PerRow, *Region.ToString(), SeedOffset);
}

// ---------------------------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------------------------

namespace DLTownsfolkConsole
{
	static FAutoConsoleCommandWithWorldAndArgs StatsCmd(
		TEXT("DL.Townsfolk"),
		TEXT("Townsfolk creator looks: status, dressed count, strand hair budget."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UDLTownsfolkSubsystem* Sub = UDLTownsfolkSubsystem::Get(World))
			{
				UE_LOG(LogDLTownsfolk, Display, TEXT("%s"), *Sub->GetStatusText());
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs GalleryCmd(
		TEXT("DL.Townsfolk.Gallery"),
		TEXT("DL.Townsfolk.Gallery [Count=24] [Profile|All] [Region=SA] [SeedOffset=0]: a labelled line-up of rolled townsfolk in front of the camera. 0 clears."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLTownsfolkSubsystem* Sub = UDLTownsfolkSubsystem::Get(World);
			if (!Sub)
			{
				return;
			}
			const int32 Count = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 24;
			const FName Profile = Args.Num() > 1 && !Args[1].Equals(TEXT("All"), ESearchCase::IgnoreCase) ? FName(*Args[1]) : NAME_None;
			const FName Region = Args.Num() > 2 ? FName(*Args[2]) : NAME_None;
			const int32 Offset = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : 0;
			if (Count <= 0)
			{
				Sub->ClearGallery();
				return;
			}
			Sub->SpawnGallery(FMath::Min(Count, 64), Profile, Region, Offset);
		}));

	static FAutoConsoleCommandWithWorldAndArgs BudgetCmd(
		TEXT("DL.Townsfolk.Budget"),
		TEXT("DL.Townsfolk.Budget 0|1: switch the strand hair / shadow distance budget off (everything full detail) or on."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLTownsfolkSubsystem* Sub = UDLTownsfolkSubsystem::Get(World))
			{
				Sub->SetBudgetEnabled(Args.Num() == 0 || Args[0] != TEXT("0"));
			}
		}));
}
