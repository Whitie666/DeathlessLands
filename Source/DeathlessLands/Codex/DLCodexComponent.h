// DeathlessLands - lore codex (the Chronicle): settings + the minimal PlayerState component (lore/README.md "Import" step 3).
// R5 completion, group 8.
//
// Server-authoritative. Keeps the set of unlocked DT_Codex page rows (<EntryId>_P<n>), replicated to the owner only.
// Systems report events through UDLCodexComponent::Report(AnyActorOfThePlayer, Type, Target, Count); every page whose
// UnlockType/UnlockTarget matches (a trailing * on the target is a prefix match) unlocks once its UnlockCount is reached.
// Scope=Server pages unlock for every player on the server. Account scope is kept on the server in a SaveGame slot per
// player id (DLCodex_<id>), so permadeath does not take it. Scope=Server pages are also kept in the slot DLCodex__Server and
// merged into every player's codex on load (late joiners, reconnects, server restarts). Always pages unlock at once.
// Events that match no DT_Codex row are ignored (no progress key, no save); progress-only saves are throttled (15 s).
// Hooked so far: Kill (UDLQuestEvents::ReportKill) and Discover (UDLExplorationComponent::DiscoverLocation). Console (server):
// DL.Codex.Unlock <PageOrEntryId|*>, DL.Codex.Event <Type> <Target> [Count], DL.Codex.List.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "Engine/DeveloperSettings.h"
#include "GameFramework/SaveGame.h"
#include "Codex/DLCodexTypes.h"
#include "DLCodexComponent.generated.h"

class UDataTable;

/** Project Settings > Game > DeathlessLands Codex. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Codex"))
class DEATHLESSLANDS_API UDLCodexSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLCodexSettings* Get() { return GetDefault<UDLCodexSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLCodexRow"))
	TSoftObjectPtr<UDataTable> CodexTable;        // DT_Codex (FDLCodexRow)

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLCodexFallenLineRow"))
	TSoftObjectPtr<UDataTable> FallenLinesTable;  // DT_CodexFallenLines (FDLCodexFallenLineRow)

	/** Keep Account-scope pages in a server SaveGame slot per player id. */
	UPROPERTY(Config, EditAnywhere, Category = "Codex")
	bool bSaveAccountPages = true;
};

UCLASS()
class DEATHLESSLANDS_API UDLCodexSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<FName> Pages;
	UPROPERTY() TMap<FString, int32> Progress;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLCodexPageUnlocked, FName, PageRow);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLCodexComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLCodexComponent();

	/** The codex of the player that owns Actor (pawn, controller or player state). */
	UFUNCTION(BlueprintPure, Category = "DeathlessLands|Codex")
	static UDLCodexComponent* FindFor(const AActor* Actor);

	/** Server: report an event for the player that owns Actor. Safe to call from anywhere (no-op on clients / no codex). */
	static void Report(const AActor* Actor, EDLCodexUnlock Type, const FString& Target, int32 Count = 1);

	/** Server: one event for this player. */
	void NotifyEvent(EDLCodexUnlock Type, const FString& Target, int32 Count = 1);

	/** Server: unlock one page row; bServerWide also unlocks it for everyone. Returns true when it was new here. */
	bool UnlockPage(FName PageRow);

	/** Server: write the account save now if anything changed. */
	void FlushSave() { if (bSaveDirty) { SaveAccount(); } }

	UFUNCTION(BlueprintPure, Category = "DeathlessLands|Codex")
	bool IsPageUnlocked(FName PageRow) const { return Unlocked.Contains(PageRow); }

	UFUNCTION(BlueprintPure, Category = "DeathlessLands|Codex")
	const TArray<FName>& GetUnlockedPages() const { return Unlocked; }

	/** Fires on the owning client (and on a listen host) for each newly unlocked page: toast "Chronicle updated: <Title>". */
	UPROPERTY(BlueprintAssignable, Category = "DeathlessLands|Codex")
	FDLCodexPageUnlocked OnPageUnlocked;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void OnRep_Unlocked();

	void LoadAccount();
	void SaveAccount();
	void ScheduleSave();
	FString SlotName() const;
	static bool TargetMatches(const FString& Pattern, const FString& Target);

	UPROPERTY(ReplicatedUsing = OnRep_Unlocked)
	TArray<FName> Unlocked;

	TSet<FName> SeenOnClient;
	TMap<FString, int32> Progress;   // "<Type>:<Target>" -> count, server only
	FTimerHandle LoadTimer;
	FTimerHandle SaveTimer;          // throttles progress-only saves (kill / discover counters)
	bool bLoaded = false;
	bool bSaveDirty = false;
};
