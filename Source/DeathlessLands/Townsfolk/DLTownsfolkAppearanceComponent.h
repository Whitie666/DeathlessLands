// The character creator's appearance component, as a townsfolk: same body, head, sliders, face sculpt, strand hair
// and accessories as a hero (it IS UDLAppearanceComponent), but
//  - not replicated: every machine rolls the same look from the replicated FDLTownsfolkKey;
//  - no jiggle springs (no tick);
//  - its own light anim instance (idle/walk by velocity) instead of the hero's;
//  - wears random gear through a UDLGearVisualComponent it creates;
//  - strand hair, shadows and morphs are switched by distance from UDLTownsfolkSubsystem's budget.
// Created only on machines that render (never on a dedicated server), by UDLTownsfolkSubsystem.
#pragma once

#include "CoreMinimal.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "Townsfolk/DLTownsfolkTypes.h"
#include "DLTownsfolkAppearanceComponent.generated.h"

class UDLGearVisualComponent;

UCLASS(NotBlueprintable, ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLTownsfolkAppearanceComponent : public UDLAppearanceComponent
{
	GENERATED_BODY()

public:
	UDLTownsfolkAppearanceComponent();

	/** Before RegisterComponent: the look applied in BeginPlay. */
	void Setup(const FDLTownsfolkKey& InKey, const FDLTownsfolkLook& InLook, USkeletalMeshComponent* Body, bool bInCrowd);

	const FDLTownsfolkKey& GetKey() const { return Key; }
	const FDLTownsfolkLook& GetLook() const { return Look; }
	UDLGearVisualComponent* GetGear() const { return Gear; }
	bool IsCrowd() const { return bCrowd; }
	bool HasStrandHair() const { return HairGroom != nullptr; }

	/**
	 * Detail budget, applied only when something changed.
	 * bGroom: strand hair visible; GroomLOD: -1 automatic, otherwise forced (clamped to the groom's LODs).
	 */
	void ApplyDetail(bool bGroom, int32 GroomLOD, bool bBrows, bool bShadows, bool bMorphs);

	/**
	 * perf_p3: far townsfolk sleep. Asleep = skeletal mesh, groom and gear ticks off. DrawDistance_cm (> 0) becomes the
	 * max draw distance of every primitive on the owner (re-applied on each wake, so gear made later gets it too).
	 * Works with the gear's own SetVisibility/SetHiddenInGame and with ADLTown hiding residents (no visibility flag is
	 * touched here). Returns true when the state changed.
	 */
	bool SetAwake(bool bAwake, float DrawDistance_cm);
	bool IsAwake() const { return LastAwake != 0; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetupAnimation();

	FDLTownsfolkKey Key;
	FDLTownsfolkLook Look;
	bool bCrowd = false;

	UPROPERTY(Transient) TObjectPtr<UDLGearVisualComponent> Gear;

	int8 LastGroom = -1;
	int32 LastGroomLOD = -99;
	int8 LastBrows = -1;
	int8 LastShadows = -1;
	int8 LastMorphs = -1;
	int8 LastAwake = -1;
};
