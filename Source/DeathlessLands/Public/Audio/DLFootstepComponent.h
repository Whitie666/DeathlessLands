// Footsteps + armour foley for heroes, mounts and enemies.
// Driven by UDLAnimNotify_Footstep in the locomotion animations (one notify per foot contact).
// Picks Foot.<Surface>.<Kind> from the physical material under the foot, swaps to Snow when the region has snow
// cover, adds a wet splash layer when the ground is wet, and an armour layer (Foley.<ArmorClass>.Move) on runs.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/DLAudioTypes.h"
#include "DLFootstepComponent.generated.h"

UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLFootstepComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLFootstepComponent();

	/** Called by the anim notify. FootBone = foot_l / foot_r / hand_l ... */
	UFUNCTION(BlueprintCallable, Category = "Footsteps")
	void OnFootContact(FName FootBone, EDLFootstepKind Kind, float VolumeMult = 1.f);

	/** Set by the equipment code when chest armour changes: Cloth, Leather, Mail, Plate or None. */
	UFUNCTION(BlueprintCallable, Category = "Footsteps")
	void SetArmorFoley(FName ArmorClass) { ArmorFoley = ArmorClass; }

	/** Slot prefix. "Foot" for humans; enemies/mounts can use "Foot.Beast", "Foot.Giant", "Foot.Hoof" (falls back to Foot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Footsteps") FName SlotPrefix = TEXT("Foot");
	/** Body size: scales volume (giants 1.6, critters 0.4). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Footsteps") float Loudness = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Footsteps") FName ArmorFoley = NAME_None;

protected:
	virtual void BeginPlay() override;

private:
	FName ResolveSurface(const FVector& FootLoc, bool& bOutTakesSnow, bool& bOutTakesWet) const;
	bool IsLocallyRelevant(const FVector& Loc) const;
	bool bServerOnly = false;
};
