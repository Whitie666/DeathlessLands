// DeathlessLands - skill VFX. Every skill visual goes through a "slot": <Category>.<element>
// (Projectile.fire, Impact.frost, Area.storm, Beam.shadow, Cast.holy, Trail.phys, Aura.nature, Status.Burn).
// Slots point at Niagara OR Cascade systems from the project's VFX packs (DT_VFXSlots, auto-filled by
// ue_python/scan_vfx_packs.py). A skill can override any slot in DT_SkillVFXOverrides.
// Element-changing cards swap the element part, so a Fire card really makes the spell look like fire.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayCueNotify_Static.h"
#include "DLSkillCueLibrary.generated.h"

class UFXSystemAsset;
class UFXSystemComponent;

UCLASS()
class DEATHLESSLANDS_API UDLSkillCueLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Asset for a skill + category + element (override > slot > fallback slot > *.phys). Null = no VFX. */
	UFUNCTION(BlueprintPure, Category = "Skill VFX", meta = (WorldContext = "WorldContext"))
	static UFXSystemAsset* ResolveVFX(const UObject* WorldContext, FName Skill, FName Category, FName Element, float& OutScale);

	UFUNCTION(BlueprintCallable, Category = "Skill VFX", meta = (WorldContext = "WorldContext"))
	static UFXSystemComponent* SpawnSlotAtLocation(const UObject* WorldContext, FName Skill, FName Category, FName Element,
		FVector Location, FRotator Rotation, float Scale = 1.f);

	UFUNCTION(BlueprintCallable, Category = "Skill VFX", meta = (WorldContext = "WorldContext"))
	static UFXSystemComponent* SpawnSlotAttached(const UObject* WorldContext, FName Skill, FName Category, FName Element,
		USceneComponent* AttachTo, float Scale = 1.f);

	/** "Element.Fire" in a container -> "fire". */
	static FName ElementFromTags(const FGameplayTagContainer& Tags);
};

/**
 * One static cue notify class for all skills. Make five BP children (GC_Skill_Cast / _Impact / _Area / _Beam / _Trail),
 * set their GameplayCueTag to GameplayCue.Skill.Cast / .Impact / .Area / .Beam / .Trail (dl_vfx_build.py does it). No per-skill cue assets needed.
 */
UCLASS(Blueprintable)
class DEATHLESSLANDS_API UDLGameplayCueNotify_Skill : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;
};
