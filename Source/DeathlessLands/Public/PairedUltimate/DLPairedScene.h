// DeathlessLands - one paired scene in the world. Spawned by GA_PairedUltimate on the server, replicated to everyone
// in NetCullDistance. It does the PRESENTATION on every machine from one replicated spec:
//   - snaps both heroes into their authored slots (short 0.3 s glide), movement off, pawn-pawn collision ignored
//   - plays the lead / follow montages in sync from StartServerTime (late joiners start mid-way)
//   - hides weapons, tells the AnimBPs who the partner is (hand / head IK), face expression curves
//   - cinematic camera for the two players (unless they chose "Keep my camera")
//   - spectators with "Sweet only" / "Minimal" get the hand-clasp montages instead (same slots, so nothing drifts)
// Gameplay (damage, buffs, cooldowns) stays in the ability; this actor never changes attributes.
//
// Why slots and not root motion + motion warping: two characters driven by root motion under a dedicated server with
// client prediction jitter and drift apart (see README "Why not motion warping"). Here every machine computes the
// same two transforms from the same replicated origin, and the montages are authored IN PLACE around that origin.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLPairedScene.generated.h"

class ACameraActor;
class UAnimMontage;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLPairedScene : public AActor
{
	GENERATED_BODY()

public:
	ADLPairedScene();

	/** Server, before FinishSpawning. */
	void InitScene(const FDLPairedSceneSpec& InSpec);
	/** Server. Normal end (bAborted false) or cut short. Replicates, then the actor dies after the blend out. */
	void FinishScene(bool bAborted);

	UFUNCTION(BlueprintPure, Category = "Paired") const FDLPairedSceneSpec& GetSpec() const { return Spec; }
	UFUNCTION(BlueprintPure, Category = "Paired") float GetElapsed() const;

	/** BP: extra cosmetics (petals, music sting, heart particles). Called on every machine. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Paired") void OnScenePresented(APawn* Lead, APawn* Follow, FName SceneRow, bool bLocalPlayerInvolved);
	UFUNCTION(BlueprintImplementableEvent, Category = "Paired") void OnSceneEnded(bool bWasAborted);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

	UFUNCTION() void OnRep_Spec();

	UPROPERTY(ReplicatedUsing = OnRep_Spec) FDLPairedSceneSpec Spec;

private:
	struct FActorState
	{
		TWeakObjectPtr<APawn> Pawn;
		FTransform From;
		FTransform To;
		TWeakObjectPtr<UAnimMontage> Montage;
		bool bLead = false;
	};

	void Present();
	void Restore(bool bAborted);
	void SetupHero(FActorState& H, const FDLPairedSceneRow& PlayRow, const FDLPairedSceneRow& LayoutRow, float StartAt);
	void RestoreHero(FActorState& H);
	void StartCamera(APlayerController* PC);
	void UpdateCamera(float DeltaSeconds);
	void StopCamera();
	bool IsLocallyControlled(const APawn* P) const;

	FActorState LeadState;
	FActorState FollowState;
	bool bPresented = false;
	bool bRestored = false;

	// local camera (only on the two players' machines)
	UPROPERTY(Transient) TObjectPtr<ACameraActor> CinematicCamera;
	TWeakObjectPtr<APlayerController> CameraPC;
	FDLPairedCameraShotRow Shot;
	float CameraYaw = 0.f;
	float ArmLength = 0.f;
	float ImpactTime = 0.f;
	float Duration = 0.f;
	float BlendOut = 0.f;
};
