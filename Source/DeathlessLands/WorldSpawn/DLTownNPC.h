// A quest giver / vendor / board from a world spawn point (Kind:NPC). Spawned by UDLWorldSpawnSubsystem on the server.
// Capsule + skeletal mesh (Body column, anim class from UDLWorldSpawnSettings::AnimRules) + UDLQuestNPCComponent
// with NPCId = the spawn Id, so the quest pack's markers, barks and dialogue work on it.
// Not a pawn and has no ability system: the enemy director only ever targets player pawns, so enemies never pick it.
// Stands still; the Day/Night routine columns are display text only.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/SoftObjectPtr.h"
#include "Engine/StreamableManager.h"
#include "Townsfolk/DLTownsfolkTypes.h"
#include "DLTownNPC.generated.h"

class UCapsuleComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UStaticMeshComponent;
class UDLQuestNPCComponent;
class UAnimSequenceBase;

UCLASS(NotPlaceable)
class DEATHLESSLANDS_API ADLTownNPC : public AActor
{
	GENERATED_BODY()

public:
	ADLTownNPC();

	/** Server, between SpawnActorDeferred and FinishSpawning. */
	void InitFromSpawn(FName InNPCId, const FSoftObjectPath& InBody, bool bInIsBoard, const FString& InLabel, const FString& InServices);
	/** Server, before FinishSpawning: dress this NPC from the character creator + gear pack (Townsfolk). An invalid key keeps the Body mesh. */
	void SetTownsfolk(const FDLTownsfolkKey& InKey) { Townsfolk = InKey; }
	UFUNCTION(BlueprintPure, Category = "Town NPC") bool IsTownsfolk() const { return Townsfolk.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Town NPC") FName GetNPCId() const { return NPCId; }
	UFUNCTION(BlueprintPure, Category = "Town NPC") bool IsBoard() const { return bIsBoard; }
	/** Label column ("Warden Hale"): use the quest pack's GetDisplayName() first, this is the fallback. */
	UFUNCTION(BlueprintPure, Category = "Town NPC") FString GetSpawnLabel() const { return SpawnLabel; }
	UFUNCTION(BlueprintPure, Category = "Town NPC") FString GetServices() const { return Services; }
	UFUNCTION(BlueprintPure, Category = "Town NPC") UDLQuestNPCComponent* GetQuestNPC() const { return QuestNPC; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_NPCId();
	UFUNCTION() void OnRep_Body();
	UFUNCTION() void OnRep_Townsfolk();

private:
	/** Copies NPCId / bIsBoard into the quest component (and registers it again when it has already begun play). */
	void ApplyNPCId();
	void StartBodyLoad();
	void OnBodyLoaded();

	UPROPERTY(VisibleAnywhere, Category = "Town NPC") TObjectPtr<UCapsuleComponent> Capsule;
	UPROPERTY(VisibleAnywhere, Category = "Town NPC") TObjectPtr<USkeletalMeshComponent> Mesh;
	/** Quest boards only (UDLWorldSpawnSettings::BoardMesh). */
	UPROPERTY(VisibleAnywhere, Category = "Town NPC") TObjectPtr<UStaticMeshComponent> PropMesh;
	UPROPERTY(VisibleAnywhere, Category = "Town NPC") TObjectPtr<UDLQuestNPCComponent> QuestNPC;

	UPROPERTY(ReplicatedUsing = OnRep_NPCId) FName NPCId;
	UPROPERTY(ReplicatedUsing = OnRep_NPCId) bool bIsBoard = false;
	UPROPERTY(ReplicatedUsing = OnRep_Body) TSoftObjectPtr<USkeletalMesh> Body;
	UPROPERTY(Replicated) FString SpawnLabel;
	UPROPERTY(Replicated) FString Services;
	/** Creator look seed (sex, sliders, face, hair, gear all derive from it on each client). */
	UPROPERTY(ReplicatedUsing = OnRep_Townsfolk) FDLTownsfolkKey Townsfolk;

	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> IdleClip;
	TSharedPtr<FStreamableHandle> BodyHandle;
	bool bBodyRequested = false;
};
