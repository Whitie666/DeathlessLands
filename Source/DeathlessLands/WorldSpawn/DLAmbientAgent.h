// One ambient townsfolk or animal (Kind:Crowd / Kind:Wildlife). Cheap on purpose:
//  - plain replicated actor, no pawn, no controller, no movement component, no collision, no ability system, no combat;
//  - the server picks a random point inside the area radius every few seconds (navmesh path, or a ground trace where
//    there is no navmesh, flat at the point height on water) and replicates the whole leg ONCE (points, start time,
//    speed); every machine then slides the actor along it locally, so a walk costs one small update;
//  - body and animation load asynchronously and never on a dedicated server.
// Head count, schedules and the spawn/despawn distance live in UDLWorldSpawnSubsystem (areas).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/NetSerialization.h"
#include "Engine/StreamableManager.h"
#include "UObject/SoftObjectPtr.h"
#include "Townsfolk/DLTownsfolkTypes.h"
#include "DLAmbientAgent.generated.h"

class USceneComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimSequenceBase;
class UDLWorldSpawnSubsystem;

/** One wander leg: walk Points[0] -> ... -> Points[N-1] at Speed, starting at server time StartTime. */
USTRUCT()
struct DEATHLESSLANDS_API FDLAmbientMove
{
	GENERATED_BODY()

	UPROPERTY() TArray<FVector_NetQuantize10> Points;
	UPROPERTY() double StartTime = 0.0;
	UPROPERTY() float Speed = 0.f;
};

UCLASS(NotPlaceable)
class DEATHLESSLANDS_API ADLAmbientAgent : public AActor
{
	GENERATED_BODY()

public:
	ADLAmbientAgent();

	/** Server, between SpawnActorDeferred and FinishSpawning. */
	void InitAgent(UDLWorldSpawnSubsystem* InSubsystem, int32 InAreaIndex, FName InAreaId, const FVector& InHome, float InRadius_cm,
		const FSoftObjectPath& InBody, bool bInWater, bool bInTownFolk);

	/** Server, before FinishSpawning: dress this crowd agent from the character creator + gear pack. Invalid key keeps the Body mesh. */
	void SetTownsfolk(const FDLTownsfolkKey& InKey) { Townsfolk = InKey; }

	int32 GetAreaIndex() const { return AreaIndex; }
	/** The spawn row this agent belongs to (AMB_Labourer@D_NorthWard, WL_HM_Deer). */
	UFUNCTION(BlueprintPure, Category = "Ambient") FName GetAreaId() const { return AreaId; }
	UFUNCTION(BlueprintPure, Category = "Ambient") bool IsWalking() const { return bWalking; }
	UFUNCTION(BlueprintPure, Category = "Ambient") float GetWalkSpeed() const { return bWalking ? Move.Speed : 0.f; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_Move();
	UFUNCTION() void OnRep_Body();
	UFUNCTION() void OnRep_Townsfolk();

private:
	double NetNow() const;
	void CacheLegLengths();
	/** Position along the leg at Now. False when the leg is finished (OutLocation = last point). */
	bool EvaluateMove(double Now, FVector& OutLocation, FVector& OutDirection) const;
	void ServerThink(double Now);
	void SetWalking(bool bInWalking, const FVector& Direction);
	void StartBodyLoad();
	void OnBodyLoaded();
	/** farm_animals: clip for the moving state (swim in water areas, else walk; idle when the body has neither). */
	UAnimSequenceBase* GetMoveClip() const;
	/** farm_animals: plays the looping idle (or the move clip) with the right play rate. Client/standalone only. */
	void PlayStateClip();
	/** farm_animals: while standing, now and then plays one graze/chew/look clip once, then goes back to the idle loop. */
	void TickIdleVariety();

	UPROPERTY(VisibleAnywhere, Category = "Ambient") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Ambient") TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(ReplicatedUsing = OnRep_Move) FDLAmbientMove Move;
	UPROPERTY(ReplicatedUsing = OnRep_Body) TSoftObjectPtr<USkeletalMesh> Body;
	UPROPERTY(Replicated) FName AreaId;
	UPROPERTY(ReplicatedUsing = OnRep_Townsfolk) FDLTownsfolkKey Townsfolk;

	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> IdleClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> WalkClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> SwimClip;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> IdleVariantClips;

	TWeakObjectPtr<UDLWorldSpawnSubsystem> SpawnSubsystem;
	TSharedPtr<FStreamableHandle> BodyHandle;
	TArray<float> LegCumulative;   // distance at each point of Move.Points
	FVector Home = FVector::ZeroVector;
	float Radius_cm = 1000.f;
	float WalkSpeed_cms = 110.f;
	double NextThinkTime = 0.0;
	float TargetYaw = 0.f;
	int32 AreaIndex = INDEX_NONE;
	/** Replicated (initial only) so clients pick the swim clip in water areas. */
	UPROPERTY(Replicated) bool bWater = false;
	// farm_animals: local idle variety (never replicated; every machine rolls its own).
	double NextIdleVariantTime = 0.0;
	double IdleVariantEndTime = 0.0;
	float IdleVariantEvery_s = 9.f;
	float WalkAnimSpeed_cms = 0.f;
	bool bInIdleVariant = false;
	bool bWalking = false;
	bool bBodyRequested = false;
	bool bUsesAnimClass = false;
};
