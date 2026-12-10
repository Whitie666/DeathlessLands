// A quest place or prop in the level: Reach / Climb / Glide target, Interact prop, Break camp, Escort end.
// Id matches the objective Target or Location (Prop_SunkenBell, Route_TibbsRace, LS_SC_Overlook ...).
// Props: call ReportInteract from your interaction system. Places without a table position need one of these.
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "DLQuestPOIComponent.generated.h"

class APlayerState;

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLQuestPOIComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UDLQuestPOIComponent();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest POI") FName Id;
	/** How close counts as "reached". 0 = use the DT_QuestPOIs radius or 15 m. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest POI") float Radius_m = 0.f;
	/** Interact props: only show the hand marker / allow use while someone has a matching objective. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest POI") bool bOnlyWhileQuestActive = true;
	/** Interact props that get used up for the hero (collect the bell rope once). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest POI") FName ObjectiveType = TEXT("Interact");

	/** Server: a hero used this prop. Credits Interact (or ObjectiveType) with Target == Id. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest POI")
	void ReportInteract(APlayerState* Hero, int32 Count = 1);

	/** Client: does the local hero have an objective on this prop right now (hand marker)? */
	UFUNCTION(BlueprintPure, Category = "Quest POI") bool IsObjectiveForLocalHero() const;

	float GetRadius_cm() const;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
};
