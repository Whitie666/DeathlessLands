// Add to every quest giver / talk target / town board actor. NPCId = row in DT_AllNPCs (NPC_WardenHale, NPC_BountyBoard ...).
// Interaction: call UDLDialogueComponent::RequestTalk(NPCActor) from your interact key handler.
// Markers: the WBP_QuestMarker widget asks GetMarkerStateForLocalHero() (UMG spec §7a).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLQuestNPCComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnNPCBark, const FText&, Line);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLQuestNPCComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLQuestNPCComponent();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest NPC") FName NPCId;
	/** Boards and props have no ambient chat and no speech bubbles. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest NPC") bool bIsBoard = false;
	/** Client: play an ambient bark when the local hero comes this close (0 = never). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest NPC") float BarkRange_m = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest NPC") float BarkCooldownSeconds = 45.f;

	UFUNCTION(BlueprintPure, Category = "Quest NPC") FText GetDisplayName() const;

	/** Client: which marker to show over this NPC for the local player (turn-in > campaign > red > black > side > board > in progress). */
	UFUNCTION(BlueprintPure, Category = "Quest NPC") FDLNPCMarkerState GetMarkerStateForLocalHero() const;

	/** Client: a random ambient (or quest Progress) bark for the speech bubble. */
	UFUNCTION(BlueprintCallable, Category = "Quest NPC") FText PickBark() const;

	/** Client: bind your speech bubble widget. */
	UPROPERTY(BlueprintAssignable, Category = "Quest NPC") FDLOnNPCBark OnBark;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	double NextBarkTime = 0.0;
	bool bLocalHeroWasNear = false;
};
