#include "Movement/DLCharacterMovementComponent.h"
#include "Characters/DLCharacterBase.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLCurses.h"
#include "Abilities/DLSkillComponent.h"
#include "Traversal/DLMountComponent.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "WaterSplineComponent.h"
#include "WaterSplineMetadata.h"
#include "DeathlessLands.h"

// ===================== Saved move =====================

void UDLCharacterMovementComponent::FSavedMove_DL::Clear()
{
	Super::Clear();
	bSavedSprint = 0;
	bSavedClimb = 0;
	bSavedDodge = 0;
}

uint8 UDLCharacterMovementComponent::FSavedMove_DL::GetCompressedFlags() const
{
	uint8 Result = Super::GetCompressedFlags();
	if (bSavedSprint) { Result |= FLAG_Custom_0; }
	if (bSavedClimb)  { Result |= FLAG_Custom_1; }
	if (bSavedDodge)  { Result |= FLAG_Custom_2; }
	return Result;
}

bool UDLCharacterMovementComponent::FSavedMove_DL::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const
{
	const FSavedMove_DL* Other = static_cast<const FSavedMove_DL*>(NewMove.Get());
	if (bSavedSprint != Other->bSavedSprint || bSavedClimb != Other->bSavedClimb || bSavedDodge || Other->bSavedDodge)
	{
		return false;
	}
	return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
}

void UDLCharacterMovementComponent::FSavedMove_DL::SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
	if (const UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(C->GetCharacterMovement()))
	{
		bSavedSprint = Move->bWantsToSprint;
		bSavedClimb = Move->bWantsToClimb;
		bSavedDodge = Move->bWantsToDodge;
	}
}

void UDLCharacterMovementComponent::FSavedMove_DL::PrepMoveFor(ACharacter* C)
{
	Super::PrepMoveFor(C);
	if (UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(C->GetCharacterMovement()))
	{
		Move->bWantsToSprint = bSavedSprint;
		Move->bWantsToClimb = bSavedClimb;
		Move->bWantsToDodge = bSavedDodge;
	}
}

FSavedMovePtr UDLCharacterMovementComponent::FNetworkPredictionData_Client_DL::AllocateNewMove()
{
	return FSavedMovePtr(new FSavedMove_DL());
}

// ===================== Component =====================

UDLCharacterMovementComponent::UDLCharacterMovementComponent()
{
	NavAgentProps.bCanCrouch = true;
	bCanWalkOffLedgesWhenCrouching = true;
	MaxWalkSpeed = BaseWalkSpeed;
	MaxWalkSpeedCrouched = 280.f;
	SetCrouchedHalfHeight(55.f);
	JumpZVelocity = 700.f;
	GravityScale = 1.5f;
	AirControl = 0.4f;
	MaxAcceleration = 2400.f;
	BrakingDecelerationWalking = 2000.f;
	GroundFriction = 8.f;
	MaxStepHeight = 45.f;
	bOrientRotationToMovement = true;
	RotationRate = FRotator(0.f, 720.f, 0.f);
}

FNetworkPredictionData_Client* UDLCharacterMovementComponent::GetPredictionData_Client() const
{
	if (ClientPredictionData == nullptr)
	{
		UDLCharacterMovementComponent* Mutable = const_cast<UDLCharacterMovementComponent*>(this);
		Mutable->ClientPredictionData = new FNetworkPredictionData_Client_DL(*this);
		Mutable->ClientPredictionData->MaxSmoothNetUpdateDist = 92.f;
		Mutable->ClientPredictionData->NoSmoothNetUpdateDist = 140.f;
	}
	return ClientPredictionData;
}

void UDLCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	bWantsToSprint = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsToClimb = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
	bWantsToDodge = (Flags & FSavedMove_Character::FLAG_Custom_2) != 0;
}

float UDLCharacterMovementComponent::GetSpeedMult() const
{
	const ADLCharacterBase* Owner = Cast<ADLCharacterBase>(CharacterOwner);
	return Owner ? Owner->GetMoveSpeedMultiplier() : 1.f;
}

int32 UDLCharacterMovementComponent::GetMaxDodgeCharges() const
{
	const ADLCharacterBase* Owner = Cast<ADLCharacterBase>(CharacterOwner);
	const UDLAttributeSet* Attr = Owner ? Owner->GetAttributes() : nullptr;
	return Attr ? FMath::Clamp(FMath::RoundToInt(Attr->GetDodgeCharges()), 1, 4) : 2;
}

FCollisionQueryParams UDLCharacterMovementComponent::GetQueryParams() const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLMovement), false, CharacterOwner);
	return Params;
}

FCollisionObjectQueryParams UDLCharacterMovementComponent::GetWorldObjects() const
{
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	return Objects;
}

float UDLCharacterMovementComponent::GetMaxSpeed() const
{
	const float Mult = GetSpeedMult();
	if (MovementMode == MOVE_Custom)
	{
		switch ((EDLMoveMode)CustomMovementMode)
		{
		case EDLMoveMode::Slide:  return SlideMaxSpeed * Mult;
		case EDLMoveMode::Climb:  return ClimbSpeed * Mult;
		case EDLMoveMode::Mantle: return 3000.f;
		case EDLMoveMode::Swim:   return SwimSpeed * Mult * (bWantsToSprint ? SwimSprintMultiplier : 1.f);
		default: break;
		}
	}
	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking || MovementMode == MOVE_Falling)
	{
		if (IsCrouching())
		{
			return MaxWalkSpeedCrouched * Mult;
		}
		return BaseWalkSpeed * Mult * (bWantsToSprint ? SprintMultiplier : 1.f);
	}
	return Super::GetMaxSpeed();
}

float UDLCharacterMovementComponent::GetMaxBrakingDeceleration() const
{
	if (IsSliding())
	{
		return 0.f; // friction only, so slides carry momentum
	}
	return Super::GetMaxBrakingDeceleration();
}

bool UDLCharacterMovementComponent::IsMovingOnGround() const
{
	return Super::IsMovingOnGround() || IsSliding();
}

bool UDLCharacterMovementComponent::CanCrouchInCurrentState() const
{
	return !IsSwimmingDL() && !IsMountedDL() && (Super::CanCrouchInCurrentState() || IsSliding());
}

bool UDLCharacterMovementComponent::IsMountedDL() const
{
	const UDLMountComponent* Mount = CharacterOwner ? UDLMountComponent::FindFor(CharacterOwner) : nullptr;
	return Mount && Mount->IsMounted();
}

void UDLCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	// During a dodge or dash the burst of speed is kept: no friction, no steering.
	if (DashTimeRemaining > 0.f)
	{
		return;
	}
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
}

void UDLCharacterMovementComponent::StartAbilityDash(const FVector& Direction, float Distance, float Duration)
{
	if (IsClimbing() || IsMantling() || IsSwimmingDL())
	{
		return;
	}
	if (IsSliding())
	{
		ExitSlide();
	}
	const FVector Dir = Direction.GetSafeNormal2D();
	const float Time = FMath::Max(0.05f, Duration);
	// Momentum carries: the run speed along the dash direction is added on top, so run + jump + dash goes further.
	const float Carry = FMath::Max(0.f, FVector::DotProduct(FVector(Velocity.X, Velocity.Y, 0.f), Dir));
	Velocity = Dir * (Distance / Time + Carry) + FVector(0.f, 0.f, IsFalling() ? Velocity.Z : 0.f);
	DashTimeRemaining = Time;
	LockFacing(Time + 0.05f);   // dash_direction: face the rush, not the run direction
}

void UDLCharacterMovementComponent::LockFacing(float Seconds)
{
	const UWorld* W = GetWorld();
	if (W && Seconds > 0.f)
	{
		FacingLockUntil = FMath::Max(FacingLockUntil, W->GetTimeSeconds() + (double)Seconds);
	}
}

void UDLCharacterMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	if (bWantsToDodge)
	{
		TryDodge();
		bWantsToDodge = false;
	}

	// Water up to the chest: start swimming (from walking, falling or sliding in).
	if (!IsSwimmingDL() && !IsClimbing() && !IsMantling() && (MovementMode == MOVE_Walking || MovementMode == MOVE_Falling || IsSliding()) && CharacterOwner)
	{
		float SurfaceZ = 0.f;
		const FVector Loc = UpdatedComponent->GetComponentLocation();
		const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (FindWaterSurface(Loc, SurfaceZ) && SurfaceZ - (Loc.Z - HalfHeight) > HalfHeight * 1.35f)
		{
			if (IsCrouching())
			{
				bWantsToCrouch = false;
				UnCrouch(false);
			}
			Velocity.Z = FMath::Max(Velocity.Z, -350.f);   // a dive from height carries you under, but not to the bottom
			DashTimeRemaining = 0.f;
			SetMovementMode(MOVE_Custom, (uint8)EDLMoveMode::Swim);
		}
	}

	// Parkour: Space near a ledge pulls you up; while sprinting it vaults low obstacles.
	if (bWantsToClimb && !IsMantling() && ClimbCooldown <= 0.f)
	{
		if (IsSwimmingDL())
		{
			if (!bHeadUnderwater)
			{
				TryStartMantle(MantleMaxHeight);   // only from the surface; under water Space means rise
			}   // climb out onto a bank, a jetty or a boat
		}
		else if (IsFalling())
		{
			if (Velocity.Z >= -MaxGrabFallSpeed)
			{
				TryStartMantle(MantleMaxHeight);
			}
		}
		else if (MovementMode == MOVE_Walking && bWantsToSprint && Velocity.SizeSquared2D() > FMath::Square(250.f))
		{
			TryStartMantle(VaultMaxHeight);
		}
	}

	// Jump into a wall while holding Space to start climbing.
	if (!IsClimbing() && !IsMantling() && !IsSwimmingDL())
	{
		TryStartClimb();
	}

	// Crouch while running fast to slide.
	if (IsSwimmingDL())
	{
		// Crouch means dive here, not slide.
	}
	else if (MovementMode == MOVE_Walking && bWantsToCrouch && CanSlide())
	{
		EnterSlide();
	}
	else if (IsSliding() && !bWantsToCrouch)
	{
		ExitSlide();
	}

	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}

void UDLCharacterMovementComponent::OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity)
{
	Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);

	DashTimeRemaining = FMath::Max(0.f, DashTimeRemaining - DeltaSeconds);
	ClimbCooldown = FMath::Max(0.f, ClimbCooldown - DeltaSeconds);
	UpdateBreath(DeltaSeconds);

	// Not while replaying saved moves after a correction: that time was already counted.
	if (!(CharacterOwner && CharacterOwner->bClientUpdating))
	{
		const int32 MaxCharges = GetMaxDodgeCharges();
		if (DodgeCharges > MaxCharges)
		{
			DodgeCharges = MaxCharges;
		}
		if (DodgeCharges < MaxCharges)
		{
			DodgeRechargeTimer += DeltaSeconds;
			if (DodgeRechargeTimer >= DodgeRechargeTime)
			{
				DodgeRechargeTimer = 0.f;
				++DodgeCharges;
			}
		}
		else
		{
			DodgeRechargeTimer = 0.f;
		}
	}
}

void UDLCharacterMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	Super::PhysCustom(DeltaTime, Iterations);

	switch ((EDLMoveMode)CustomMovementMode)
	{
	case EDLMoveMode::Slide:  PhysSlide(DeltaTime, Iterations); break;
	case EDLMoveMode::Climb:  PhysClimb(DeltaTime, Iterations); break;
	case EDLMoveMode::Mantle: PhysMantle(DeltaTime, Iterations); break;
	case EDLMoveMode::Swim:   PhysSwim(DeltaTime, Iterations); break;
	default: break;
	}
}

void UDLCharacterMovementComponent::PhysicsRotation(float DeltaTime)
{
	// Climbing and mantling set their own facing (towards the wall).
	if (IsClimbing() || IsMantling())
	{
		return;
	}
	// dash_direction: a skill push (dash / leap) keeps the hero facing the push until it ends.
	if (FacingLockUntil > 0.0 && GetWorld() && GetWorld()->GetTimeSeconds() < FacingLockUntil)
	{
		return;
	}
	Super::PhysicsRotation(DeltaTime);
}

void UDLCharacterMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);

	// 5 = Glide (EDLCustomMovementMode, hero UDLTraversalMovementComponent).
	static const TCHAR* CustomNames[] = { TEXT("None"), TEXT("Slide"), TEXT("Climb"), TEXT("Mantle"), TEXT("Swim"), TEXT("Glide") };
	const FString ModeName = MovementMode == MOVE_Custom ? FString(CustomNames[FMath::Clamp<int32>(CustomMovementMode, 0, 5)])
		: (MovementMode == MOVE_Walking ? FString(TEXT("Walking")) : (MovementMode == MOVE_Falling ? FString(TEXT("Falling")) : FString::FromInt((int32)MovementMode)));
	UE_LOG(LogDeathless, Verbose, TEXT("%s movement: %s (speed %.0f, height %.0f)"), *GetNameSafe(CharacterOwner), *ModeName, Velocity.Size2D(),
		UpdatedComponent ? UpdatedComponent->GetComponentLocation().Z : 0.f);
}

// ===================== Dodge =====================

void UDLCharacterMovementComponent::TryDodge()
{
	// A replay of saved moves after a server correction re-runs this dodge: the charge was already spent the first time.
	const bool bReplay = CharacterOwner && CharacterOwner->bClientUpdating;
	if (!CharacterOwner || (!bReplay && DodgeCharges <= 0) || IsClimbing() || IsMantling())
	{
		return;
	}
	if (!DLCurses::CanDodge(CharacterOwner)) // Mirror Dance: a dodge needs mana
	{
		return;
	}
	if (IsSliding())
	{
		ExitSlide();
	}

	FVector Dir = Acceleration.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = -UpdatedComponent->GetForwardVector().GetSafeNormal2D(); // backstep
	}

	// DodgeDistance attribute (+% from cards, e.g. Tiny Terror): a faster dash over the same time goes further.
	const ADLCharacterBase* DodgeOwner = Cast<ADLCharacterBase>(CharacterOwner);
	const UDLAttributeSet* DodgeAttr = DodgeOwner ? DodgeOwner->GetAttributes() : nullptr;
	const float DistanceMult = DodgeAttr ? FMath::Clamp(1.f + DodgeAttr->GetDodgeDistance() / 100.f, 0.5f, 2.f) : 1.f;
	const float Speed = DodgeSpeed * FMath::Sqrt(GetSpeedMult()) * DistanceMult;
	Velocity = Dir * Speed + FVector(0.f, 0.f, IsFalling() ? FMath::Max(Velocity.Z, 0.f) : 0.f);
	DashTimeRemaining = DodgeDuration;
	if (!bReplay)
	{
		--DodgeCharges;
	}

	// Curses that react to a dodge (Mirror Dance, Death Dancer). Server, and the owning client once (not on replays).
	if (CharacterOwner->HasAuthority() || (CharacterOwner->IsLocallyControlled() && !CharacterOwner->bClientUpdating))
	{
		if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(CharacterOwner)) { Skills->NotifyDodge(); }
	}

	if (CharacterOwner->HasAuthority())
	{
		if (ADLCharacterBase* Owner = Cast<ADLCharacterBase>(CharacterOwner))
		{
			Owner->OnDodgeExecuted();
		}
	}
}

// ===================== Slide =====================

bool UDLCharacterMovementComponent::CanSlide() const
{
	return !IsSliding() && !IsMountedDL() && Velocity.SizeSquared2D() > FMath::Square(SlideMinSpeed * GetSpeedMult());
}

void UDLCharacterMovementComponent::EnterSlide()
{
	// Faster characters get a bigger, longer slide.
	Velocity += Velocity.GetSafeNormal2D() * SlideEnterImpulse * GetSpeedMult();
	SetMovementMode(MOVE_Custom, (uint8)EDLMoveMode::Slide);
}

void UDLCharacterMovementComponent::ExitSlide()
{
	SetMovementMode(MOVE_Walking);
}

bool UDLCharacterMovementComponent::GetSlideSurface(FHitResult& OutHit) const
{
	const FVector Start = UpdatedComponent->GetComponentLocation();
	const FVector End = Start + FVector::DownVector * (CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.f);
	return GetWorld()->LineTraceSingleByObjectType(OutHit, Start, End, GetWorldObjects(), GetQueryParams());
}

void UDLCharacterMovementComponent::PhysSlide(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}

	const float MinSpeed = SlideMinSpeed * 0.5f * GetSpeedMult();

	FHitResult Surface;
	if (!GetSlideSurface(Surface) || Velocity.SizeSquared() < FMath::Square(MinSpeed))
	{
		ExitSlide();
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}

	// Gravity pulls you down slopes, so ramps keep a slide going.
	Velocity += SlideGravityForce * FVector::DownVector * DeltaTime;

	// Only allow light steering left/right.
	const FVector Right = UpdatedComponent->GetRightVector();
	if (FMath::Abs(FVector::DotProduct(Acceleration.GetSafeNormal(), Right)) > 0.5f)
	{
		Acceleration = Acceleration.ProjectOnTo(Right);
	}
	else
	{
		Acceleration = FVector::ZeroVector;
	}

	if (!HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		CalcVelocity(DeltaTime, SlideFriction, true, GetMaxBrakingDeceleration());
	}

	++Iterations;
	bJustTeleported = false;

	const FVector OldLocation = UpdatedComponent->GetComponentLocation();
	FVector Adjusted = Velocity * DeltaTime;
	const FQuat NewRotation = FRotator(0.f, Velocity.Rotation().Yaw, 0.f).Quaternion();

	FHitResult Hit(1.f);
	SafeMoveUpdatedComponent(Adjusted, NewRotation, true, Hit);
	if (Hit.Time < 1.f)
	{
		HandleImpact(Hit, DeltaTime, Adjusted);
		SlideAlongSurface(Adjusted, 1.f - Hit.Time, Hit.Normal, Hit, true);
	}

	FHitResult NewSurface;
	if (!GetSlideSurface(NewSurface) || Velocity.SizeSquared() < FMath::Square(MinSpeed))
	{
		ExitSlide();
	}

	if (!bJustTeleported && !HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		Velocity = (UpdatedComponent->GetComponentLocation() - OldLocation) / DeltaTime;
	}
}

// ===================== Climb =====================

bool UDLCharacterMovementComponent::FindClimbWall(FHitResult& OutHit, const FVector& Direction) const
{
	const FVector Dir = Direction.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		return false;
	}
	const float Radius = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector Start = UpdatedComponent->GetComponentLocation() + FVector(0.f, 0.f, 20.f);
	const FVector End = Start + Dir * (Radius + ClimbReach);
	if (!GetWorld()->LineTraceSingleByObjectType(OutHit, Start, End, GetWorldObjects(), GetQueryParams()))
	{
		return false;
	}
	// town_vinehold NoClimb v1: meshes named *NoClimb* (Grandmother Kapok's bare trunk) cannot be free-climbed.
	if (const UStaticMeshComponent* NoClimbMesh = Cast<UStaticMeshComponent>(OutHit.GetComponent()))
	{
		if (NoClimbMesh->GetStaticMesh() && NoClimbMesh->GetStaticMesh()->GetName().Contains(TEXT("NoClimb")))
		{
			return false;
		}
	}
	return FMath::Abs(OutHit.Normal.Z) < 0.35f;
}

bool UDLCharacterMovementComponent::TryStartClimb()
{
	if (!bWantsToClimb || ClimbCooldown > 0.f || !IsFalling() || IsMountedDL())
	{
		return false;
	}
	if (Velocity.Z < -MaxGrabFallSpeed)
	{
		return false; // too fast to grab: the fall (and its damage) continues
	}

	FVector Dir = Acceleration.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = UpdatedComponent->GetForwardVector().GetSafeNormal2D();
	}

	FHitResult Wall;
	if (!FindClimbWall(Wall, Dir))
	{
		return false;
	}
	if (FVector::DotProduct(Dir, -Wall.Normal.GetSafeNormal2D()) < 0.5f)
	{
		return false;
	}

	Velocity = FVector::ZeroVector;
	SetMovementMode(MOVE_Custom, (uint8)EDLMoveMode::Climb);
	return true;
}

void UDLCharacterMovementComponent::PhysClimb(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}

	// At the top of a wall, pull up onto the ledge.
	const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (TryStartMantle(HalfHeight * 2.f + 60.f))
	{
		return;
	}

	FHitResult Wall;
	if (!bWantsToClimb || !FindClimbWall(Wall, UpdatedComponent->GetForwardVector()))
	{
		ClimbCooldown = 0.3f;
		SetMovementMode(MOVE_Falling);
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}

	const FVector N = Wall.Normal.GetSafeNormal2D();
	const FVector WallRight = FVector::CrossProduct(FVector::UpVector, N).GetSafeNormal();
	const FVector Input = Acceleration.GetSafeNormal2D();

	// Pushing into the wall climbs up, pulling away climbs down, sideways moves along it.
	const float UpInput = FVector::DotProduct(Input, -N);
	const float SideInput = FVector::DotProduct(Input, WallRight);
	FVector Desired = FVector::UpVector * UpInput + WallRight * SideInput;
	if (Desired.SizeSquared() > 1.f)
	{
		Desired.Normalize();
	}
	Velocity = Desired * ClimbSpeed * GetSpeedMult();

	// Stay snug against the wall.
	const float Radius = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float Gap = Wall.Distance - (Radius + ClimbWallOffset);
	const FVector Snap = -N * Gap * FMath::Min(1.f, DeltaTime * 12.f);

	FVector Delta = Velocity * DeltaTime + Snap;
	const FQuat FacingWall = FRotator(0.f, (-N).Rotation().Yaw, 0.f).Quaternion();

	FHitResult Hit(1.f);
	SafeMoveUpdatedComponent(Delta, FacingWall, true, Hit);
	if (Hit.Time < 1.f)
	{
		HandleImpact(Hit, DeltaTime, Delta);
		SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
	}

	// Climbing down onto the ground ends the climb.
	if (UpInput < -0.3f)
	{
		FFindFloorResult Floor;
		FindFloor(UpdatedComponent->GetComponentLocation(), Floor, false);
		if (Floor.IsWalkableFloor() && Floor.FloorDist < 10.f)
		{
			SetMovementMode(MOVE_Walking);
		}
	}
}

// ===================== Mantle / vault =====================

bool UDLCharacterMovementComponent::TryStartMantle(float MaxHeight)
{
	if (IsMountedDL())
	{
		return false; // no vaulting or ledge pulls in the saddle
	}
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const float FeetZ = Loc.Z - HalfHeight;

	FVector Forward = UpdatedComponent->GetForwardVector().GetSafeNormal2D();
	if (!IsClimbing() && !Acceleration.IsNearlyZero())
	{
		Forward = Acceleration.GetSafeNormal2D();
	}

	// 1. Is there a wall in front somewhere between knee and max height?
	FHitResult Front;
	bool bFoundWall = false;
	for (float H = MantleMinHeight * 0.5f; H <= MaxHeight; H += 25.f)
	{
		const FVector Start(Loc.X, Loc.Y, FeetZ + H);
		const FVector End = Start + Forward * (Radius + 60.f);
		if (GetWorld()->LineTraceSingleByObjectType(Front, Start, End, GetWorldObjects(), GetQueryParams()) && FMath::Abs(Front.Normal.Z) < 0.35f)
		{
			bFoundWall = true;
			break;
		}
	}
	if (!bFoundWall)
	{
		return false;
	}

	// 2. Find the top of that wall.
	const FVector WallN = Front.Normal.GetSafeNormal2D();
	FVector DownStart = Front.ImpactPoint - WallN * (Radius + 15.f);
	DownStart.Z = FeetZ + MaxHeight + 10.f;
	FVector DownEnd = DownStart;
	DownEnd.Z = FeetZ + MantleMinHeight - 10.f;

	FHitResult Top;
	if (!GetWorld()->LineTraceSingleByObjectType(Top, DownStart, DownEnd, GetWorldObjects(), GetQueryParams()) || Top.bStartPenetrating || !IsWalkable(Top))
	{
		return false;
	}
	const float LedgeHeight = Top.ImpactPoint.Z - FeetZ;
	if (LedgeHeight < MantleMinHeight || LedgeHeight > MaxHeight)
	{
		return false;
	}

	// 3. Room to stand up there, and room to rise straight up first?
	const FVector Target = Top.ImpactPoint + FVector(0.f, 0.f, HalfHeight + 3.f);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	if (GetWorld()->OverlapBlockingTestByChannel(Target, FQuat::Identity, Channel, Shape, GetQueryParams()))
	{
		return false;
	}
	const FVector RisePoint(Loc.X, Loc.Y, Target.Z);
	if (GetWorld()->OverlapBlockingTestByChannel(RisePoint, FQuat::Identity, Channel, Shape, GetQueryParams()))
	{
		return false;
	}

	// Holding Space on a bank you cannot stand on (you slide back) must not pull you up the same spot again and again.
	const UWorld* World = GetWorld();
	if (World && World->GetTimeSeconds() - LastMantleTime < 1.5 && FVector::DistSquared(Target, LastMantleTarget) < FMath::Square(150.f))
	{
		return false;
	}

	if (IsSliding())
	{
		ExitSlide();
	}

	LastMantleTarget = Target;
	LastMantleTime = World ? World->GetTimeSeconds() : 0.0;
	MantleStart = Loc;
	MantleTarget = Target;
	MantleTime = 0.f;
	MantleDuration = FMath::Clamp(0.15f + LedgeHeight / 500.f, 0.2f, 0.65f) / FMath::Sqrt(GetSpeedMult());
	Velocity = FVector::ZeroVector;
	DashTimeRemaining = 0.f;
	SetMovementMode(MOVE_Custom, (uint8)EDLMoveMode::Mantle);
	return true;
}

void UDLCharacterMovementComponent::PhysMantle(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}

	MantleTime += DeltaTime;
	const float Alpha = FMath::Clamp(MantleTime / FMath::Max(MantleDuration, 0.05f), 0.f, 1.f);

	// Rise first (60% of the time), then move onto the ledge.
	const float RiseAlpha = FMath::InterpEaseOut(0.f, 1.f, FMath::Clamp(Alpha / 0.6f, 0.f, 1.f), 2.f);
	const float ForwardAlpha = FMath::Clamp((Alpha - 0.6f) / 0.4f, 0.f, 1.f);

	FVector NewLocation;
	NewLocation.X = FMath::Lerp(MantleStart.X, MantleTarget.X, ForwardAlpha);
	NewLocation.Y = FMath::Lerp(MantleStart.Y, MantleTarget.Y, ForwardAlpha);
	NewLocation.Z = FMath::Lerp(MantleStart.Z, MantleTarget.Z, RiseAlpha);

	const FVector Delta = NewLocation - UpdatedComponent->GetComponentLocation();
	Velocity = Delta / DeltaTime;

	FHitResult Hit;
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), false, Hit);

	if (Alpha >= 1.f)
	{
		Velocity = (MantleTarget - MantleStart).GetSafeNormal2D() * 300.f;
		ClimbCooldown = 0.35f;   // holding Space on the ledge must not chain mantles in place
		SetMovementMode(MOVE_Walking);
	}
}

// ===================== Swim / dive =====================

bool UDLCharacterMovementComponent::FindWaterSurface(const FVector& Location, float& OutSurfaceZ) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// The world has about 20 water bodies, all always loaded. Refresh the list now and then (level streaming, travel).
	const double Now = World->GetTimeSeconds();
	if (Now - WaterBodiesTime > 5.0 || Now < WaterBodiesTime)
	{
		WaterBodiesTime = Now;
		WaterBodies.Reset();
		for (TActorIterator<AWaterBody> It(World); It; ++It)
		{
			if (UWaterBodyComponent* Body = It->GetWaterBodyComponent())
			{
				WaterBodies.Add(Body);
			}
		}
	}

	bool bFound = false;
	float Best = -BIG_NUMBER;
	for (const TWeakObjectPtr<UWaterBodyComponent>& Weak : WaterBodies)
	{
		const UWaterBodyComponent* Body = Weak.Get();
		if (!Body)
		{
			continue;
		}
		if (Body->GetWaterBodyType() == EWaterBodyType::Ocean)
		{
			// The sea is one flat level everywhere; land below it only exists off the coast.
			const float SeaZ = Body->GetComponentLocation().Z;
			if (Location.Z - 400.f < SeaZ)
			{
				Best = FMath::Max(Best, SeaZ);
				bFound = true;
			}
			continue;
		}
		const FBox Box = Body->Bounds.GetBox();
		if (Location.X < Box.Min.X || Location.X > Box.Max.X || Location.Y < Box.Min.Y || Location.Y > Box.Max.Y)
		{
			continue;
		}
		// The water query answers for the closest spline point however far away it is, so check the outline first.
		const UWaterSplineComponent* Spline = Body->GetWaterSpline();
		if (!Spline)
		{
			continue;
		}
		const float Key = Spline->FindInputKeyClosestToWorldLocation(Location);
		if (Body->GetWaterBodyType() == EWaterBodyType::River)
		{
			const UWaterSplineMetadata* Meta = Body->GetWaterSplineMetadata();
			const float HalfWidth = Meta ? Meta->RiverWidth.Eval(Key, 0.f) * 0.5f : 0.f;
			const FVector Centre = Spline->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::World);
			if (FVector::DistSquared2D(Centre, Location) > FMath::Square(HalfWidth))
			{
				continue;
			}
		}
		else
		{
			// Lakes: point in the closed outline (even-odd rule over points sampled along the spline).
			const int32 Samples = 48;
			const float Length = Spline->GetSplineLength();
			bool bInside = false;
			FVector Prev = Spline->GetLocationAtDistanceAlongSpline(0.f, ESplineCoordinateSpace::World);
			for (int32 i = 1; i <= Samples; ++i)
			{
				const FVector Cur = Spline->GetLocationAtDistanceAlongSpline(Length * i / Samples, ESplineCoordinateSpace::World);
				if (((Cur.Y > Location.Y) != (Prev.Y > Location.Y)) &&
					(Location.X < (Prev.X - Cur.X) * (Location.Y - Cur.Y) / (Prev.Y - Cur.Y) + Cur.X))
				{
					bInside = !bInside;
				}
				Prev = Cur;
			}
			if (!bInside)
			{
				continue;
			}
		}
		// Ask from well below, so the answer is "is there water over this spot", then compare heights ourselves.
		const FVector Probe(Location.X, Location.Y, Box.Min.Z - 5000.f);
		const TValueOrError<FWaterBodyQueryResult, EWaterBodyQueryError> Result =
			Body->TryQueryWaterInfoClosestToWorldLocation(Probe, EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::ComputeImmersionDepth, Key);
		if (Result.HasValue() && Result.GetValue().IsInWater() && !Result.GetValue().IsInExclusionVolume())
		{
			Best = FMath::Max(Best, (float)Result.GetValue().GetWaterSurfaceLocation().Z);
			bFound = true;
		}
	}
	OutSurfaceZ = Best;
	return bFound;
}

void UDLCharacterMovementComponent::PhysSwim(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !CharacterOwner)
	{
		return;
	}
	const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector Loc = UpdatedComponent->GetComponentLocation();
	float SurfaceZ = 0.f;
	const bool bWater = FindWaterSurface(Loc, SurfaceZ);
	const float Immersion = bWater ? SurfaceZ - (Loc.Z - HalfHeight) : 0.f;
	if (!bWater || Immersion < HalfHeight * 0.5f)
	{
		SetMovementMode(MOVE_Falling);
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}
	// Shallows: stand up once the water is below the chest and there is ground under the feet.
	if (Immersion < HalfHeight * 1.2f)
	{
		FFindFloorResult Floor;
		FindFloor(Loc, Floor, false);
		if (Floor.IsWalkableFloor() && Floor.FloorDist < 12.f)
		{
			SetMovementMode(MOVE_Walking);
			StartNewPhysics(DeltaTime, Iterations);
			return;
		}
	}

	// Floating height: the capsule centre this far under the surface keeps head and shoulders out of the water.
	const float FloatZ = SurfaceZ - HalfHeight * 0.45f;
	const float MaxSpeed = GetMaxSpeed();
	const FVector Input = Acceleration.GetSafeNormal2D() * FMath::Min(1.f, Acceleration.Size2D() / FMath::Max(1.f, GetMaxAcceleration()));

	// Up and down: look direction while swimming forward, or Space (up) and Crouch (down).
	float Vertical = 0.f;
	const FRotator View = CharacterOwner->GetController() ? CharacterOwner->GetControlRotation() : CharacterOwner->GetBaseAimRotation();
	const float Pitch = FRotator::NormalizeAxis(View.Pitch);
	const FVector ViewForward = FRotator(0.f, View.Yaw, 0.f).Vector();
	const float Forward = FVector::DotProduct(Input, ViewForward);
	if (Forward > 0.2f && FMath::Abs(Pitch) > 15.f)
	{
		Vertical = FMath::Sin(FMath::DegreesToRadians(Pitch)) * Forward * 1.3f;
	}
	if (bWantsToClimb)   { Vertical = FMath::Max(Vertical, 0.8f); }
	if (bWantsToCrouch)  { Vertical = FMath::Min(Vertical, -0.8f); }
	Vertical = FMath::Clamp(Vertical, -1.f, 1.f);

	FVector Desired = Input * MaxSpeed + FVector(0.f, 0.f, Vertical * MaxSpeed * 0.8f);
	if (Vertical == 0.f && Loc.Z < FloatZ)
	{
		// Bodies float: drift up when close to the surface, hold depth when deeper.
		const float Depth = FloatZ - Loc.Z;
		Desired.Z = Depth < 120.f ? FMath::Min(90.f, Depth * 3.f) : 12.f;
	}
	if (DashTimeRemaining <= 0.f)
	{
		Velocity = FMath::VInterpTo(Velocity, Desired, DeltaTime, 3.5f);
	}

	FVector Delta = Velocity * DeltaTime;
	// Never above floating height.
	if (Loc.Z + Delta.Z > FloatZ)
	{
		Delta.Z = FMath::Max(FloatZ - Loc.Z, -MaxSpeed * DeltaTime);
		Velocity.Z = FMath::Min(Velocity.Z, 0.f);
	}

	FHitResult Hit(1.f);
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);
	if (Hit.Time < 1.f)
	{
		HandleImpact(Hit, DeltaTime, Delta);
		SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
	}
}

void UDLCharacterMovementComponent::UpdateBreath(float DeltaSeconds)
{
	if (!CharacterOwner || !UpdatedComponent)
	{
		return;
	}
	bHeadUnderwater = false;
	if (IsSwimmingDL())
	{
		float SurfaceZ = 0.f;
		const FVector Loc = UpdatedComponent->GetComponentLocation();
		const float HeadZ = Loc.Z + CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.8f;
		bHeadUnderwater = FindWaterSurface(Loc, SurfaceZ) && HeadZ < SurfaceZ - 5.f;
	}
	if (!bHeadUnderwater)
	{
		Breath = FMath::Min(BreathSeconds, Breath + DeltaSeconds * BreathSeconds / 4.f);   // a full breath in 4 s
		DrownTick = 0.f;
		return;
	}
	Breath = FMath::Max(0.f, Breath - DeltaSeconds);
	if (Breath <= 0.f && CharacterOwner->HasAuthority())
	{
		DrownTick += DeltaSeconds;
		if (DrownTick >= 1.f)
		{
			DrownTick -= 1.f;
			ADLCharacterBase* Owner = Cast<ADLCharacterBase>(CharacterOwner);
			const UDLAttributeSet* Attr = Owner ? Owner->GetAttributes() : nullptr;
			if (Attr && !Owner->IsDead())
			{
				Owner->DealDamageTo(Owner, FMath::Max(1.f, Attr->GetLife() * DrownDamagePct / 100.f), false);
			}
		}
	}
}
