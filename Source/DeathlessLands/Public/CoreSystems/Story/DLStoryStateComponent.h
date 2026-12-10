// Server story states (SERVER_STORY_STATES.md): one server, one history.
// The first party/alliance to finish a story quest, or to make a story choice, changes the world for everyone, forever.
// Add ONE to the GameState. Replicates the list of set states (tiny: 25 rows, changes a few times per server lifetime).
//
// (The spec named this UDLStoryStateSubsystem. World subsystems do not replicate, so it lives on the GameState;
//  UDLStoryStateComponent::Get(WorldContext) is the one-liner accessor.)
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "DLStoryStateComponent.generated.h"

class UDataTable;
class APlayerState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnStoryStateChanged, FName, State, bool, bIsSet, bool, bInitial);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLStoryStateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLStoryStateComponent();

	UFUNCTION(BlueprintPure, Category = "Story", meta = (WorldContext = "WorldContext"))
	static UDLStoryStateComponent* Get(const UObject* WorldContext);

	// ---------------- Queries (server + client) ----------------

	UFUNCTION(BlueprintPure, Category = "Story") bool IsStateSet(FName State) const { return SetLookup.Contains(State); }
	/** 0 if not set. Real UTC seconds when it flipped (Grey Kingdom colour return blends over time from this). */
	UFUNCTION(BlueprintPure, Category = "Story") int64 GetStateSetUnixTime(FName State) const;
	/** For a "World Chronicle" UI. */
	UFUNCTION(BlueprintPure, Category = "Story") TArray<FDLStoryStateRecord> GetRecords() const { return Records; }
	/** Has this quest's choice been decided on the server? Returns the option that stands. */
	UFUNCTION(BlueprintPure, Category = "Story") bool GetDecidedChoice(FName QuestId, FString& OutOption, FName& OutState) const;
	UFUNCTION(BlueprintPure, Category = "Story") bool IsKnownState(FName State) const;

	// ---------------- Server: called by the quest system ----------------

	/** A party/alliance finished QuestId. Flips every QuestComplete row with that TriggerQuest (only the first time). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Story")
	void NotifyQuestCompleted(FName QuestId, APlayerState* CompletedBy);

	/**
	 * A party picked WantedOption in QuestId's choice. If the server already decided this quest, the earlier option stands.
	 * Returns the option that now applies; the quest should complete on that outcome and play its dialogue variant.
	 * bOutWasAlreadyDecided tells the quest UI to show "the world has already chosen" text.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Story")
	FString ResolveChoice(FName QuestId, const FString& WantedOption, APlayerState* ChosenBy, bool& bOutWasAlreadyDecided);

	/** Admin only (console DL.StoryState). Not reachable from gameplay: states are permanent. */
	void AdminSetState(FName State, bool bSet);

	// ---------------- Save (server) ----------------

	void ExportSave(TArray<FDLStoryStateRecord>& Out) const { Out = Records; }
	void ImportSave(const TArray<FDLStoryStateRecord>& In);

	/** Server + clients. bInitial = applied at load/join (snap, no cinematic); false = it just happened (play the moment). */
	UPROPERTY(BlueprintAssignable, Category = "Story") FDLOnStoryStateChanged OnStoryStateChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_Records(const TArray<FDLStoryStateRecord>& OldRecords);

private:
	void LoadTable();
	void SetStateInternal(FName State, bool bSet, const FString& By, bool bInitial);
	void RebuildLookup();
	static FString NameOf(const APlayerState* PS);

	UPROPERTY(ReplicatedUsing = OnRep_Records) TArray<FDLStoryStateRecord> Records;

	UPROPERTY(Transient) TObjectPtr<UDataTable> StatesTable;

	TSet<FName> SetLookup;
	bool bReceivedInitialRep = false;
};
