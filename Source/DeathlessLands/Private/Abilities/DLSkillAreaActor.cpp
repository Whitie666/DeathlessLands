#include "Abilities/DLSkillAreaActor.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLSkillCueLibrary.h"
#include "Components/SceneComponent.h"
#include "Particles/ParticleSystemComponent.h"	// UFXSystemComponent
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Engine/World.h"

ADLSkillAreaActor::ADLSkillAreaActor()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = false;
	SetNetUpdateFrequency(10.f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADLSkillAreaActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ADLSkillAreaActor, VisualSkill, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillAreaActor, VisualElement, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillAreaActor, Radius, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillAreaActor, bTrap, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillAreaActor, bWall, COND_InitialOnly);
}

void ADLSkillAreaActor::InitArea(const FDLSkillHitContext& InCtx, float InRadius, float InDuration, int32 InTicks, bool bInTrap, AActor* InFollow)
{
	Ctx = InCtx;
	Radius = FMath::Max(50.f, InRadius);
	Duration = FMath::Max(0.2f, InDuration);
	Ticks = FMath::Max(1, InTicks);
	bTrap = bInTrap;
	bWall = Ctx.Params.Kind == EDLSkillKind::Wall;
	Follow = InFollow;
	VisualSkill = Ctx.Params.Skill;
	VisualElement = Ctx.Params.Element;
	SetLifeSpan(Duration + 0.25f);
}

void ADLSkillAreaActor::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer && !VisualSkill.IsNone())
	{
		AreaFX = UDLSkillCueLibrary::SpawnSlotAttached(this, VisualSkill, bTrap ? TEXT("Aura") : TEXT("Area"), VisualElement, RootComponent, Radius / 300.f);
	}
	OnAreaStarted(Radius, Duration, bWall);
	if (!HasAuthority()) { return; }
	if (Follow.IsValid() && Follow.Get() == Ctx.SourceAvatar.Get())
	{
		AttachToActor(Follow.Get(), FAttachmentTransformRules::KeepWorldTransform); // auras ride on the caster
		Follow.Reset();
	}
	if (bTrap) { GetWorldTimerManager().SetTimer(TickTimer, this, &ADLSkillAreaActor::TrapCheck, 0.2f, true, 0.5f); }
	else { GetWorldTimerManager().SetTimer(TickTimer, this, &ADLSkillAreaActor::TickDamage, Duration / Ticks, true, 0.f); }
}

void ADLSkillAreaActor::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(TickTimer);
	if (AreaFX) { AreaFX->Deactivate(); AreaFX = nullptr; }
	Super::EndPlay(Reason);
}

void ADLSkillAreaActor::HitAll(float Mult)
{
	TArray<AActor*> Targets;
	const FVector C = GetActorLocation();
	if (bWall)
	{
		// Thin box along the actor's forward axis: length = 2*Radius, depth = 1.5 m.
		const FVector Axis = GetActorForwardVector();
		UDLSkillCombat::GatherTargetsAlongLine(this, Ctx.SourceAvatar.Get(), C - Axis * Radius, C + Axis * Radius, 150.f, Targets);
	}
	else
	{
		UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), C, Radius, Targets);
	}
	FDLSkillHitContext Hit = Ctx;
	Hit.Origin = C;
	Hit.DamageMult *= Mult;
	Hit.TickIndex = TicksDone;
	for (AActor* T : Targets) { UDLSkillCombat::ApplySkillHit(Hit, T, T->GetActorLocation()); }
}

void ADLSkillAreaActor::TickDamage()
{
	if (Follow.IsValid())
	{
		// "Chasing Storm": drift toward the target at 3 m/s.
		const FVector To = Follow->GetActorLocation() - GetActorLocation();
		SetActorLocation(GetActorLocation() + To.GetClampedToMaxSize2D(300.f * Duration / Ticks) * FVector(1, 1, 0));
	}
	if (Ctx.Params.Flags.HasTag(DLAbilityTags::Card_Flag_PullIn) && TicksDone == 0)
	{
		TArray<AActor*> Targets;
		UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), GetActorLocation(), Radius * 1.3f, Targets);
		for (AActor* T : Targets) { UDLSkillCombat::Displace(T, GetActorLocation(), FVector::Dist2D(T->GetActorLocation(), GetActorLocation()) * 0.7f, 80.f, true); }
	}
	HitAll(1.f);
	if (++TicksDone >= Ticks) { GetWorldTimerManager().ClearTimer(TickTimer); }
}

void ADLSkillAreaActor::TrapCheck()
{
	TArray<AActor*> Near;
	UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), GetActorLocation(), Radius * 0.5f, Near);
	if (Near.Num() == 0) { return; }
	GetWorldTimerManager().ClearTimer(TickTimer);
	HitAll(1.f);
	UDLSkillCombat::ExecuteCue(Ctx.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, Ctx.Params, GetActorLocation(), FVector::UpVector, nullptr, Radius / 300.f);
	SetLifeSpan(0.3f);
}
