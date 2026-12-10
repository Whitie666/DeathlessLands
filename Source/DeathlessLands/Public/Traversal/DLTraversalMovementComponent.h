// DeathlessLands - hero movement component: glider flight (custom movement mode, client-predicted),
// traversal stamina shared with climbing, mount speed, fall-cripple slow, dive strike.
//
// Single movement chain: UCharacterMovementComponent -> UDLCharacterMovementComponent (prototype sprint, slide, dodge,
// climb, mantle, swim: custom modes 1..4, FLAG_Custom_0..2) -> UDLTraversalMovementComponent (glide: custom mode 5,
// FLAG_Custom_3). ADLCharacterBase's constructor picks this class for heroes; enemies keep the prototype class.
// Inputs: Space in the air opens/closes the glider (HandleJumpPressedInAir), Crouch (C) held while gliding = dive
// (sent in the engine's crouch flag), Dodge in the air arms the landing roll (derived from the prototype dodge flag).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLTraversalMovementComponent.generated.h"

class UDLGliderComponent;
class UDLMountComponent;
class UAbilitySystemComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLGlideStateChanged, bool, bGliding);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLDiveStrikeImpact, FVector, ImpactLocation, float, DropHeight_m);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLStaminaChanged, float, Stamina, float, MaxStamina);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLTraversalMovementComponent : public UDLCharacterMovementComponent
{
	GENERATED_BODY()

	friend class FDLSavedMove_Traversal;

public:
	UDLTraversalMovementComponent();

	static UDLTraversalMovementComponent* FindFor(const AActor* Actor);

	// ------------------------------------------------------------ Input (call from the hero's input handlers, owning client)

	/**
	 * Call from the Jump input BEFORE ACharacter::Jump(). Returns true when the press was used by the glider
	 * (deploy in the air from >= 6 m, or close it while gliding) and Jump() must not run.
	 */
	UFUNCTION(BlueprintCallable, Category = "Traversal|Glider")
	bool HandleJumpPressedInAir();

	/** IA_GliderClose. */
	UFUNCTION(BlueprintCallable, Category = "Traversal|Glider")
	void RequestCloseGlider();

	/** Hold to dive while gliding. The dive rides on the engine's crouch flag (Crouch held while gliding = dive), so it is
	 *  predicted without a saved-move bit of its own; the hero's C key already does this. */
	UFUNCTION(BlueprintCallable, Category = "Traversal|Glider")
	void SetWantsToDive(bool bDive) { bWantsToCrouch = bDive; }

	/** Dodge pressed: same as the prototype dodge request. In the air the movement update also arms the landing roll
	 *  (DT_FallTuning.LandingRollWindow_s) from the replicated dodge flag. Returns true while falling or gliding. */
	UFUNCTION(BlueprintCallable, Category = "Traversal|Fall")
	bool NotifyDodgePressed();

	// ------------------------------------------------------------ State

	UFUNCTION(BlueprintPure, Category = "Traversal|Glider") bool IsGliding() const;
	UFUNCTION(BlueprintPure, Category = "Traversal|Glider") bool IsDiving() const { return IsGliding() && (bWantsToDive || bDiveStrikeActive); }
	UFUNCTION(BlueprintPure, Category = "Traversal|Glider") bool IsDiveStriking() const { return IsGliding() && bDiveStrikeActive; }
	UFUNCTION(BlueprintPure, Category = "Traversal|Glider") bool CanDeployGlider() const;
	/** Cached height above ground in metres while falling or gliding (traced at most every 0.1 s, max 120 m; 999 = no ground found). */
	UFUNCTION(BlueprintPure, Category = "Traversal") float GetHeightAboveGround_m() const { return CachedGroundDist_m; }
	/** Distance flown in the current glide (for Long Haul, 3 km). */
	UFUNCTION(BlueprintPure, Category = "Traversal|Glider") float GetGlideDistance_m() const { return GlideDistanceCm / 100.f; }

	// ------------------------------------------------------------ Stamina (shared with climbing)

	UFUNCTION(BlueprintPure, Category = "Traversal|Stamina") float GetStamina() const { return Stamina; }
	UFUNCTION(BlueprintPure, Category = "Traversal|Stamina") float GetMaxStamina() const { return MaxStamina; }
	/** For the climb code: drains and returns false if there was not enough. Call on owning client AND server from the same move code. */
	UFUNCTION(BlueprintCallable, Category = "Traversal|Stamina") bool ConsumeStamina(float Amount);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Traversal|Stamina") void SetMaxStamina(float NewMax);

	/** Max stamina (100 = 100 s of gliding at 1/s, Whitie 4 Dec). Raise it from gear/cards with SetMaxStamina. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal|Stamina") float MaxStamina = 100.f;
	/** Regen per second on the ground / swimming (guess). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal|Stamina") float StaminaRegenPerSec = 12.f;
	/** Seconds after the last drain before regen starts (guess). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal|Stamina") float StaminaRegenDelay = 1.f;

	// ------------------------------------------------------------ Server-side hooks

	/** Hit while gliding: fold for FoldOnHitSeconds (light) or until landing (heavy). Also blocks deploy for 3 s. Server; mirrored to the owner. */
	void ApplyGliderHit(bool bHeavy, bool bLightHitsIgnored);
	/** Start the Dive Strike toward a ground point (called by the ability on the predicting client and the server). */
	void StartDiveStrike(const FVector& TargetLocation);
	void StopDiveStrike() { bDiveStrikeActive = false; }
	/** Read and clear by the fall component on landing (-1 when the last landing was not a dive strike). */
	float ConsumeLastDiveStrikeDrop_m() { const float V = LastDiveStrikeDrop_m; LastDiveStrikeDrop_m = -1.f; return V; }
	/** Seconds since dodge was armed in the air (large when not armed). */
	float GetTimeSinceRollArmed() const { return bWantsLandingRoll ? RollArmedTime : 999.f; }
	/** Force fold (lightning, stamina, zone). Works on server and owner; the fold point becomes the fall start. */
	void ForceFold(bool bUntilLanded);

	// ------------------------------------------------------------ Events

	UPROPERTY(BlueprintAssignable, Category = "Traversal") FDLGlideStateChanged OnGlideStateChanged;
	UPROPERTY(BlueprintAssignable, Category = "Traversal") FDLDiveStrikeImpact OnDiveStrikeImpact;
	UPROPERTY(BlueprintAssignable, Category = "Traversal") FDLStaminaChanged OnStaminaChanged;

	// ------------------------------------------------------------ UCharacterMovementComponent
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual float GetMaxSpeed() const override;
	virtual float GetMaxAcceleration() const override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual bool CanAttemptJump() const override;

protected:
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;
	void PhysGlide(float DeltaTime, int32 Iterations);
	void LandFromGlide(const FHitResult& Hit, float RemainingTime, int32 Iterations);
	void EnterGlide();
	void UpdateGroundDistance(bool bForce);
	FVector ComputeWindDrift() const;
	float ComputeUpdraftLift(float& OutTopZ) const;
	void TickStamina(float DeltaSeconds);
	void SetStaminaInternal(float NewValue);
	void SetGlidingTag(bool bOn);
	bool PassesGlideRules() const;

	const FDLGliderFlightRow& Flight() const;
	UDLGliderComponent* GetGlider() const;
	UDLMountComponent* GetMount() const;
	UAbilitySystemComponent* GetASC() const;

	UFUNCTION(Client, Reliable) void ClientApplyGliderHit(bool bHeavy);
	UFUNCTION(Client, Reliable) void ClientForceFold(bool bUntilLanded);
	UFUNCTION() void OnRep_ServerStamina();

	// Input state. Only bWantsToGlide is a saved-move flag (FLAG_Custom_3; the prototype uses Custom_0..2).
	// bWantsToDive is derived each update from the crouch flag while gliding; bWantsLandingRoll from the dodge flag in the air.
	uint8 bWantsToGlide : 1;
	uint8 bWantsToDive : 1;
	uint8 bWantsLandingRoll : 1;

	// Glide state
	uint8 bDiveStrikeActive : 1;
	uint8 bFoldLockUntilLanded : 1;
	uint8 bGlidingTagApplied : 1;
	float FoldLockRemaining = 0.f;
	float DeployLockRemaining = 0.f;
	float RollArmedTime = 0.f;
	FVector DiveStrikeTarget = FVector::ZeroVector;
	float DiveStrikeStartZ = 0.f;
	float LastDiveStrikeDrop_m = -1.f;
	float GlideDistanceCm = 0.f;
	float CachedGroundDist_m = 999.f;
	float GroundTraceCooldown = 0.f;

	// Stamina (simulated on server + owner; server value replicated to the owner as a correction)
	float Stamina = 100.f;
	float StaminaRegenWait = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_ServerStamina) float ServerStamina = 100.f;
	float ServerStaminaSendTimer = 0.f;

	// Base values captured at BeginPlay (mounts change them)
	float BaseJumpZ = 0.f;

	// DT_GliderFlight row copied by value on first use (a pointer into the table would dangle after GC or a reimport).
	mutable FDLGliderFlightRow CachedFlightRow;
	mutable bool bFlightCached = false;
};

// -------------------------------------------------------------------- Prediction (saved moves)

/** Extends the prototype saved move (sprint/climb/dodge on FLAG_Custom_0..2) with the glide bit on FLAG_Custom_3. */
class FDLSavedMove_Traversal : public UDLCharacterMovementComponent::FSavedMove_DL
{
public:
	typedef UDLCharacterMovementComponent::FSavedMove_DL Super;
	uint8 bSavedWantsToGlide : 1;

	FDLSavedMove_Traversal() : bSavedWantsToGlide(0) {}

	virtual void Clear() override;
	virtual uint8 GetCompressedFlags() const override;
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override;
	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override;
	virtual void PrepMoveFor(ACharacter* C) override;
};

class FDLNetworkPredictionData_Client_Traversal : public UDLCharacterMovementComponent::FNetworkPredictionData_Client_DL
{
public:
	typedef UDLCharacterMovementComponent::FNetworkPredictionData_Client_DL Super;
	explicit FDLNetworkPredictionData_Client_Traversal(const UCharacterMovementComponent& ClientMovement) : Super(ClientMovement) {}
	virtual FSavedMovePtr AllocateNewMove() override;
};
