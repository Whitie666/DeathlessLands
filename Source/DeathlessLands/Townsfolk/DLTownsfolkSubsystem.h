// Townsfolk looks at runtime.
//  Server:  MakeKeyForSpawn() turns a world-spawn row into a replicated FDLTownsfolkKey (or says "keep the old body").
//  Clients and listen hosts: Enqueue() queues an NPC/agent; once the creator assets and gear tables are streamed in,
//  a few per frame are dressed (roll -> UDLTownsfolkAppearanceComponent). A distance budget then decides which
//  townsfolk get strand hair (and at which groom LOD), eyebrows, shadows and morphs.
// Console: DL.Townsfolk (stats), DL.Townsfolk.Gallery [Count] [Profile] [Region] [SeedOffset] (line-up for screenshots,
// 0 clears), DL.Townsfolk.Budget 0|1.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/StreamableManager.h"
#include "Townsfolk/DLTownsfolkTypes.h"
#include "DLTownsfolkSubsystem.generated.h"

class UDataTable;
class USkeletalMeshComponent;
class UDLTownsfolkAppearanceComponent;

UCLASS()
class DEATHLESSLANDS_API UDLTownsfolkSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLTownsfolkSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/**
	 * Server. RowKey = the DT_WorldSpawns row key (also tried: Id, Id__Region). Slot = crowd agent index (0 for NPCs).
	 * False = no creator look for this spawn (disabled, no row, creator bodies or clothes not imported): keep the Body mesh.
	 */
	bool MakeKeyForSpawn(FName RowKey, FName Id, FName RegionCode, bool bCrowd, int32 Slot, FDLTownsfolkKey& OutKey);

	/** Server. True when creator looks can be made at all (enabled, tables imported, creator bodies in the build). */
	bool CanMakeLooks();

	/** Rendering machines. False = cannot dress here (dedicated server, tables or rows missing): keep the Body mesh. */
	bool Enqueue(AActor* Actor, USkeletalMeshComponent* Body, const FDLTownsfolkKey& Key, bool bCrowd);

	/** Rolls a key's look. Needs the tables (loaded on first use). */
	bool RollLook(const FDLTownsfolkKey& Key, FDLTownsfolkLook& Out);

	/** Why townsfolk use or do not use creator looks on this machine (for logs and DL.Townsfolk). */
	FString GetStatusText();

	void RegisterDressed(UDLTownsfolkAppearanceComponent* Comp);
	void UnregisterDressed(UDLTownsfolkAppearanceComponent* Comp);

	// QA
	void SpawnGallery(int32 Count, FName Profile, FName Region, int32 SeedOffset);
	void ClearGallery();
	void SetBudgetEnabled(bool bOn) { bBudgetEnabled = bOn; }

private:
	struct FPending
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<USkeletalMeshComponent> Body;
		FDLTownsfolkKey Key;
		bool bCrowd = false;
		bool bRolled = false;
		FString Label;                   // gallery only: text above the head
		FDLTownsfolkLook Look;
		TArray<FSoftObjectPath> Needs;   // grooms this look needs in memory before dressing
	};

	bool IsVisualMachine() const;
	bool LoadTables();
	/** Creator bodies and heads exist (package on disk / in the pak; no asset-registry wait). Cached. */
	bool BodiesExist();
	/** With bRequireClothes: DT_GearLooks has real Common cloth/leather Chest and Legs models for both sexes. Cached. */
	bool ClothesExist();
	void StartCorePreload();
	void GatherLookAssets(const FDLTownsfolkLook& Look, TArray<FSoftObjectPath>& Out) const;
	bool EnsureLoaded(const TArray<FSoftObjectPath>& Paths);
	void Dress(FPending& P);
	void UpdateBudget();

	UPROPERTY(Transient) TObjectPtr<UDataTable> SpawnsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ProfilesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionsTable;
	TArray<TWeakObjectPtr<UDLTownsfolkAppearanceComponent>> Dressed;
	TArray<TWeakObjectPtr<AActor>> Gallery;

	TArray<FPending> Queue;
	TSharedPtr<FStreamableHandle> CoreHandle;
	TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> AssetHandles;   // grooms per style, kept for the world's lifetime
	bool bTablesTried = false;
	bool bTablesOk = false;
	int32 BodiesState = -1;          // -1 unknown, 0 no, 1 yes
	int32 ClothesState = -1;
	FString Reason;
	bool bCoreReady = false;
	bool bBudgetEnabled = true;
	float BudgetTimer = 0.f;
	int32 NumDressedTotal = 0;
	int32 NumGroomsShown = 0;
	int32 NumFullGrooms = 0;
};
