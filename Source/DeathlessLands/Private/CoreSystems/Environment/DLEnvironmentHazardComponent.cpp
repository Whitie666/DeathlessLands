#include "CoreSystems/Environment/DLEnvironmentHazardComponent.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "CoreSystems/Environment/DLHeatSourceComponent.h"
#include "CoreSystems/Environment/DLEnvironmentGear.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "World/WorldTypes.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"

namespace DLHazard
{
	static const FName IndoorsTag(TEXT("DL.Indoors"));
}

UDLEnvironmentHazardComponent::UDLEnvironmentHazardComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 1.f;
	SetIsReplicatedByDefault(true);
}

void UDLEnvironmentHazardComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Only the owning player needs their own hazard UI.
	DOREPLIFETIME_CONDITION(UDLEnvironmentHazardComponent, Hazard, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLEnvironmentHazardComponent, Stacks, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLEnvironmentHazardComponent, bProtected, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLEnvironmentHazardComponent, bIndoors, COND_OwnerOnly);
}

void UDLEnvironmentHazardComponent::BeginPlay()
{
	Super::BeginPlay();
	// Pure server logic; clients just receive replicated values.
	SetComponentTickEnabled(GetOwner()->HasAuthority());
}

void UDLEnvironmentHazardComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
		{
			ClearAllStacks(ASC);
			SetProtectedTag(ASC, false);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UDLEnvironmentHazardComponent::OnRep_Stacks()
{
	OnHazardChanged.Broadcast(Hazard, Stacks);
}

// ---------------------------------------------------------------------------
// Tick (server, 1 Hz)
// ---------------------------------------------------------------------------

void UDLEnvironmentHazardComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!ASC || !Env) return;

	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();

	// Dead/downed heroes do not freeze further.
	if (const UDLDeathComponent* Death = UDLDeathComponent::FindFor(Owner))
	{
		if (!Death->IsAliveState()) { SetProtectedTag(ASC, false); return; }
	}

	const FName Region = Env->GetRegionAt(Owner->GetActorLocation());
	const float Strength = Env->GetExtremeStrengthInRegion(Region);
	const EDLHazardType EventHazard = Strength > 0.f ? Env->GetActiveHazardType() : EDLHazardType::None;
	const FDLActiveExtremeEvent Event = Env->GetExtremeEvent();

	// Achievement tracking: event ended or changed.
	const FName RunningEvent = (Event.IsValid() && Event.bRunning) ? Event.Event : NAME_None;
	if (TrackedEvent != RunningEvent)
	{
		FinishEventTracking();
		TrackedEvent = RunningEvent;
	}

	// Indoors is cheap to check and also used by other systems (rain sounds etc.)
	bIndoors = IsInIndoorVolume() || (EventHazard != EDLHazardType::None && TraceRoof());

	if (EventHazard == EDLHazardType::None)
	{
		bProtected = false;
		SetProtectedTag(ASC, false);
		// Out of the event (or region spared): stacks melt away.
		if (Stacks > 0)
		{
			DecayTimer += DeltaTime;
			if (DecayTimer >= S->HazardDecaySeconds) { DecayTimer = 0.f; RemoveStack(ASC); }
		}
		else if (Hazard != EDLHazardType::None)
		{
			SetHazardType(EDLHazardType::None, ASC);
		}
		return;
	}

	if (Hazard != EventHazard)
	{
		SetHazardType(EventHazard, ASC); // clears the other hazard's stacks
	}

	bProtected = (EventHazard == EDLHazardType::Freezing) ? CheckFreezingProtection(ASC) : CheckOverheatingProtection(ASC);
	SetProtectedTag(ASC, bProtected && !bIndoors);

	if (!bIndoors)
	{
		EventOutdoorSeconds += DeltaTime;
		if (bProtected) EventProtectedSeconds += DeltaTime;
	}

	if (bProtected)
	{
		StackTimer = 0.f;
		if (Stacks > 0)
		{
			DecayTimer += DeltaTime;
			if (DecayTimer >= S->HazardDecaySeconds) { DecayTimer = 0.f; RemoveStack(ASC); }
		}
	}
	else
	{
		DecayTimer = 0.f;
		StackTimer += DeltaTime * Strength; // x1.5 regions stack 1.5x faster
		if (StackTimer >= S->HazardStackSeconds)
		{
			StackTimer = 0.f;
			AddStack(ASC);
		}
	}
}

// ---------------------------------------------------------------------------
// Protection checks
// ---------------------------------------------------------------------------

bool UDLEnvironmentHazardComponent::CheckFreezingProtection(const UAbilitySystemComponent* ASC) const
{
	if (bIndoors) return true;

	const AActor* Owner = GetOwner();
	if (const IDLEnvironmentGear* Gear = Cast<IDLEnvironmentGear>(Owner))
	{
		if (Gear->HasTorchInHand() || Gear->GetWarmTraitTotal() >= 1.f) return true;
	}
	else if (ASC->HasMatchingGameplayTag(DLTags::Equipment_Hand_Torch) || ASC->HasMatchingGameplayTag(DLTags::Trait_Warm))
	{
		return true;
	}

	if (const UDLHeatSourceSubsystem* Heat = GetWorld()->GetSubsystem<UDLHeatSourceSubsystem>())
	{
		if (Heat->IsNearHeat(Owner->GetActorLocation())) return true;
	}
	return false;
}

bool UDLEnvironmentHazardComponent::CheckOverheatingProtection(const UAbilitySystemComponent* ASC) const
{
	if (bIndoors || IsInWater()) return true;

	const AActor* Owner = GetOwner();
	bool bChest = false;
	if (const IDLEnvironmentGear* Gear = Cast<IDLEnvironmentGear>(Owner))
	{
		bChest = Gear->HasChestCover();
	}
	else
	{
		bChest = ASC->HasMatchingGameplayTag(DLTags::Equipment_Slot_Chest) || ASC->HasMatchingGameplayTag(DLTags::Equipment_Slot_Coat);
	}
	if (!bChest) return true; // "Shirtless in the Sun"

	// Shade: one trace toward the sun (trees, roofs, the Ribs of the Fallen Titan...). At night there is no sun.
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		const FVector SunDir = Env->GetSunDirection();
		if (SunDir.Z <= 0.f) return true;
		return TraceSunBlocked(SunDir);
	}
	return false;
}

bool UDLEnvironmentHazardComponent::TraceRoof() const
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	const AActor* Owner = GetOwner();
	const FVector Start = Owner->GetActorLocation() + FVector(0, 0, 80.f);
	FHitResult Hit;
	FCollisionQueryParams P(SCENE_QUERY_STAT(DLRoofTrace), false, Owner);
	return GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + FVector(0, 0, S->RoofTraceLength), S->RoofTraceChannel, P);
}

bool UDLEnvironmentHazardComponent::TraceSunBlocked(const FVector& SunDir) const
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	const AActor* Owner = GetOwner();
	const FVector Start = Owner->GetActorLocation() + FVector(0, 0, 60.f); // chest height
	FHitResult Hit;
	FCollisionQueryParams P(SCENE_QUERY_STAT(DLSunTrace), false, Owner);
	return GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + SunDir * S->SunTraceLength, S->SunTraceChannel, P);
}

bool UDLEnvironmentHazardComponent::IsInIndoorVolume() const
{
	TArray<AActor*> Overlapping;
	GetOwner()->GetOverlappingActors(Overlapping);
	for (const AActor* A : Overlapping)
	{
		if (A && A->ActorHasTag(DLHazard::IndoorsTag)) return true;
	}
	return false;
}

bool UDLEnvironmentHazardComponent::IsInWater() const
{
	if (const ACharacter* C = Cast<ACharacter>(GetOwner()))
	{
		if (const UCharacterMovementComponent* M = C->GetCharacterMovement())
		{
			return M->IsInWater() || M->IsSwimming();
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// GAS
// ---------------------------------------------------------------------------

TSubclassOf<UGameplayEffect> UDLEnvironmentHazardComponent::GetStackEffect(EDLHazardType Type) const
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	switch (Type)
	{
	case EDLHazardType::Freezing:    return S->FreezingStackEffect.LoadSynchronous();
	case EDLHazardType::Overheating: return S->OverheatingStackEffect.LoadSynchronous();
	default: return nullptr;
	}
}

void UDLEnvironmentHazardComponent::SetHazardType(EDLHazardType NewType, UAbilitySystemComponent* ASC)
{
	ClearAllStacks(ASC);
	Hazard = NewType;
	StackTimer = DecayTimer = 0.f;
	OnHazardChanged.Broadcast(Hazard, Stacks);
}

void UDLEnvironmentHazardComponent::AddStack(UAbilitySystemComponent* ASC)
{
	const int32 Max = UDLCoreSystemsSettings::Get()->HazardMaxStacks;
	if (Stacks >= Max) return;
	if (TSubclassOf<UGameplayEffect> GE = GetStackEffect(Hazard))
	{
		// GE must stack AggregateByTarget with StackLimitCount = HazardMaxStacks.
		ASC->ApplyGameplayEffectToSelf(GE.GetDefaultObject(), 1.f, ASC->MakeEffectContext());
	}
	++Stacks;
	UpdateExposure(ASC);
	OnHazardChanged.Broadcast(Hazard, Stacks);
}

void UDLEnvironmentHazardComponent::RemoveStack(UAbilitySystemComponent* ASC)
{
	if (Stacks <= 0) return;
	if (TSubclassOf<UGameplayEffect> GE = GetStackEffect(Hazard))
	{
		ASC->RemoveActiveGameplayEffectBySourceEffect(GE, nullptr, 1);
	}
	--Stacks;
	UpdateExposure(ASC);
	OnHazardChanged.Broadcast(Hazard, Stacks);
}

void UDLEnvironmentHazardComponent::ClearAllStacks(UAbilitySystemComponent* ASC)
{
	if (Stacks > 0)
	{
		if (TSubclassOf<UGameplayEffect> GE = GetStackEffect(Hazard))
		{
			ASC->RemoveActiveGameplayEffectBySourceEffect(GE, nullptr, -1);
		}
	}
	Stacks = 0;
	UpdateExposure(ASC);
}

void UDLEnvironmentHazardComponent::UpdateExposure(UAbilitySystemComponent* ASC)
{
	const bool bWant = Stacks >= UDLCoreSystemsSettings::Get()->HazardMaxStacks;
	if (bWant && !ExposureHandle.IsValid())
	{
		if (TSubclassOf<UGameplayEffect> GE = UDLCoreSystemsSettings::Get()->ExposureDamageEffect.LoadSynchronous())
		{
			ExposureHandle = ASC->ApplyGameplayEffectToSelf(GE.GetDefaultObject(), 1.f, ASC->MakeEffectContext());
		}
		ASC->SetLooseGameplayTagCount(DLTags::State_Weather_Exposed, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	else if (!bWant && (ExposureHandle.IsValid() || ASC->HasMatchingGameplayTag(DLTags::State_Weather_Exposed)))
	{
		if (ExposureHandle.IsValid()) ASC->RemoveActiveGameplayEffect(ExposureHandle);
		ExposureHandle.Invalidate();
		ASC->SetLooseGameplayTagCount(DLTags::State_Weather_Exposed, 0, EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void UDLEnvironmentHazardComponent::SetProtectedTag(UAbilitySystemComponent* ASC, bool bOn)
{
	if (bOn == bProtectedTagOn || !ASC) return;
	bProtectedTagOn = bOn;
	ASC->SetLooseGameplayTagCount(DLTags::State_Weather_Protected, bOn ? 1 : 0, EGameplayTagReplicationState::TagAndCountToAll);
}

void UDLEnvironmentHazardComponent::FinishEventTracking()
{
	if (!TrackedEvent.IsNone() && EventOutdoorSeconds > 60.f)
	{
		const float Frac = EventProtectedSeconds / EventOutdoorSeconds;
		if (Frac >= UDLCoreSystemsSettings::Get()->AchievementProtectedFraction)
		{
			FName Achievement;
			if (const UDataTable* T = UDLCoreSystemsSettings::Get()->ExtremeEventsTable.LoadSynchronous())
			{
				if (const FExtremeEventsRow* Row = T->FindRow<FExtremeEventsRow>(TrackedEvent, TEXT("Achievement"), false))
				{
					Achievement = Row->Achievement;
				}
			}
			OnExtremeEventSurvived.Broadcast(TrackedEvent, Achievement);
		}
	}
	EventOutdoorSeconds = EventProtectedSeconds = 0.f;
}
