#include "Traversal/DLFallDamageComponent.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLTraversalWorld.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Abilities/DLCurses.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"

namespace
{
	constexpr float CmPerM = 100.f;
	constexpr float LethalPct = 10.f; // 1000% max HP

	const FDLFallTuningRow& Tuning()
	{
		static const FDLFallTuningRow Default;
		const UDLTraversalSettings* S = UDLTraversalSettings::Get();
		if (const UDataTable* T = S->FallTuningTable.LoadSynchronous())
		{
			if (const FDLFallTuningRow* Row = T->FindRow<FDLFallTuningRow>(S->FallTuningRow, TEXT("FallTuning"), false))
			{
				return *Row;
			}
		}
		return Default;
	}

	void GetBands(TArray<FDLFallBandRow>& Out)
	{
		Out.Reset();
		if (const UDataTable* T = UDLTraversalSettings::Get()->FallBandTable.LoadSynchronous())
		{
			T->ForeachRow<FDLFallBandRow>(TEXT("FallBands"), [&Out](const FName&, const FDLFallBandRow& Row) { Out.Add(Row); });
		}
		if (Out.Num() == 0)
		{
			// Built-in copy of DT_FallBands (WORLD_PLAN 13) so a missing table never makes falls harmless.
			auto Add = [&Out](float From, float To, float Pct, float Roll, float Stagger, float Cripple)
			{
				FDLFallBandRow R; R.FromHeight_m = From; R.ToHeight_m = To; R.MaxHPPct = Pct; R.RollDamageMult = Roll; R.StaggerSeconds = Stagger; R.CrippleSeconds = Cripple;
				Out.Add(R);
			};
			Add(0, 4, 0, 0, 0, 0);
			Add(4, 8, 10, 0, 0, 0);
			Add(8, 15, 35, 0.5f, 1.5f, 0);
			Add(15, 22, 70, 0.75f, 0, 3);
			Add(22, 28, 100, 1, 0, 3);
			Add(28, 99999, 999, 1, 0, 0);
		}
		Out.Sort([](const FDLFallBandRow& A, const FDLFallBandRow& B) { return A.FromHeight_m < B.FromHeight_m; });
	}
}

UDLFallDamageComponent::UDLFallDamageComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(false);
}

UDLFallDamageComponent* UDLFallDamageComponent::FindFor(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UDLFallDamageComponent>() : nullptr;
}

void UDLFallDamageComponent::BeginPlay()
{
	Super::BeginPlay();
	Char = Cast<ACharacter>(GetOwner());
	if (ACharacter* C = Char.Get())
	{
		C->LandedDelegate.AddDynamic(this, &UDLFallDamageComponent::HandleLanded);
		C->MovementModeChangedDelegate.AddDynamic(this, &UDLFallDamageComponent::HandleMovementModeChanged);
		// HUD height indicator: local player only, checked in the tick (BeginPlay runs before possession in solo / listen).
		SetComponentTickEnabled(GetNetMode() != NM_DedicatedServer);
	}
}

void UDLFallDamageComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ACharacter* C = Char.Get())
	{
		C->LandedDelegate.RemoveDynamic(this, &UDLFallDamageComponent::HandleLanded);
		C->MovementModeChangedDelegate.RemoveDynamic(this, &UDLFallDamageComponent::HandleMovementModeChanged);
	}
	Super::EndPlay(Reason);
}

// ============================================================================ Maths

float UDLFallDamageComponent::ComputeDamagePct(float Height_m, FDLFallBandRow* OutBand)
{
	TArray<FDLFallBandRow> Bands;
	GetBands(Bands);
	float PrevMax = 0.f;
	for (const FDLFallBandRow& B : Bands)
	{
		if (Height_m < B.ToHeight_m)
		{
			if (OutBand) *OutBand = B;
			if (B.MaxHPPct >= 999.f)
			{
				return LethalPct;
			}
			const float Span = FMath::Max(0.01f, B.ToHeight_m - B.FromHeight_m);
			const float T = FMath::Clamp((Height_m - B.FromHeight_m) / Span, 0.f, 1.f);
			return FMath::Lerp(PrevMax, B.MaxHPPct, T) / 100.f;
		}
		PrevMax = B.MaxHPPct >= 999.f ? 100.f : B.MaxHPPct;
	}
	if (OutBand && Bands.Num() > 0) *OutBand = Bands.Last();
	return LethalPct;
}

float UDLFallDamageComponent::ApplyLandingRules(float RawHeight_m, bool bWater, float WaterDepth_m, bool bSoftLanding, float SnowAmount, bool& bOutForceLethal)
{
	const FDLFallTuningRow& T = Tuning();
	bOutForceLethal = false;
	float H = RawHeight_m;
	if (bWater)
	{
		if (WaterDepth_m >= T.DeepWaterMinDepth_m)
		{
			if (H <= T.DeepWaterSafeHeight_m) return -1.f;        // dive: safe to 45 m
			if (H > T.DeepWaterLethalHeight_m) { bOutForceLethal = true; return H; }
			return H - T.DeepWaterHeightOffset_m;                 // 45-70 m: table at height - 40
		}
		if (WaterDepth_m >= 1.f)
		{
			H *= T.ShallowWaterHeightMult;                        // 1-3 m deep: x0.7
		}
		return H;
	}
	if (bSoftLanding && H <= T.SoftLandingSafeHeight_m)
	{
		return -1.f;
	}
	if (SnowAmount > T.SnowThreshold)
	{
		H *= T.SnowHeightMult;
	}
	return H;
}

// ============================================================================ Events

void UDLFallDamageComponent::ResetFallStart()
{
	if (const ACharacter* C = Char.Get())
	{
		FallStartZ = C->GetActorLocation().Z;
		bTrackingFall = true;
	}
}

void UDLFallDamageComponent::HandleMovementModeChanged(ACharacter* Character, EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	const UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Move)
	{
		return;
	}
	const bool bPrevGlide = PrevMovementMode == MOVE_Custom && PreviousCustomMode == static_cast<uint8>(EDLCustomMovementMode::Glide);
	const EMovementMode Now = Move->MovementMode;

	if (Now == MOVE_Falling)
	{
		ResetFallStart();
		LeftGlideFrame = bPrevGlide ? GFrameCounter : 0;
	}
	else if (Now == MOVE_Custom && DLMoveIsSwimming(Move) && (PrevMovementMode == MOVE_Falling || bPrevGlide))
	{
		// The prototype swims in MOVE_Custom/Swim (Water plugin bodies). It clamps Velocity.Z to -350 before the mode
		// change, so only the dropped height counts here (water rules: shallow x0.7, deep safe to 45 m, lethal above 70 m).
		const float Drop = bTrackingFall ? (FallStartZ - Character->GetActorLocation().Z) / CmPerM : 0.f;
		bTrackingFall = false;
		Resolve(FMath::Max(0.f, Drop), true, TraceWaterDepth_m(), nullptr);
	}
	else if (Now == MOVE_Custom)
	{
		// A wall grab or ledge catch (prototype Climb / Mantle) cuts a fall short: the drop so far still counts. Velocity
		// is already zero here, so use the tracked height (an air dodge zeroes the fall speed before a grab).
		const bool bNowGlide = Move->CustomMovementMode == static_cast<uint8>(EDLCustomMovementMode::Glide);
		if (!bNowGlide && PrevMovementMode == MOVE_Falling && bTrackingFall)
		{
			const float Drop = (FallStartZ - Character->GetActorLocation().Z) / CmPerM;
			bTrackingFall = false;
			Resolve(FMath::Max(0.f, Drop), false, 0.f, nullptr);
			return;
		}
		bTrackingFall = false; // gliding: no fall in progress
	}
	else if (Now == MOVE_Swimming && (PrevMovementMode == MOVE_Falling || bPrevGlide))
	{
		const float Vz = FMath::Max(0.f, -Move->Velocity.Z) / CmPerM;
		const float G = FMath::Max(1.f, FMath::Abs(Move->GetGravityZ()) / CmPerM);
		const float SpeedHeight = (Vz * Vz) / (2.f * G);
		const float Drop = bTrackingFall ? (FallStartZ - Character->GetActorLocation().Z) / CmPerM : 0.f;
		bTrackingFall = false;
		Resolve(FMath::Max(Drop, bPrevGlide ? 0.f : SpeedHeight), true, TraceWaterDepth_m(), nullptr);
	}
	else if (Now != MOVE_Walking && Now != MOVE_NavWalking)
	{
		bTrackingFall = false; // flying / none
	}
}

void UDLFallDamageComponent::HandleLanded(const FHitResult& Hit)
{
	ACharacter* C = Char.Get();
	const UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr;
	if (!Move)
	{
		return;
	}

	float Raw = 0.f;
	UDLTraversalMovementComponent* TMove = Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement());
	const float DiveDrop = TMove ? TMove->ConsumeLastDiveStrikeDrop_m() : -1.f;
	if (DiveDrop >= 0.f)
	{
		Raw = DiveDrop;                                   // dive strike: the real drop (a hit cancels it below)
	}
	else if (LeftGlideFrame == GFrameCounter)
	{
		Raw = 0.f;                                        // open glider touched down: impact speed of a glide = no damage
	}
	else
	{
		const float Vz = FMath::Max(0.f, -Move->Velocity.Z) / CmPerM;
		const float G = FMath::Max(1.f, FMath::Abs(Move->GetGravityZ()) / CmPerM);
		const float SpeedHeight = (Vz * Vz) / (2.f * G); // catches knock-ups and launches
		const float Drop = bTrackingFall ? (FallStartZ - C->GetActorLocation().Z) / CmPerM : 0.f;
		Raw = FMath::Max(Drop, SpeedHeight);
	}
	bTrackingFall = false;
	LeftGlideFrame = 0;
	Resolve(Raw, false, 0.f, &Hit);
}

// ============================================================================ Resolve

void UDLFallDamageComponent::Resolve(float RawHeight_m, bool bWater, float WaterDepth_m, const FHitResult* GroundHit)
{
	ACharacter* C = Char.Get();
	if (!C)
	{
		return;
	}
	const FDLFallTuningRow& T = Tuning();
	const bool bAuthority = C->HasAuthority();

	FDLFallResult R;
	R.RawHeight_m = RawHeight_m;
	R.bWater = bWater;
	R.bSoftLanding = !bWater && IsSoftLanding(GroundHit);

	bool bForceLethal = false;
	const float H = ApplyLandingRules(RawHeight_m, bWater, WaterDepth_m, R.bSoftLanding, bWater ? 0.f : GetSnowAmountHere(), bForceLethal);
	R.Height_m = FMath::Max(0.f, H);

	FDLFallBandRow Band;
	float Pct = (H < 0.f) ? 0.f : ComputeDamagePct(H, &Band);
	if (bForceLethal) Pct = LethalPct;

	// Landing roll (Dodge within 0.25 s before impact)
	UDLTraversalMovementComponent* TMove = Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement());
	if (!bWater && Pct > 0.f && Pct < LethalPct && TMove && TMove->GetTimeSinceRollArmed() <= T.LandingRollWindow_s && Band.RollDamageMult < 1.f)
	{
		R.bRolled = true;
		Pct *= Band.RollDamageMult;
	}

	R.StaggerSeconds = R.bRolled ? 0.f : Band.StaggerSeconds;
	R.CrippleSeconds = Band.CrippleSeconds;

	// Rider: mount takes it first, rider takes 50% (DT_FallRules); pets can't be hurt, so the mount gets spooked instead.
	UDLMountComponent* Mount = UDLMountComponent::FindFor(C);
	if (Mount && Mount->IsMounted() && Pct > 0.f)
	{
		R.bMounted = true;
		Pct *= T.RiderDamageShare;
		if (bAuthority)
		{
			Mount->ServerSpook(T.MountSpookSeconds);
		}
	}

	if (bCancelNext)
	{
		Pct = 0.f;
		R.StaggerSeconds = R.CrippleSeconds = 0.f;
		bCancelNext = false;
	}
	// Feather Bones curse: no fall damage (forced-lethal landings such as kill volumes still kill).
	if (!bForceLethal && Pct > 0.f && DLCurses::IgnoresFallDamage(C))
	{
		Pct = 0.f;
		R.StaggerSeconds = R.CrippleSeconds = 0.f;
	}
	// Equipped title bonus Title.Effect.NoFallDamage (social pack): same rule as the curse.
	static const FGameplayTag NoFallTitleTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Title.Effect.NoFallDamage")), false);
	if (!bForceLethal && Pct > 0.f && NoFallTitleTag.IsValid())
	{
		const UAbilitySystemComponent* TitleASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(C);
		if (TitleASC && TitleASC->HasMatchingGameplayTag(NoFallTitleTag))
		{
			Pct = 0.f;
			R.StaggerSeconds = R.CrippleSeconds = 0.f;
		}
	}
	if (Pct >= 1.f && LethalSaves > 0)
	{
		--LethalSaves;          // Featherfall Charm
		Pct = 0.f;
		R.StaggerSeconds = R.CrippleSeconds = 0.f;
	}
	if (Pct <= 0.f)
	{
		R.StaggerSeconds = R.CrippleSeconds = 0.f;
	}
	R.DamagePct = Pct;
	R.bLethal = Pct >= 1.f;

	if (UDLTraversalSettings::Get()->bLogFalls)
	{
		UE_LOG(LogDLTraversal, Log, TEXT("%s fall raw %.1f m eff %.1f m water=%d soft=%d roll=%d mounted=%d -> %.0f%% max HP"),
			*C->GetName(), R.RawHeight_m, R.Height_m, R.bWater, R.bSoftLanding, R.bRolled, R.bMounted, R.DamagePct * 100.f);
	}

	if (bAuthority && bApplyDamage)
	{
		ApplyEffects(R);
	}
	if (R.bRolled)
	{
		OnLandingRoll.Broadcast(R);
		if (bAuthority)
		{
			if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(C))
			{
				FGameplayEventData Ev;
				Ev.EventTag = DLTraversalTags::Event_LandingRoll;
				Ev.Instigator = C;
				Ev.EventMagnitude = R.Height_m;
				ASC->HandleGameplayEvent(Ev.EventTag, &Ev);
			}
		}
	}
	if (RawHeight_m > 4.f)
	{
		OnFallLanded.Broadcast(R);
	}
}

void UDLFallDamageComponent::ApplyEffects(const FDLFallResult& R)
{
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!ASC)
	{
		return;
	}
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();
	// R5: GrantedTag / bDuration: the native stagger / cripple GEs (DLTraversalEffects.h) get their state tag and
	// duration on the spec here; a BP GE that already grants the tag is unaffected (the tag is counted once more).
	auto Apply = [ASC](const TSoftClassPtr<UGameplayEffect>& EffectClass, FGameplayTag DataTag, float Value, FGameplayTag GrantedTag, bool bDuration)
	{
		if (TSubclassOf<UGameplayEffect> Cls = EffectClass.LoadSynchronous())
		{
			FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
			Ctx.AddSourceObject(ASC->GetOwner());
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Cls, 1.f, Ctx);
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DataTag, Value);
				if (GrantedTag.IsValid()) { Spec.Data->DynamicGrantedTags.AddTag(GrantedTag); }
				if (bDuration && Cls.GetDefaultObject()->DurationPolicy == EGameplayEffectDurationType::HasDuration) { Spec.Data->SetDuration(Value, true); }
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
		}
	};

	if (R.DamagePct > 0.f)
	{
		if (S->FallDamageEffect.IsNull())
		{
			UE_LOG(LogDLTraversal, Warning, TEXT("FallDamageEffect not set in Project Settings > DeathlessLands Traversal: no fall damage applied."));
		}
		Apply(S->FallDamageEffect, DLTraversalTags::Data_FallDamagePct, R.DamagePct, FGameplayTag(), false);
	}
	if (R.StaggerSeconds > 0.f && !R.bLethal)
	{
		Apply(S->FallStaggerEffect, DLTraversalTags::Data_Seconds, R.StaggerSeconds, DLTraversalTags::State_FallStagger, true);
	}
	if (R.CrippleSeconds > 0.f && !R.bLethal)
	{
		Apply(S->FallCrippleEffect, DLTraversalTags::Data_Seconds, R.CrippleSeconds, DLTraversalTags::State_FallCripple, true);
	}
}

// ============================================================================ Helpers

float UDLFallDamageComponent::TraceWaterDepth_m() const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return 0.f;
	}
	const FVector Start = Owner->GetActorLocation();
	const FVector End = Start - FVector(0, 0, 100.f * CmPerM);
	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLWaterDepth), true, Owner);
	World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	for (const FHitResult& H : Hits)
	{
		const AActor* A = H.GetActor();
		// Skip the water surface itself (Water plugin bodies / any actor tagged Water).
		if (A && (A->ActorHasTag(TEXT("Water")) || A->GetClass()->GetName().Contains(TEXT("WaterBody"))))
		{
			continue;
		}
		return (Start.Z - H.ImpactPoint.Z) / CmPerM;
	}
	return 100.f; // no bottom within 100 m: deep
}

bool UDLFallDamageComponent::IsSoftLanding(const FHitResult* GroundHit) const
{
	const FName Tag = Tuning().SoftLandingTag;
	if (GroundHit)
	{
		if (const AActor* A = GroundHit->GetActor(); A && A->ActorHasTag(Tag)) return true;
		if (const UPrimitiveComponent* P = GroundHit->GetComponent(); P && P->ComponentHasTag(Tag)) return true;
	}
	if (const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this))
	{
		return GetOwner() && Sub->GetRulesAt(GetOwner()->GetActorLocation()).bSoftLanding;
	}
	return false;
}

float UDLFallDamageComponent::GetSnowAmountHere() const
{
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	return (Env && GetOwner()) ? Env->GetSnowAmount(Env->GetRegionAt(GetOwner()->GetActorLocation())) : 0.f;
}

void UDLFallDamageComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ACharacter* C = Char.Get();
	if (!C || !C->IsLocallyControlled() || !C->IsPlayerControlled())
	{
		return;
	}
	const UDLTraversalMovementComponent* Move = Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement());
	EDLHeightWarning NewWarning = EDLHeightWarning::None;
	float Height = 0.f;
	if (Move && (Move->IsFalling() || Move->IsGliding()))
	{
		const FDLFallTuningRow& T = Tuning();
		Height = Move->GetHeightAboveGround_m();
		if (Height >= 999.f) Height = 0.f;
		if (Height >= T.HeightIndicatorRed_m) NewWarning = EDLHeightWarning::Red;
		else if (Height >= T.HeightIndicatorOrange_m) NewWarning = EDLHeightWarning::Orange;
		else if (Height >= T.HeightIndicatorMin_m) NewWarning = EDLHeightWarning::White;
	}
	if (NewWarning != Warning)
	{
		Warning = NewWarning;
		OnHeightWarningChanged.Broadcast(Warning, Height);
	}
}
