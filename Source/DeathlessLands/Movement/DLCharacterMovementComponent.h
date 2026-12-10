// Movement for heroes and enemies: sprint, slide (scaled by move speed), dodge with charges and
// i-frames, wall climbing and mantling/vaulting onto ledges, swimming and diving in rivers, lakes and the sea. All of it runs through the
// Character Movement Component's saved-move system so it is predicted on clients and
// verified by the server.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "DLCharacterMovementComponent.generated.h"

UENUM(BlueprintType)
enum class EDLMoveMode : uint8
{
	None,
	Slide,
	Climb,
	Mantle,
	Swim
};

class UWaterBodyComponent;

UCLASS()
class DEATHLESSLANDS_API UDLCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	// Public so the hero's UDLTraversalMovementComponent (glider) can extend the saved move and prediction data.
	class FSavedMove_DL : public FSavedMove_Character
	{
	public:
		typedef FSavedMove_Character Super;

		uint8 bSavedSprint : 1;
		uint8 bSavedClimb : 1;
		uint8 bSavedDodge : 1;

		FSavedMove_DL() : bSavedSprint(0), bSavedClimb(0), bSavedDodge(0) {}

		virtual void Clear() override;
		virtual uint8 GetCompressedFlags() const override;
		virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override;
		virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override;
		virtual void PrepMoveFor(ACharacter* C) override;
	};

	class FNetworkPredictionData_Client_DL : public FNetworkPredictionData_Client_Character
	{
	public:
		typedef FNetworkPredictionData_Client_Character Super;
		FNetworkPredictionData_Client_DL(const UCharacterMovementComponent& ClientMovement) : Super(ClientMovement) {}
		virtual FSavedMovePtr AllocateNewMove() override;
	};

public:
	UDLCharacterMovementComponent();

	// ---------- Tuning ----------
	UPROPERTY(EditAnywhere, Category = "DL|Walk")
	float BaseWalkSpeed = 500.f;

	UPROPERTY(EditAnywhere, Category = "DL|Walk")
	float SprintMultiplier = 1.6f;

	// Slide: entry threshold, boost and top speed are all multiplied by the move speed stat.
	UPROPERTY(EditAnywhere, Category = "DL|Slide")
	float SlideMinSpeed = 550.f;

	UPROPERTY(EditAnywhere, Category = "DL|Slide")
	float SlideEnterImpulse = 450.f;

	UPROPERTY(EditAnywhere, Category = "DL|Slide")
	float SlideMaxSpeed = 1500.f;

	UPROPERTY(EditAnywhere, Category = "DL|Slide")
	float SlideGravityForce = 4000.f;

	UPROPERTY(EditAnywhere, Category = "DL|Slide")
	float SlideFriction = 0.7f;

	UPROPERTY(EditAnywhere, Category = "DL|Dodge")
	float DodgeSpeed = 1500.f;

	UPROPERTY(EditAnywhere, Category = "DL|Dodge")
	float DodgeDuration = 0.28f;

	UPROPERTY(EditAnywhere, Category = "DL|Dodge")
	float DodgeRechargeTime = 1.5f;

	UPROPERTY(EditAnywhere, Category = "DL|Climb")
	float ClimbSpeed = 320.f;

	UPROPERTY(EditAnywhere, Category = "DL|Climb")
	float ClimbReach = 45.f;

	UPROPERTY(EditAnywhere, Category = "DL|Climb")
	float ClimbWallOffset = 6.f;

	// Falling faster than this (cm/s downward) you can't grab a wall or ledge, so a wall can't cancel a lethal fall.
	UPROPERTY(EditAnywhere, Category = "DL|Climb")
	float MaxGrabFallSpeed = 1400.f;

	// Highest ledge (above the feet) you can pull up onto from a jump or a climb.
	UPROPERTY(EditAnywhere, Category = "DL|Mantle")
	float MantleMaxHeight = 230.f;

	// Highest obstacle you vault over while sprinting on the ground.
	UPROPERTY(EditAnywhere, Category = "DL|Mantle")
	float VaultMaxHeight = 130.f;

	UPROPERTY(EditAnywhere, Category = "DL|Mantle")
	float MantleMinHeight = 45.f;

	// Swimming: starts when the water reaches the chest. Look down while swimming forward (or hold Crouch) to dive,
	// look up (or hold Space) to come back up. Space at a bank climbs out.
	UPROPERTY(EditAnywhere, Category = "DL|Swim")
	float SwimSpeed = 330.f;

	UPROPERTY(EditAnywhere, Category = "DL|Swim")
	float SwimSprintMultiplier = 1.35f;

	// Seconds of air under water. At zero the swimmer loses DrownDamagePct of max life per second.
	UPROPERTY(EditAnywhere, Category = "DL|Swim")
	float BreathSeconds = 45.f;

	UPROPERTY(EditAnywhere, Category = "DL|Swim")
	float DrownDamagePct = 10.f;

	// ---------- Input-driven state (saved into moves) ----------
	bool bWantsToSprint = false;
	bool bWantsToClimb = false;	// Space held: jump, climb, mantle
	bool bWantsToDodge = false;

	void RequestDodge() { bWantsToDodge = true; }

	// Short forced rush used by dash skills (no friction for Duration).
	void StartAbilityDash(const FVector& Direction, float Distance, float Duration);
	/** dash_direction (8 Dec): hold the current facing for Seconds (no turning to the run direction during a skill push). */
	void LockFacing(float Seconds);

	int32 GetDodgeCharges() const { return DodgeCharges; }
	int32 GetMaxDodgeCharges() const;
	/** boss_ultimates (Dream upgrade): all dodge charges back at once (server and owning client). */
	void RefillDodgeCharges() { DodgeCharges = GetMaxDodgeCharges(); }
	float GetDodgeRechargeAlpha() const { return DodgeRechargeTime > 0.f ? DodgeRechargeTimer / DodgeRechargeTime : 1.f; }

	bool IsCustomMode(EDLMoveMode Mode) const { return MovementMode == MOVE_Custom && CustomMovementMode == (uint8)Mode; }
	bool IsSliding() const { return IsCustomMode(EDLMoveMode::Slide); }
	bool IsClimbing() const { return IsCustomMode(EDLMoveMode::Climb); }
	bool IsMantling() const { return IsCustomMode(EDLMoveMode::Mantle); }
	bool IsSwimmingDL() const { return IsCustomMode(EDLMoveMode::Swim); }
	// Riding a mount (UDLMountComponent state, replicated): no crouch, slide, climb or mantle in the saddle.
	bool IsMountedDL() const;
	bool IsUnderwater() const { return bHeadUnderwater; }
	// Water surface height above a point (any river, lake or the sea), for camera effects.
	bool QueryWaterSurface(const FVector& Location, float& OutSurfaceZ) const { return FindWaterSurface(Location, OutSurfaceZ); }
	float GetBreathAlpha() const { return BreathSeconds > 0.f ? FMath::Clamp(Breath / BreathSeconds, 0.f, 1.f) : 1.f; }
	bool IsSprinting() const { return bWantsToSprint && IsMovingOnGround() && !IsCrouching() && Velocity.SizeSquared2D() > 100.f; }

	// ---------- Overrides ----------
	virtual float GetMaxSpeed() const override;
	virtual float GetMaxBrakingDeceleration() const override;
	virtual bool IsMovingOnGround() const override;
	virtual bool CanCrouchInCurrentState() const override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;

protected:
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual void OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity) override;
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;
	virtual void PhysicsRotation(float DeltaTime) override;
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;

private:
	float GetSpeedMult() const;
	FCollisionQueryParams GetQueryParams() const;
	FCollisionObjectQueryParams GetWorldObjects() const;

	// Slide
	bool CanSlide() const;
	void EnterSlide();
	void ExitSlide();
	bool GetSlideSurface(FHitResult& OutHit) const;
	void PhysSlide(float DeltaTime, int32 Iterations);

	// Dodge
	void TryDodge();

	// Climb / mantle
	bool FindClimbWall(FHitResult& OutHit, const FVector& Direction) const;
	bool TryStartClimb();
	void PhysClimb(float DeltaTime, int32 Iterations);
	bool TryStartMantle(float MaxHeight);
	void PhysMantle(float DeltaTime, int32 Iterations);

	// Swim
	bool FindWaterSurface(const FVector& Location, float& OutSurfaceZ) const;
	void PhysSwim(float DeltaTime, int32 Iterations);
	void UpdateBreath(float DeltaSeconds);

	mutable TArray<TWeakObjectPtr<UWaterBodyComponent>> WaterBodies;
	mutable double WaterBodiesTime = -1000.0;
	float Breath = 45.f;
	float DrownTick = 0.f;
	bool bHeadUnderwater = false;

	float DashTimeRemaining = 0.f;
	double FacingLockUntil = 0.0;   // dash_direction: world time
	int32 DodgeCharges = 2;
	float DodgeRechargeTimer = 0.f;
	float ClimbCooldown = 0.f;

	FVector LastMantleTarget = FVector::ZeroVector;
	double LastMantleTime = -100.0;
	FVector MantleStart = FVector::ZeroVector;
	FVector MantleTarget = FVector::ZeroVector;
	float MantleTime = 0.f;
	float MantleDuration = 0.4f;
};

/** Swimming in either sense: the engine's MOVE_Swimming (physics water volumes) or the prototype's MOVE_Custom Swim
 *  (Water plugin rivers, lakes and the sea). Use this instead of UCharacterMovementComponent::IsSwimming(). */
inline bool DLMoveIsSwimming(const UCharacterMovementComponent* Move)
{
	return Move && (Move->IsSwimming() || (Move->MovementMode == MOVE_Custom && Move->CustomMovementMode == (uint8)EDLMoveMode::Swim));
}
