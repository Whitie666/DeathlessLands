#include "Traversal/DLTraversalMovementComponent.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLGliderComponent.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "Traversal/DLTraversalWorld.h"
#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PhysicsVolume.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"
#include "Misc/Crc.h"

namespace
{
	constexpr float M = 100.f; // metres -> cm
	const FDLGliderFlightRow GDefaultFlight;
	constexpr float GroundTraceMax_m = 120.f;
}

UDLTraversalMovementComponent::UDLTraversalMovementComponent()
{
	bWantsToGlide = false;
	bWantsToDive = false;
	bWantsLandingRoll = false;
	bDiveStrikeActive = false;
	bFoldLockUntilLanded = false;
	bGlidingTagApplied = false;
	SetIsReplicatedByDefault(true);
}

UDLTraversalMovementComponent* UDLTraversalMovementComponent::FindFor(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UDLTraversalMovementComponent>() : nullptr;
}

void UDLTraversalMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	BaseJumpZ = JumpZVelocity;
	Stamina = MaxStamina;
	ServerStamina = MaxStamina;
}

void UDLTraversalMovementComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLTraversalMovementComponent, ServerStamina, COND_OwnerOnly);
}

// ============================================================================ Lookups

const FDLGliderFlightRow& UDLTraversalMovementComponent::Flight() const
{
	// Copied by value: nothing keeps the table alive, so a pointer into its rows would dangle after GC or a reimport.
	if (!bFlightCached)
	{
		bFlightCached = true;
		const UDLTraversalSettings* S = UDLTraversalSettings::Get();
		const UDataTable* T = S->GliderFlightTable.LoadSynchronous();
		const FDLGliderFlightRow* Row = T ? T->FindRow<FDLGliderFlightRow>(S->GliderFlightRow, TEXT("GliderFlight")) : nullptr;
		if (Row)
		{
			CachedFlightRow = *Row;
		}
		else
		{
			UE_LOG(LogDLTraversal, Warning, TEXT("DT_GliderFlight not set in Project Settings > DeathlessLands Traversal; using built-in defaults."));
			CachedFlightRow = GDefaultFlight;
		}
	}
	return CachedFlightRow;
}

UDLGliderComponent* UDLTraversalMovementComponent::GetGlider() const
{
	return UDLGliderComponent::FindFor(GetOwner());
}

UDLMountComponent* UDLTraversalMovementComponent::GetMount() const
{
	return UDLMountComponent::FindFor(GetOwner());
}

UAbilitySystemComponent* UDLTraversalMovementComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

bool UDLTraversalMovementComponent::IsGliding() const
{
	return MovementMode == MOVE_Custom && CustomMovementMode == static_cast<uint8>(EDLCustomMovementMode::Glide);
}

// ============================================================================ Input

bool UDLTraversalMovementComponent::HandleJumpPressedInAir()
{
	if (IsGliding())
	{
		bWantsToGlide = false;            // Space while gliding closes it (KEYBINDS: Close glider = SpaceBar)
		return true;
	}
	if (IsFalling())
	{
		UpdateGroundDistance(true);
		if (CanDeployGlider())
		{
			bWantsToGlide = true;
			return true;
		}
	}
	return false;
}

void UDLTraversalMovementComponent::RequestCloseGlider()
{
	bWantsToGlide = false;
}

bool UDLTraversalMovementComponent::NotifyDodgePressed()
{
	// The landing roll is armed inside the movement update from the (replicated) dodge flag, on the owner and the server.
	RequestDodge();
	return IsFalling() || IsGliding();
}

// ============================================================================ Rules

bool UDLTraversalMovementComponent::PassesGlideRules() const
{
	const UDLGliderComponent* Glider = GetGlider();
	if (!Glider || !Glider->HasGlider())
	{
		return false;
	}
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead)
			|| ASC->HasMatchingGameplayTag(DLTraversalTags::State_FallStagger)
			|| ASC->HasAnyMatchingGameplayTags(UDLTraversalSettings::Get()->GlideBlockedTags))
		{
			return false;
		}
	}
	if (const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this))
	{
		if (Sub->GetRulesAt(UpdatedComponent ? UpdatedComponent->GetComponentLocation() : FVector::ZeroVector).bNoGlide)
		{
			return false;
		}
	}
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		if (UpdatedComponent && FDLTraversalUtil::ListContains(Flight().NoGlideWeathers, Env->GetWeatherAt(UpdatedComponent->GetComponentLocation())))
		{
			return false; // Blizzard: too strong to open
		}
	}
	return true;
}

bool UDLTraversalMovementComponent::CanDeployGlider() const
{
	if (!IsFalling() || bFoldLockUntilLanded || FoldLockRemaining > 0.f || DeployLockRemaining > 0.f || Stamina <= 0.f)
	{
		return false;
	}
	if (CachedGroundDist_m < Flight().DeployMinHeight_m)
	{
		return false;
	}
	return PassesGlideRules();
}

bool UDLTraversalMovementComponent::CanAttemptJump() const
{
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->HasMatchingGameplayTag(DLTraversalTags::State_FallStagger))
		{
			return false;
		}
	}
	return Super::CanAttemptJump();
}

// ============================================================================ Speed

float UDLTraversalMovementComponent::GetMaxSpeed() const
{
	if (IsGliding())
	{
		const float Mult = GetGlider() ? GetGlider()->GetSpeedMult() : 1.f;
		return (bDiveStrikeActive ? Flight().DiveStrikeSpeed_mps : (bWantsToDive ? Flight().DiveSpeed_mps : Flight().ForwardSpeed_mps)) * M * Mult;
	}

	float Speed = Super::GetMaxSpeed();
	if (const UDLMountComponent* Mount = GetMount())
	{
		if (Mount->IsMounted())
		{
			Speed *= Mount->GetMountedSpeedMult();
			if (DLMoveIsSwimming(this))
			{
				Speed *= Mount->GetSwimSpeedMult();
			}
		}
	}
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->HasMatchingGameplayTag(DLTraversalTags::State_FallCripple))
		{
			const UDataTable* T = UDLTraversalSettings::Get()->FallTuningTable.Get();
			const FDLFallTuningRow* Row = T ? T->FindRow<FDLFallTuningRow>(UDLTraversalSettings::Get()->FallTuningRow, TEXT("Cripple"), false) : nullptr;
			Speed *= Row ? Row->CrippleMoveSpeedMult : 0.6f;
		}
		if (ASC->HasMatchingGameplayTag(DLTraversalTags::State_FallStagger))
		{
			Speed = 0.f;
		}
	}
	return Speed;
}

float UDLTraversalMovementComponent::GetMaxAcceleration() const
{
	if (IsGliding())
	{
		return Flight().Accel_mps2 * M;
	}
	return Super::GetMaxAcceleration();
}

// ============================================================================ Prediction

void UDLTraversalMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	// Prototype first: sprint / climb / dodge on FLAG_Custom_0..2. The glider only owns FLAG_Custom_3.
	Super::UpdateFromCompressedFlags(Flags);
	bWantsToGlide = (Flags & FSavedMove_Character::FLAG_Custom_3) != 0;
}

FNetworkPredictionData_Client* UDLTraversalMovementComponent::GetPredictionData_Client() const
{
	check(PawnOwner != nullptr);
	if (ClientPredictionData == nullptr)
	{
		// Engine-owned: UCharacterMovementComponent deletes ClientPredictionData in its destructor.
		// Only this most-derived class allocates, so the saved moves carry both the prototype bits and the glide bit.
		UDLTraversalMovementComponent* MutableThis = const_cast<UDLTraversalMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FDLNetworkPredictionData_Client_Traversal(*this);
		MutableThis->ClientPredictionData->MaxSmoothNetUpdateDist = 92.f;   // same as the prototype component
		MutableThis->ClientPredictionData->NoSmoothNetUpdateDist = 140.f;
	}
	return ClientPredictionData;
}

void FDLSavedMove_Traversal::Clear()
{
	Super::Clear();
	bSavedWantsToGlide = false;
}

uint8 FDLSavedMove_Traversal::GetCompressedFlags() const
{
	uint8 Result = Super::GetCompressedFlags();   // prototype: FLAG_Custom_0..2
	if (bSavedWantsToGlide) Result |= FLAG_Custom_3;
	return Result;
}

bool FDLSavedMove_Traversal::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const
{
	const FDLSavedMove_Traversal* Other = static_cast<const FDLSavedMove_Traversal*>(NewMove.Get());
	if (bSavedWantsToGlide != Other->bSavedWantsToGlide)
	{
		return false;
	}
	return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
}

void FDLSavedMove_Traversal::SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
	if (const UDLTraversalMovementComponent* Move = Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement()))
	{
		bSavedWantsToGlide = Move->bWantsToGlide;
	}
}

void FDLSavedMove_Traversal::PrepMoveFor(ACharacter* C)
{
	Super::PrepMoveFor(C);
	if (UDLTraversalMovementComponent* Move = Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement()))
	{
		Move->bWantsToGlide = bSavedWantsToGlide;
	}
}

FSavedMovePtr FDLNetworkPredictionData_Client_Traversal::AllocateNewMove()
{
	return FSavedMovePtr(new FDLSavedMove_Traversal());
}

// ============================================================================ State machine (runs on owner + server inside PerformMovement)

void UDLTraversalMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	// Dodge in the air arms the landing roll. Read before the prototype consumes bWantsToDodge; the flag is in every
	// saved move, so the owner and the server arm it on the same move. While gliding the dodge burst is skipped.
	if (bWantsToDodge && (IsFalling() || IsGliding()))
	{
		bWantsLandingRoll = true;
		RollArmedTime = 0.f;
		if (IsGliding())
		{
			bWantsToDodge = false;
		}
	}

	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);

	FoldLockRemaining = FMath::Max(0.f, FoldLockRemaining - DeltaSeconds);
	DeployLockRemaining = FMath::Max(0.f, DeployLockRemaining - DeltaSeconds);
	if (bWantsLandingRoll)
	{
		RollArmedTime += DeltaSeconds;
		if (RollArmedTime > 1.5f && !IsFalling() && !IsGliding())
		{
			bWantsLandingRoll = false;
		}
	}

	if (IsFalling() || IsGliding())
	{
		// Every move, not on a wall-clock cooldown: the server runs several ServerMoves per frame, so a throttled sample
		// would be taken at different moments than on the client (deploy height and flare would disagree).
		UpdateGroundDistance(true);
	}

	if (IsFalling() && bWantsToGlide && CanDeployGlider())
	{
		if (UDLMountComponent* Mount = GetMount(); Mount && Mount->IsMounted())
		{
			Mount->HandleGlideDeployWhileMounted(); // server dismounts; client gets corrected capsule shortly
		}
		EnterGlide();
	}
	else if (IsGliding())
	{
		const bool bRulesOk = PassesGlideRules();
		if (!bWantsToGlide || FoldLockRemaining > 0.f || bFoldLockUntilLanded || !bRulesOk)
		{
			SetMovementMode(MOVE_Falling);
		}
	}

	// Dive = Crouch held while gliding (the crouch flag is replicated in every saved move; gliding never crouches).
	bWantsToDive = IsGliding() && bWantsToCrouch;
}

void UDLTraversalMovementComponent::EnterGlide()
{
	GlideDistanceCm = 0.f;
	// Keep horizontal momentum, start the sink from the current fall speed (PhysGlide eases it to the glide sink rate).
	SetMovementMode(MOVE_Custom, static_cast<uint8>(EDLCustomMovementMode::Glide));
}

void UDLTraversalMovementComponent::ForceFold(bool bUntilLanded)
{
	if (bUntilLanded)
	{
		bFoldLockUntilLanded = true;
	}
	bWantsToGlide = false;
	bDiveStrikeActive = false;
	if (IsGliding())
	{
		SetMovementMode(MOVE_Falling);
	}
	if (GetOwnerRole() == ROLE_Authority && !(PawnOwner && PawnOwner->IsLocallyControlled()))
	{
		ClientForceFold(bUntilLanded);
	}
}

void UDLTraversalMovementComponent::ClientForceFold_Implementation(bool bUntilLanded)
{
	ForceFold(bUntilLanded);
}

void UDLTraversalMovementComponent::ApplyGliderHit(bool bHeavy, bool bLightHitsIgnored)
{
	DeployLockRemaining = Flight().NoDeployAfterDamageSeconds;
	if (IsGliding())
	{
		if (bHeavy)
		{
			bFoldLockUntilLanded = true;
		}
		else if (!bLightHitsIgnored)
		{
			FoldLockRemaining = Flight().FoldOnHitSeconds;
		}
		if (bHeavy || !bLightHitsIgnored)
		{
			bDiveStrikeActive = false;
			SetMovementMode(MOVE_Falling);
		}
	}
	if (GetOwnerRole() == ROLE_Authority && !(PawnOwner && PawnOwner->IsLocallyControlled()))
	{
		ClientApplyGliderHit(bHeavy);
	}
}

void UDLTraversalMovementComponent::ClientApplyGliderHit_Implementation(bool bHeavy)
{
	ApplyGliderHit(bHeavy, GetGlider() ? GetGlider()->LightHitsIgnored() : false);
}

void UDLTraversalMovementComponent::StartDiveStrike(const FVector& TargetLocation)
{
	if (!IsGliding() || !UpdatedComponent)
	{
		return;
	}
	bDiveStrikeActive = true;
	DiveStrikeTarget = TargetLocation;
	DiveStrikeStartZ = UpdatedComponent->GetComponentLocation().Z;
}

void UDLTraversalMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);

	const bool bWasGliding = PreviousMovementMode == MOVE_Custom && PreviousCustomMode == static_cast<uint8>(EDLCustomMovementMode::Glide);
	const bool bNowGliding = IsGliding();

	if (bNowGliding && !bWasGliding)
	{
		SetGlidingTag(true);
		if (UDLGliderComponent* G = GetGlider()) G->HandleGlideStarted();
		OnGlideStateChanged.Broadcast(true);
	}
	else if (bWasGliding && !bNowGliding)
	{
		SetGlidingTag(false);
		bWantsToGlide = false;
		bWantsToDive = false;
		if (UDLGliderComponent* G = GetGlider()) G->HandleGlideEnded(GlideDistanceCm / M);
		// Folded in the air: the fall starts here (WORLD_PLAN: "counts as a fall from where it folded").
		if (MovementMode == MOVE_Falling)
		{
			if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(GetOwner()))
			{
				Fall->ResetFallStart();
			}
		}
		OnGlideStateChanged.Broadcast(false);
	}

	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking || DLMoveIsSwimming(this) || IsClimbing() || IsMantling())
	{
		bFoldLockUntilLanded = false;
		bWantsToGlide = false;
	}
}

void UDLTraversalMovementComponent::SetGlidingTag(bool bOn)
{
	if (bOn == bGlidingTagApplied)
	{
		return;
	}
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		// Loose tag set locally on every machine (movement mode replicates to simulated proxies), not replicated.
		if (bOn) ASC->AddLooseGameplayTag(DLTraversalTags::State_Gliding);
		else ASC->RemoveLooseGameplayTag(DLTraversalTags::State_Gliding);
		bGlidingTagApplied = bOn;
	}
}

// ============================================================================ Physics

void UDLTraversalMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (CustomMovementMode == static_cast<uint8>(EDLCustomMovementMode::Glide))
	{
		PhysGlide(DeltaTime, Iterations);
		return;
	}
	Super::PhysCustom(DeltaTime, Iterations);
}

void UDLTraversalMovementComponent::UpdateGroundDistance(bool bForce)
{
	if (!UpdatedComponent || !GetWorld())
	{
		return;
	}
	GroundTraceCooldown -= GetWorld()->GetDeltaSeconds();
	if (!bForce && GroundTraceCooldown > 0.f)
	{
		return;
	}
	GroundTraceCooldown = 0.1f;

	const FVector Start = UpdatedComponent->GetComponentLocation();
	const float HalfHeight = CharacterOwner ? CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const FVector End = Start - FVector(0, 0, GroundTraceMax_m * M + HalfHeight);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLGlideGround), false, CharacterOwner);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, UpdatedComponent->GetCollisionObjectType(), Params, FCollisionResponseParams::DefaultResponseParam))
	{
		CachedGroundDist_m = FMath::Max(0.f, (Start.Z - HalfHeight - Hit.ImpactPoint.Z) / M);
	}
	else
	{
		CachedGroundDist_m = 999.f;
	}
}

FVector UDLTraversalMovementComponent::ComputeWindDrift() const
{
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!Env || !UpdatedComponent)
	{
		return FVector::ZeroVector;
	}
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const FName Region = Env->GetRegionAt(Loc);
	const float Wind = FMath::Clamp(Env->GetRegionVisual(Region).Wind, 0.f, 1.f);
	if (Wind <= KINDA_SMALL_NUMBER)
	{
		return FVector::ZeroVector;
	}
	const FDLGliderFlightRow& F = Flight();
	float Mult = F.WindDriftMult;
	if (FDLTraversalUtil::ListContains(F.SandWeathers, Env->GetWeatherInRegion(Region)))
	{
		Mult *= F.SandDriftMult;
	}
	// Wind direction: per region, slowly turning with the game clock (same on server and client because both are replicated).
	// CRC of the lower-case name, not GetTypeHash(FName): an FName hash is a name-table index that differs per process.
	const float BaseYaw = static_cast<float>(FCrc::StrCrc32(*Region.ToString().ToLower()) % 360u);
	const float Yaw = BaseYaw + Env->GetTimeOfDayHours() * 7.5f;
	const FVector Dir = FRotator(0.f, Yaw, 0.f).Vector();
	return Dir * (Wind * Mult * F.MaxWindDrift_mps * M);
}

float UDLTraversalMovementComponent::ComputeUpdraftLift(float& OutTopZ) const
{
	OutTopZ = 0.f;
	const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this);
	return (Sub && UpdatedComponent) ? Sub->GetUpdraftLift(UpdatedComponent->GetComponentLocation(), OutTopZ) : 0.f;
}

void UDLTraversalMovementComponent::PhysGlide(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}
	if (!CharacterOwner || !UpdatedComponent)
	{
		return;
	}

	const FDLGliderFlightRow& F = Flight();
	const UDLGliderComponent* Glider = GetGlider();
	const float SpeedMult = Glider ? Glider->GetSpeedMult() : 1.f;
	const float TurnMult = Glider ? Glider->GetTurnMult() : 1.f;
	const float DrainMult = Glider ? Glider->GetStaminaDrainMult() : 1.f;

	// Weather sink (rain +10%)
	float SinkMult = 1.f;
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		if (FDLTraversalUtil::ListContains(F.RainWeathers, Env->GetWeatherAt(UpdatedComponent->GetComponentLocation())))
		{
			SinkMult = F.RainSinkMult;
		}
	}
	const FVector Wind = ComputeWindDrift();

	float RemainingTime = DeltaTime;
	while (RemainingTime >= MIN_TICK_TIME && Iterations < MaxSimulationIterations && IsGliding())
	{
		++Iterations;
		const float Dt = GetSimulationTimeStep(RemainingTime, Iterations);
		RemainingTime -= Dt;

		const FVector OldLocation = UpdatedComponent->GetComponentLocation();
		FVector HVel(Velocity.X, Velocity.Y, 0.f);
		FVector Heading = HVel.IsNearlyZero(10.f) ? UpdatedComponent->GetForwardVector().GetSafeNormal2D() : HVel.GetSafeNormal();
		float TargetH, TargetVz, HAccel;
		bool bDrainStamina = true;

		if (bDiveStrikeActive)
		{
			// Straight line at the target point, no stamina.
			const FVector ToTarget = DiveStrikeTarget - OldLocation;
			const FVector Dir = ToTarget.GetSafeNormal();
			Velocity = Dir * F.DiveStrikeSpeed_mps * M;
			bDrainStamina = false;
			TargetH = Velocity.Size2D();
			TargetVz = Velocity.Z;
			HAccel = 0.f;
		}
		else
		{
			// Steering: rotate the heading toward the input direction at TurnRate.
			const FVector InputDir = FVector(Acceleration.X, Acceleration.Y, 0.f).GetSafeNormal();
			if (!InputDir.IsNearlyZero())
			{
				const float MaxTurnDeg = F.TurnRate_degps * TurnMult * Dt;
				const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Heading, InputDir), -1.f, 1.f)));
				const float Cross = Heading.X * InputDir.Y - Heading.Y * InputDir.X;
				const float Step = FMath::Min(AngleDeg, MaxTurnDeg) * (Cross >= 0.f ? 1.f : -1.f);
				Heading = Heading.RotateAngleAxis(Step, FVector::UpVector).GetSafeNormal2D();
			}

			const bool bDive = bWantsToDive;
			const bool bFlare = !bDive && CachedGroundDist_m < F.FlareHeight_m;
			TargetH = (bDive ? F.DiveSpeed_mps : F.ForwardSpeed_mps) * SpeedMult * M;
			TargetVz = -(bDive ? F.DiveSinkRate_mps : F.SinkRate_mps) * SinkMult * M;
			if (bFlare)
			{
				TargetH *= F.FlareSpeedMult;
				TargetVz = -F.FlareSink_mps * M;
			}

			float TopZ = 0.f;
			const float Lift = bDive ? 0.f : ComputeUpdraftLift(TopZ);
			if (Lift > 0.f)
			{
				TargetVz = Lift;
				bDrainStamina = F.StaminaDrainInUpdraft > 0.f;
			}
			if (bDive && F.StaminaDrainDive <= 0.f)
			{
				bDrainStamina = false;
			}
			HAccel = F.Accel_mps2 * M * (bDive ? 2.f : 1.f);
		}

		if (!bDiveStrikeActive)
		{
			const float HSpeed = FMath::FInterpConstantTo(HVel.Size(), TargetH, Dt, HAccel);
			// Vertical eases at 15 m/s^2: opening at fall speed gives a short "catch", not a hard stop.
			const float Vz = FMath::FInterpConstantTo(Velocity.Z, TargetVz, Dt, 15.f * M);
			Velocity = Heading * HSpeed + FVector(0.f, 0.f, Vz);
		}

		// Stamina
		if (bDrainStamina)
		{
			const float Rate = bWantsToDive ? F.StaminaDrainDive : (FMath::Max(F.StaminaDrainPerSec, F.StaminaDrainInUpdraft));
			if (!(CharacterOwner && CharacterOwner->bClientUpdating)) { ConsumeStamina(Rate * DrainMult * Dt); }   // S4 #12: no drain on replayed moves
			if (Stamina <= 0.f)
			{
				SetMovementMode(MOVE_Falling);   // folds; fall starts here
				StartNewPhysics(RemainingTime, Iterations);
				return;
			}
		}

		// Move
		const FVector Delta = (Velocity + (bDiveStrikeActive ? FVector::ZeroVector : Wind)) * Dt;
		FHitResult Hit(1.f);
		SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);

		if (Hit.Time < 1.f)
		{
			if (IsValidLandingSpot(UpdatedComponent->GetComponentLocation(), Hit) || (bDiveStrikeActive && Hit.ImpactNormal.Z > 0.f))
			{
				RemainingTime += Dt * (1.f - Hit.Time);
				LandFromGlide(Hit, RemainingTime, Iterations);
				return;
			}
			HandleImpact(Hit, Dt, Delta);
			SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
			if (bDiveStrikeActive)
			{
				// Hit a wall or a pawn: impact here.
				RemainingTime += Dt * (1.f - Hit.Time);
				LandFromGlide(Hit, RemainingTime, Iterations);
				return;
			}
		}

		GlideDistanceCm += FVector::Dist2D(OldLocation, UpdatedComponent->GetComponentLocation());

		// Water: hand over to swimming (fall component reads the impact speed)
		if (IsInWater())
		{
			bDiveStrikeActive = false;
			SetMovementMode(MOVE_Swimming);
			StartNewPhysics(RemainingTime, Iterations);
			return;
		}
		// Water plugin rivers/lakes/sea (the prototype's custom Swim): fold at the surface, the prototype's
		// water check switches the falling hero to Swim on the next update.
		{
			float SurfaceZ = 0.f;
			const FVector Here = UpdatedComponent->GetComponentLocation();
			const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			if (QueryWaterSurface(Here, SurfaceZ) && SurfaceZ > Here.Z - HalfHeight)
			{
				bDiveStrikeActive = false;
				SetMovementMode(MOVE_Falling);
				StartNewPhysics(RemainingTime, Iterations);
				return;
			}
		}

		if (!HasValidData())
		{
			return;
		}
		if (!bDiveStrikeActive && Dt > 0.f)
		{
			// Velocity from what really happened (sliding along walls), without the wind.
			const FVector Moved = UpdatedComponent->GetComponentLocation() - OldLocation;
			if (Hit.Time < 1.f)
			{
				Velocity = (Moved / Dt) - Wind;
			}
		}
	}
}

void UDLTraversalMovementComponent::LandFromGlide(const FHitResult& Hit, float RemainingTime, int32 Iterations)
{
	if (bDiveStrikeActive)
	{
		const float Drop_m = FMath::Max(0.f, (DiveStrikeStartZ - UpdatedComponent->GetComponentLocation().Z) / M);
		LastDiveStrikeDrop_m = Drop_m;
		bDiveStrikeActive = false;
		// The ability (server) applies damage and, on a hit, cancels this landing's fall damage BEFORE Landed() runs.
		OnDiveStrikeImpact.Broadcast(Hit.ImpactPoint, Drop_m);
	}
	SetMovementMode(MOVE_Falling);   // fold (fall start = here, so a normal glide landing deals 0)
	ProcessLanded(Hit, RemainingTime, Iterations);
}

// ============================================================================ Stamina

bool UDLTraversalMovementComponent::ConsumeStamina(float Amount)
{
	if (Amount <= 0.f)
	{
		return true;
	}
	const bool bEnough = Stamina >= Amount;
	SetStaminaInternal(Stamina - Amount);
	StaminaRegenWait = StaminaRegenDelay;
	return bEnough;
}

void UDLTraversalMovementComponent::SetMaxStamina(float NewMax)
{
	MaxStamina = FMath::Max(1.f, NewMax);
	SetStaminaInternal(FMath::Min(Stamina, MaxStamina));
}

void UDLTraversalMovementComponent::SetStaminaInternal(float NewValue)
{
	const float Old = Stamina;
	Stamina = FMath::Clamp(NewValue, 0.f, MaxStamina);
	if (!FMath::IsNearlyEqual(Old, Stamina, 0.01f))
	{
		OnStaminaChanged.Broadcast(Stamina, MaxStamina);
	}
}

void UDLTraversalMovementComponent::TickStamina(float DeltaSeconds)
{
	if (IsGliding())
	{
		return; // drained inside PhysGlide
	}
	if (StaminaRegenWait > 0.f)
	{
		StaminaRegenWait -= DeltaSeconds;
		return;
	}
	if ((IsMovingOnGround() || DLMoveIsSwimming(this)) && Stamina < MaxStamina)
	{
		SetStaminaInternal(Stamina + StaminaRegenPerSec * DeltaSeconds);
	}
}

void UDLTraversalMovementComponent::OnRep_ServerStamina()
{
	// Owner keeps its own predicted value unless it drifted noticeably.
	if (FMath::Abs(ServerStamina - Stamina) > 5.f)
	{
		SetStaminaInternal(ServerStamina);
	}
}

void UDLTraversalMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!PawnOwner)
	{
		return;
	}
	const bool bAuthority = PawnOwner->HasAuthority();
	if (bAuthority || PawnOwner->IsLocallyControlled())
	{
		TickStamina(DeltaTime);
	}
	if (bAuthority)
	{
		ServerStaminaSendTimer -= DeltaTime;
		if (ServerStaminaSendTimer <= 0.f)
		{
			ServerStaminaSendTimer = 0.5f;
			ServerStamina = Stamina;
		}
	}
	// Simulated proxies: keep the gliding tag in sync with the replicated movement mode (OnMovementModeChanged runs there too,
	// this is only a safety net for late joiners).
	if (PawnOwner->GetLocalRole() == ROLE_SimulatedProxy && IsGliding() != static_cast<bool>(bGlidingTagApplied))
	{
		SetGlidingTag(IsGliding());
	}
}
