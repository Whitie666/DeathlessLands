#include "Breach/DLTownDefense.h"

#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLTown.h"
#include "Breach/DLWorldEventsPlayerComponent.h"
#include "AI/DLEnemyBrainComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "NavAreas/NavArea_Obstacle.h"

DECLARE_CYCLE_STAT(TEXT("DL Defense Pulse"), STAT_DLDefensePulse, STATGROUP_Game);

namespace
{
	const FGameplayTag& TagDamage() { static const FGameplayTag T = FGameplayTag::RequestGameplayTag(TEXT("Data.Defense.Damage")); return T; }
	const FGameplayTag& TagSlow()   { static const FGameplayTag T = FGameplayTag::RequestGameplayTag(TEXT("Data.Defense.Slow")); return T; }
	const FGameplayTag& TagHeal()   { static const FGameplayTag T = FGameplayTag::RequestGameplayTag(TEXT("Data.Defense.Heal")); return T; }
	const FGameplayTag& TagDuration() { static const FGameplayTag T = FGameplayTag::RequestGameplayTag(TEXT("Data.Defense.Duration")); return T; }

	double ServerTime(const UWorld* W)
	{
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : (W ? W->GetTimeSeconds() : 0.0);
	}
}

ADLTownDefense::ADLTownDefense()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;
	PrimaryActorTick.bStartWithTickEnabled = false;   // the server enables it in Setup
	bReplicates = true;
	SetNetUpdateFrequency(2.f);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	// Barricade only: a box that blocks pawns and marks the navmesh as an obstacle (raiders path around
	// it or, if it closes the road, walk up and smash it: PickStructure prefers defences in the way).
	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	Blocker->SetupAttachment(Root);
	Blocker->SetBoxExtent(FVector(200.f, 40.f, 120.f));
	Blocker->SetRelativeLocation(FVector(0, 0, 120.f));
	Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Blocker->SetCanEverAffectNavigation(false);
	Blocker->SetAreaClassOverride(UNavArea_Obstacle::StaticClass());
	Blocker->bDynamicObstacle = true;

	RaidTarget = CreateDefaultSubobject<UDLRaidTargetComponent>(TEXT("RaidTarget"));
	RaidTarget->AttackRadius_m = 2.5f;
	RaidTarget->Priority = 1.f;
}

void ADLTownDefense::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ADLTownDefense, Row, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLTownDefense, Quality, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLTownDefense, BehaviourKind, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLTownDefense, Range_cm, COND_InitialOnly);
	DOREPLIFETIME(ADLTownDefense, ExpireServerTime);
	DOREPLIFETIME(ADLTownDefense, TotalLifetime);
}

void ADLTownDefense::Setup(FName InRow, const FDLTownDefenseRow& InNumbers, const FDLDefenseBehaviourRow& InBehaviour, APawn* InOwnerPawn,
	UDLWorldEventsPlayerComponent* InPlacer, int32 InQuality, int32 InCrafterLevel)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	Row = InRow;
	Numbers = InNumbers;
	Behaviour = InBehaviour;
	BehaviourKind = InBehaviour.Behaviour;
	OwnerPawn = InOwnerPawn;
	Placer = InPlacer;
	Quality = FMath::Clamp(InQuality, 0, 3);
	CrafterLevel = FMath::Max(1, InCrafterLevel);

	const float QBonus = S->QualityBonus.IsValidIndex(Quality) ? S->QualityBonus[Quality] : 0.f;
	const float LevelMult = 1.f + S->DefenseScalePerCrafterLevel * CrafterLevel;
	Damage = Numbers.BaseDamage * LevelMult * (1.f + QBonus);
	Range_cm = FMath::Max(50.f, Numbers.Radius_m * 100.f);
	TriggersLeft = Numbers.Triggers;
	RaidTarget->InitHP(FMath::Max(50.f, Numbers.BaseHP * LevelMult));
	RaidTarget->OnTargetStateChanged.AddUniqueDynamic(this, &ThisClass::HandleTargetState);

	const UWorld* W = GetWorld();
	if (Numbers.Duration_s > 0.f)
	{
		TotalLifetime = Numbers.Duration_s * (1.f + QBonus);
		ExpireAt = W->GetTimeSeconds() + TotalLifetime;
		ExpireServerTime = ServerTime(W) + TotalLifetime;
	}
	if (Behaviour.bBlocksPath)
	{
		Blocker->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Blocker->SetCanEverAffectNavigation(true);   // needs a navmesh with runtime generation (see README)
	}
	NextPulse = W->GetTimeSeconds() + 0.5;
	SetActorTickEnabled(HasAuthority() && (BehaviourKind != EDLDefenseBehaviour::Blocker || ExpireAt > 0.0));
}

float ADLTownDefense::GetLifeFraction() const
{
	if (TotalLifetime <= 0.f || ExpireServerTime <= 0.0) { return 1.f; }
	return FMath::Clamp(static_cast<float>((ExpireServerTime - ServerTime(GetWorld())) / TotalLifetime), 0.f, 1.f);
}

void ADLTownDefense::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || bBroken) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	if (ExpireAt > 0.0 && Now >= ExpireAt) { Break(); return; }
	if (BehaviourKind == EDLDefenseBehaviour::Blocker) { return; }
	if (Now >= NextPulse)
	{
		// Traps check often (they react to footsteps); everything else on its interval.
		const float Interval = BehaviourKind == EDLDefenseBehaviour::Trap ? 0.2f : FMath::Max(0.2f, Numbers.Interval_s);
		NextPulse = Now + Interval;
		Pulse();
	}
}

void ADLTownDefense::Pulse()
{
	SCOPE_CYCLE_COUNTER(STAT_DLDefensePulse);
	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Me = GetActorLocation();
	const int32 MaxTargets = FMath::Max(1, Behaviour.MaxTargets);
	TArray<FVector_NetQuantize> Hits;

	switch (BehaviourKind)
	{
	case EDLDefenseBehaviour::Trap:
	{
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		for (APawn* E : Enemies)
		{
			double& Ready = TrapCooldown.FindOrAdd(E);
			if (Now < Ready) { continue; }
			Ready = Now + 1.0;
			ApplyDamage(E, Damage, Behaviour.SlowFrac > 0.f);
			Hits.Add(E->GetActorLocation());
			if (TriggersLeft > 0 && --TriggersLeft == 0) { break; }
		}
		break;
	}
	case EDLDefenseBehaviour::Shooter:
	{
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		Enemies.Sort([&Me](const APawn& A, const APawn& B) { return FVector::DistSquared(A.GetActorLocation(), Me) < FVector::DistSquared(B.GetActorLocation(), Me); });
		for (int32 i = 0; i < FMath::Min(MaxTargets, Enemies.Num()); ++i) { ApplyDamage(Enemies[i], Damage, false); Hits.Add(Enemies[i]->GetActorLocation()); }
		break;
	}
	case EDLDefenseBehaviour::ConeSpray:
	{
		// Turns to face the nearest enemy, then hits everything in the cone.
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		if (Enemies.IsEmpty()) { break; }
		APawn* Nearest = Enemies[0];
		for (APawn* E : Enemies) { if (FVector::DistSquared(E->GetActorLocation(), Me) < FVector::DistSquared(Nearest->GetActorLocation(), Me)) { Nearest = E; } }
		const FVector Fwd = (Nearest->GetActorLocation() - Me).GetSafeNormal2D();
		SetActorRotation(Fwd.Rotation());
		const float CosHalf = FMath::Cos(FMath::DegreesToRadians(Behaviour.ConeHalfAngle_deg > 0.f ? Behaviour.ConeHalfAngle_deg : 30.f));
		int32 N = 0;
		for (APawn* E : Enemies)
		{
			if (FVector::DotProduct((E->GetActorLocation() - Me).GetSafeNormal2D(), Fwd) >= CosHalf && N++ < FMath::Max(MaxTargets, 8))
			{
				ApplyDamage(E, Damage, false);
				Hits.Add(E->GetActorLocation());
			}
		}
		break;
	}
	case EDLDefenseBehaviour::SlowAura:
	case EDLDefenseBehaviour::PoisonCloud:
	{
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		for (APawn* E : Enemies)
		{
			ApplyDamage(E, Damage, BehaviourKind == EDLDefenseBehaviour::SlowAura || Behaviour.SlowFrac > 0.f);
		}
		if (!Enemies.IsEmpty()) { Hits.Add(Me); }   // one cue at the totem: the cloud / frost ring
		break;
	}
	case EDLDefenseBehaviour::ChainZap:
	{
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		FVector From = Me;
		const float Hop = 600.f;   // 6 m between links
		for (int32 Link = 0; Link < MaxTargets && Enemies.Num() > 0; ++Link)
		{
			int32 Best = INDEX_NONE;
			float BestD = Link == 0 ? FMath::Square(Range_cm) : FMath::Square(Hop);
			for (int32 i = 0; i < Enemies.Num(); ++i)
			{
				const float D = FVector::DistSquared(Enemies[i]->GetActorLocation(), From);
				if (D <= BestD) { BestD = D; Best = i; }
			}
			if (Best == INDEX_NONE) { break; }
			APawn* E = Enemies[Best];
			ApplyDamage(E, Damage * FMath::Pow(0.85f, Link), false);   // -15% per jump (guess)
			Hits.Add(E->GetActorLocation());
			From = E->GetActorLocation();
			Enemies.RemoveAtSwap(Best);
		}
		break;
	}
	case EDLDefenseBehaviour::HealAura:
	{
		TArray<AActor*> Friends;
		GatherFriends(Range_cm, Friends);
		const float Frac = FMath::Max(0.f, Behaviour.HealFracPerSec) * FMath::Max(0.2f, Numbers.Interval_s);
		for (AActor* F : Friends) { ApplyHeal(F, Frac); }
		if (!Friends.IsEmpty()) { Hits.Add(Me); }
		break;
	}
	case EDLDefenseBehaviour::Artillery:
	{
		// Shell the densest group in range.
		TArray<APawn*> Enemies;
		GatherEnemies(Range_cm, Enemies);
		if (Enemies.IsEmpty()) { break; }
		const float Splash2 = FMath::Square(FMath::Max(100.f, Behaviour.AoERadius_m * 100.f));
		APawn* Best = nullptr;
		int32 BestCount = -1;
		for (APawn* A : Enemies)
		{
			int32 C = 0;
			for (APawn* B : Enemies) { if (FVector::DistSquared(A->GetActorLocation(), B->GetActorLocation()) <= Splash2) { ++C; } }
			if (C > BestCount) { BestCount = C; Best = A; }
		}
		const FVector Impact = Best->GetActorLocation();
		SetActorRotation((Impact - Me).GetSafeNormal2D().Rotation());
		for (APawn* E : Enemies)
		{
			if (FVector::DistSquared(E->GetActorLocation(), Impact) <= Splash2) { ApplyDamage(E, Damage, false); }
		}
		Hits.Add(Impact);
		break;
	}
	default:
		break;
	}

	if (Hits.Num() > 0) { MulticastFired(Hits); }
	if (BehaviourKind == EDLDefenseBehaviour::Trap && Numbers.Triggers > 0 && TriggersLeft <= 0) { Break(); }

	// Forget trap cooldowns of pawns that are gone.
	for (auto It = TrapCooldown.CreateIterator(); It; ++It) { if (!It.Key().IsValid() || It.Value() < Now - 5.0) { It.RemoveCurrent(); } }
}

void ADLTownDefense::GatherEnemies(float Radius_cm, TArray<APawn*>& Out) const
{
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams Obj(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLDefenseEnemies), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, GetActorLocation(), FQuat::Identity, Obj, FCollisionShape::MakeSphere(Radius_cm), Params);
	for (const FOverlapResult& O : Overlaps)
	{
		APawn* P = Cast<APawn>(O.GetActor());
		if (!P || Out.Contains(P)) { continue; }
		const UDLEnemyBrainComponent* Brain = P->FindComponentByClass<UDLEnemyBrainComponent>();
		if (!Brain || Brain->GetAIState() == EDLEnemyAIState::Dead) { continue; }
		// Only hostile monsters (raiders, Breach spawn, aggressive mobs), never passive wildlife.
		if (Brain->GetDisposition() != EDLEnemyDisposition::Hostile && !P->ActorHasTag(TEXT("Raider"))) { continue; }
		Out.Add(P);
	}
}

void ADLTownDefense::GatherFriends(float Radius_cm, TArray<AActor*>& Out) const
{
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams Obj(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLDefenseFriends), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, GetActorLocation(), FQuat::Identity, Obj, FCollisionShape::MakeSphere(Radius_cm), Params);
	for (const FOverlapResult& O : Overlaps)
	{
		AActor* A = O.GetActor();
		const APawn* P = Cast<APawn>(A);
		if (!A || Out.Contains(A)) { continue; }
		const bool bPlayer = P && P->IsPlayerControlled();
		const bool bTownFolk = A->ActorHasTag(TEXT("TownNPC")) || A->ActorHasTag(TEXT("TownGuard"));
		if (bPlayer || bTownFolk) { Out.Add(A); }
	}
}

void ADLTownDefense::ApplyDamage(APawn* Enemy, float Amount, bool bSlow)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	UAbilitySystemComponent* Target = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Enemy);
	if (!Target) { return; }
	// The placer's ASC is the source: kill credit, threat and loot go to them. Placer gone: the target's own.
	UAbilitySystemComponent* Source = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OwnerPawn.Get());
	if (!Source) { Source = Target; }
	FGameplayEffectContextHandle Ctx = Source->MakeEffectContext();
	Ctx.AddInstigator(OwnerPawn.Get(), this);
	Ctx.AddSourceObject(this);

	if (Amount > 0.f)
	{
		if (S->DefenseDamageEffect)
		{
			FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(S->DefenseDamageEffect, CrafterLevel, Ctx);
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(TagDamage(), Amount);
				Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Target);
			}
		}
		else if (S->HealthAttribute.IsValid())
		{
			if (!bWarnedNoGE)
			{
				UE_LOG(LogTemp, Warning, TEXT("DL Defense: DefenseDamageEffect is not set, writing Health directly (no kill credit). Set it in Project Settings."));
				bWarnedNoGE = true;
			}
			Target->ApplyModToAttribute(S->HealthAttribute, EGameplayModOp::Additive, -Amount);
		}
		else if (!bWarnedNoGE)
		{
			UE_LOG(LogTemp, Error, TEXT("DL Defense: neither DefenseDamageEffect nor HealthAttribute is set in DLBreachSettings: defences deal no damage."));
			bWarnedNoGE = true;
		}
		if (UDLEnemyBrainComponent* Brain = Enemy->FindComponentByClass<UDLEnemyBrainComponent>(); Brain && OwnerPawn.IsValid())
		{
			Brain->NotifyDamagedBy(OwnerPawn.Get(), Amount);
		}
	}
	if (bSlow && S->DefenseSlowEffect && Behaviour.SlowFrac > 0.f)
	{
		FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(S->DefenseSlowEffect, CrafterLevel, Ctx);
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(TagSlow(), Behaviour.SlowFrac);
			Spec.Data->SetSetByCallerMagnitude(TagDuration(), FMath::Max(0.5f, Behaviour.SlowSeconds));
			Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Target);
		}
	}
}

void ADLTownDefense::ApplyHeal(AActor* Friend, float Fraction)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	UAbilitySystemComponent* Target = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Friend);
	if (!Target || !S->MaxHealthAttribute.IsValid()) { return; }
	const FGameplayTag Dead = S->GetPlayerDeadTag();
	if (Dead.IsValid() && Target->HasMatchingGameplayTag(Dead)) { return; }   // heals the living, never revives
	const float Amount = Target->GetNumericAttribute(S->MaxHealthAttribute) * Fraction;
	if (Amount <= 0.f) { return; }
	if (S->DefenseHealEffect)
	{
		FGameplayEffectSpecHandle Spec = Target->MakeOutgoingSpec(S->DefenseHealEffect, CrafterLevel, Target->MakeEffectContext());
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(TagHeal(), Amount);
			Target->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		}
	}
	else if (S->HealthAttribute.IsValid())
	{
		const float Max = Target->GetNumericAttribute(S->MaxHealthAttribute);
		const float Cur = Target->GetNumericAttribute(S->HealthAttribute);
		Target->SetNumericAttributeBase(S->HealthAttribute, FMath::Min(Max, Cur + Amount));
	}
}

void ADLTownDefense::HandleTargetState(UDLRaidTargetComponent* Target, EDLRaidTargetState NewState)
{
	if (NewState == EDLRaidTargetState::Ruined) { Break(); }
}

void ADLTownDefense::Break()
{
	if (bBroken) { return; }
	bBroken = true;
	SetActorTickEnabled(false);
	OnDefenseBroken();
	SetLifeSpan(1.5f);   // time for the BP break effect
}

void ADLTownDefense::MulticastFired_Implementation(const TArray<FVector_NetQuantize>& HitLocations)
{
	if (GetNetMode() == NM_DedicatedServer) { return; }
	TArray<FVector> Locs;
	Locs.Reserve(HitLocations.Num());
	for (const FVector_NetQuantize& L : HitLocations) { Locs.Add(L); }
	OnFired(Locs);
}

void ADLTownDefense::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLWorldEventsPlayerComponent* P = Placer.Get()) { P->ForgetDefense(this); }
	Super::EndPlay(Reason);
}
