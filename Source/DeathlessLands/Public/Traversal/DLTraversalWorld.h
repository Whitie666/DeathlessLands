// DeathlessLands - world pieces for traversal: updrafts (DT_Updrafts UD_*), glider launch spots (LS_*),
// rule volumes (no glide / no mount / soft landing) and the per-world registry that answers "what applies here?".
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Volume.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLTraversalWorld.generated.h"

class UNiagaraComponent;
class UBillboardComponent;

/** One updraft column. Placed by ue_python/place_updrafts.py from world/datatables/DT_Updrafts.json. */
UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLUpdraftActor : public AActor
{
	GENERATED_BODY()
public:
	ADLUpdraftActor();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft") FName UpdraftId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft") FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft", meta = (ClampMin = "1")) float Radius_m = 20.f;
	/** Lift stops at actor Z + this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft", meta = (ClampMin = "5")) float LiftTopAboveGround_m = 100.f;
	/** Always, Day, Night, Storm, Wind>0.5 (DT_Updrafts.Schedule). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft") FName Schedule = TEXT("Always");
	/** Lift multiplier for this column (the Sky Tear can be stronger). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft") float LiftMult = 1.f;
	/** Damage % max HP per second inside (Caldera ash 1%/s). Applied by your hazard code; read it here. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Updraft") float HazardPctPerSec = 0.f;

	UFUNCTION(BlueprintPure, Category = "Updraft") bool IsActive() const { return bActive; }
	float GetTopZ() const { return GetActorLocation().Z + LiftTopAboveGround_m * 100.f; }

	/** Server: called by the subsystem when the schedule flips. */
	void SetActive(bool bNewActive);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Active();
	UFUNCTION(BlueprintImplementableEvent, Category = "Updraft") void OnActiveChanged(bool bNowActive);

	UPROPERTY(VisibleAnywhere, Category = "Updraft") TObjectPtr<USceneComponent> Root;
	/** Optional dust / leaves / heat shimmer column. Scale it in BP; it is paused when inactive. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Updraft") TObjectPtr<UNiagaraComponent> ColumnFX;
	UPROPERTY(ReplicatedUsing = OnRep_Active) bool bActive = true;
};

/** A launch point for Leap of Faith (glide off every climb point). Placed from DT_Updrafts LS_* rows. */
UCLASS()
class DEATHLESSLANDS_API ADLGliderLaunchSpot : public AActor
{
	GENERATED_BODY()
public:
	ADLGliderLaunchSpot();
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Launch") FName LaunchSpotId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Launch") float Radius_m = 15.f;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
#if WITH_EDITORONLY_DATA
	UPROPERTY() TObjectPtr<UBillboardComponent> Sprite;
#endif
};

/** Box/brush volume with traversal rules. Dungeon and raid maps can instead call UDLTraversalSubsystem::SetMapRules. */
UCLASS()
class DEATHLESSLANDS_API ADLTraversalRulesVolume : public AVolume
{
	GENERATED_BODY()
public:
	ADLTraversalRulesVolume();
	/** Town interiors, the Ashen Veil, duel arenas... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bNoGlide = false;
	/** Dungeons, interiors, raid areas. Entering it dismounts (mount goes to Pet, or Stowed if bStowPets). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bNoMount = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bStowPets = false;
	/** Hay, awnings, nets, snow banks, webs, deep moss: no fall damage up to 30 m. Actors/components tagged Landing.Soft work too. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bSoftLanding = false;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};

USTRUCT(BlueprintType) struct FDLTraversalRulesAt
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) bool bNoGlide = false;
	UPROPERTY(BlueprintReadOnly) bool bNoMount = false;
	UPROPERTY(BlueprintReadOnly) bool bStowPets = false;
	UPROPERTY(BlueprintReadOnly) bool bSoftLanding = false;
};

UCLASS()
class DEATHLESSLANDS_API UDLTraversalSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UDLTraversalSubsystem* Get(const UObject* WorldContext);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Map-wide rules (dungeon / raid / duel arena game modes). */
	UFUNCTION(BlueprintCallable, Category = "Traversal") void SetMapRules(bool bAllowGlide, bool bAllowMount);
	UFUNCTION(BlueprintPure, Category = "Traversal") FDLTraversalRulesAt GetRulesAt(const FVector& Location) const;

	/** Lift in cm/s at Location (0 outside active columns) and the column top. Cheap: ~20 columns, 2D distance check. */
	float GetUpdraftLift(const FVector& Location, float& OutTopZ) const;
	FName FindLaunchSpot(const FVector& Location) const;

	void Register(ADLUpdraftActor* A) { Updrafts.AddUnique(A); }
	void Unregister(ADLUpdraftActor* A) { Updrafts.Remove(A); }
	void Register(ADLGliderLaunchSpot* A) { LaunchSpots.AddUnique(A); }
	void Unregister(ADLGliderLaunchSpot* A) { LaunchSpots.Remove(A); }
	void Register(ADLTraversalRulesVolume* A) { RuleVolumes.AddUnique(A); }
	void Unregister(ADLTraversalRulesVolume* A) { RuleVolumes.Remove(A); }

protected:
	void RefreshSchedules();
	bool EvaluateSchedule(const ADLUpdraftActor& A) const;

	TArray<TWeakObjectPtr<ADLUpdraftActor>> Updrafts;
	TArray<TWeakObjectPtr<ADLGliderLaunchSpot>> LaunchSpots;
	TArray<TWeakObjectPtr<ADLTraversalRulesVolume>> RuleVolumes;
	bool bMapAllowsGlide = true;
	bool bMapAllowsMount = true;
	FTimerHandle ScheduleTimer;
};
