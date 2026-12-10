// Server-only world save for these systems: environment (time of day, weather, snow) + story states.
// Small and separate from character saves. Loads before GameState components BeginPlay, saves every
// AutoSaveIntervalSeconds, immediately on a story state change, and on shutdown.
// If the project already has a world save, call ExportSave/ImportSave on the two components from there instead
// and remove this subsystem.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/WorldSubsystem.h"
#include "CoreSystems/DLCoreTypes.h"
#include "DLServerWorldSaveSubsystem.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLServerWorldSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY() bool bHasEnvironment = false;
	UPROPERTY() FDLEnvironmentSaveData Environment;
	UPROPERTY() TArray<FDLStoryStateRecord> StoryStates;
};

UCLASS()
class DEATHLESSLANDS_API UDLServerWorldSaveSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLServerWorldSaveSubsystem* Get(const UObject* WorldContext);

	/** nullptr if there was no save (fresh server) or on clients. */
	const FDLEnvironmentSaveData* GetLoadedEnvironment() const;
	const TArray<FDLStoryStateRecord>* GetLoadedStoryStates() const;

	/** Save soon (coalesced to at most once per second). */
	void RequestSave();
	/** Save now, synchronously (shutdown). */
	void SaveNow(bool bAsync);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
	}

private:
	bool IsServerWorld() const;
	void LoadIfNeeded();
	void OnAutoSave();

	UPROPERTY(Transient) TObjectPtr<UDLServerWorldSave> Loaded;
	bool bTriedLoad = false;
	bool bSaving = false;
	FTimerHandle AutoSaveTimer;
	FTimerHandle PendingSaveTimer;
};
