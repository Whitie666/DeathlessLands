#include "Breach/DLBreachSpawn.h"

#include "AI/DLEnemyAIController.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyBehaviour.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "Bosses/DLBossAffixLibrary.h"
#include "Breach/DLBossAffixComponent.h"
#include "World/SATypes.h"   // FSA_EnemiesRow
#include "Characters/DLCharacterBase.h"
#include "Characters/DLEnemyCharacter.h"
#include "CoreSystems/DLCoreTypes.h"   // DLTags::State_Dead

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "NavigationSystem.h"
#include "StateTree.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"

namespace DLBreachSpawn
{

bool IsPawnDead(const APawn* Pawn)
{
	if (!IsValid(Pawn))
	{
		return true;
	}
	if (const UDLEnemyBrainComponent* Brain = Pawn->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		if (Brain->GetAIState() == EDLEnemyAIState::Dead)
		{
			return true;
		}
		// Not Dead in the brain: still check below (the brain only sees death when DeadTag is configured).
	}
	if (const ADLCharacterBase* Character = Cast<ADLCharacterBase>(Pawn); Character && Character->IsDead())
	{
		return true;
	}
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
	const FGameplayTag DeadTag = UDLEnemyAISettings::Get()->GetDeadTag();
	return ASC && DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag);
}

void ApplyPrototypeEnemyInit(APawn* Pawn, const FDLEnemySpawnInit& Init)
{
	ADLEnemyCharacter* Enemy = Cast<ADLEnemyCharacter>(Pawn);
	if (!Enemy || !Enemy->HasAuthority())
	{
		return;
	}
	// The prototype stats only know Normal / Elite / Boss.
	EDLEnemyRank ProtoRank = Init.Rank;
	if (ProtoRank == EDLEnemyRank::Critter) { ProtoRank = EDLEnemyRank::Normal; }
	else if (ProtoRank == EDLEnemyRank::Named) { ProtoRank = EDLEnemyRank::Elite; }
	Enemy->InitEnemy(ProtoRank, FMath::Max(1, Init.Level));
	Enemy->SetNightProfile(Init.Family, Init.RegionId);
	if (!Init.DisplayName.IsEmpty())
	{
		Enemy->SetEnemyName(Init.DisplayName);
	}
	// Model by enemy id (fix pack boss_models): a named monster's own row first, else its base enemy.
	if (Init.NamedId.IsNone() || !Enemy->ForceLookForEnemyId(Init.NamedId))
	{
		Enemy->ForceLookForEnemyId(Init.EnemyId);
	}
}

bool RowExists(UWorld* World, FName EnemyId)
{
	UDLEnemyDirectorSubsystem* Director = World ? UDLEnemyDirectorSubsystem::Get(World) : nullptr;
	UDataTable* Enemies = Director ? Director->GetEnemiesTable() : nullptr;
	return Enemies && Enemies->FindRow<FSA_EnemiesRow>(EnemyId, TEXT("DLBreachSpawn"), false) != nullptr;
}

FVector ProjectToGround(UWorld* World, const FVector& Point, float MaxRadius_cm, float HalfHeight, bool* bOutFound)
{
	if (bOutFound) { *bOutFound = true; }
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation Out;
		if (Nav->ProjectPointToNavigation(Point, Out, FVector(MaxRadius_cm, MaxRadius_cm, 5000.f)))
		{
			return Out.Location + FVector(0, 0, HalfHeight + 5.f);
		}
	}
	// No navmesh here (yet): trace straight down onto whatever is loaded.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLBreachGround), false);
	if (World && World->LineTraceSingleByChannel(Hit, Point + FVector(0, 0, 5000.f), Point - FVector(0, 0, 20000.f), ECC_WorldStatic, Params))
	{
		return Hit.ImpactPoint + FVector(0, 0, HalfHeight + 5.f);
	}
	if (bOutFound) { *bOutFound = false; }
	return Point + FVector(0, 0, HalfHeight + 5.f);
}

FVector RandomPointNear(UWorld* World, const FVector& Origin, float Radius_cm)
{
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation Out;
		if (Nav->GetRandomReachablePointInRadius(Origin, FMath::Max(Radius_cm, 100.f), Out))
		{
			return Out.Location;
		}
	}
	return Origin;
}

APawn* SpawnEnemy(UWorld* World, const FDLBreachSpawnRequest& Req, AActor* Owner)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}
	UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(World);
	const FSA_EnemiesRow* Row = Director ? Director->FindEnemyRow(Req.EnemyId, Req.RegionId) : nullptr;
	if (!Row)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLBreachSpawn: enemy '%s' is not in DT_AllEnemies (add DT_BreachEnemies to the composite)"), *Req.EnemyId.ToString());
		return nullptr;
	}
	if (!Req.bIgnoreSpawnBudget && !Director->ConsumeSpawnBudget())
	{
		return nullptr;
	}
	const UDLEnemyAISettings* AISettings = UDLEnemyAISettings::Get();
	const FDLEnemyArchetypeRow* Arch = Director->FindArchetype(Req.EnemyId);

	FDLEnemySpawnInit Init;
	Init.EnemyId = Req.EnemyId;
	Init.RegionId = Req.RegionId;
	const bool bAffix = Req.BossAffix.bRolled;
	Init.DisplayName = bAffix ? Req.BossAffix.DisplayName.ToString()
		: (Req.DisplayPrefix.IsEmpty() ? Row->DisplayName : (Req.DisplayPrefix + TEXT(" ") + Row->DisplayName));
	Init.Family = Row->Family;
	Init.Level = FMath::Max(1, Req.Level);
	Init.Stars = Req.StarsOverride >= 0 ? Req.StarsOverride : Row->Stars;
	Init.Rank = Req.bOverrideRank ? Req.RankOverride
		: (Arch ? Arch->Rank : (Init.Stars >= 3 ? EDLEnemyRank::Boss : Init.Stars == 2 ? EDLEnemyRank::Elite : EDLEnemyRank::Normal));
	Init.AggroProfile = !Req.AggroProfileOverride.IsNone() ? Req.AggroProfileOverride : FName(*Row->AggroProfile);
	Init.bPassive = false;
	const float FinalScale = Req.Scale * (bAffix ? FMath::Max(0.1f, Req.BossAffix.ScaleMult) : 1.f);
	Init.HPMult = (Row->HPMult > 0.f ? Row->HPMult : 1.f) * Req.HPMult * (bAffix ? Req.BossAffix.HPMult : 1.f);
	Init.DamageMult = (Row->DamageMult > 0.f ? Row->DamageMult : 1.f) * Req.DamageMult * (bAffix ? Req.BossAffix.DamageMult : 1.f);
	Init.MoveSpeed_cms = (Row->MoveSpeed_cms > 0 ? Row->MoveSpeed_cms : 450.f) * (bAffix ? Req.BossAffix.MoveSpeedMult : 1.f);
	Init.AttackInterval_s = Row->AttackInterval_s > 0.f ? Row->AttackInterval_s : 1.5f;
	Init.XPFracAtLevel = Row->XPFracAtLevel;
	Init.Scale = FinalScale;
	Init.LootTable = !Req.LootTableOverride.IsNone() ? Req.LootTableOverride : FName(*Row->LootTable);
	Init.NameColour = bAffix ? Req.BossAffix.NameColour : (Req.bOverrideNameColour ? Req.NameColour : FLinearColor::White);
	Init.IdleMode = Req.IdleMode;
	Init.WanderRadius_m = Req.WanderRadius_m;
	TArray<FString> Abilities;
	Row->Abilities.ParseIntoArray(Abilities, TEXT(";"));
	for (const FString& A : Abilities) { Init.Abilities.Add(FName(*A.TrimStartAndEnd())); }

	TSubclassOf<APawn> PawnClass = (Arch && !Arch->PawnClass.IsNull()) ? Arch->PawnClass.LoadSynchronous() : AISettings->DefaultPawnClass.LoadSynchronous();
	if (!PawnClass)
	{
		// BP_Enemy_Base not built yet: the prototype enemy works without any asset.
		static bool bBreachSpawnWarnedNoPawn = false;
		if (!bBreachSpawnWarnedNoPawn)
		{
			UE_LOG(LogTemp, Warning, TEXT("DLBreachSpawn: no pawn class for '%s' (DefaultPawnClass missing), using ADLEnemyCharacter"), *Req.EnemyId.ToString());
			bBreachSpawnWarnedNoPawn = true;
		}
		PawnClass = ADLEnemyCharacter::StaticClass();
	}
	float HalfHeight = 90.f;
	if (const ACharacter* CDO = Cast<ACharacter>(PawnClass->GetDefaultObject()))
	{
		HalfHeight = CDO->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * FinalScale;
	}
	const FVector Loc = ProjectToGround(World, Req.Location, 600.f, HalfHeight);
	Init.HomeLocation = Loc;
	Init.HomeRotation = Req.Rotation;

	const FTransform Xf(Req.Rotation, Loc);   // the brain applies Init.Scale itself
	APawn* Pawn = World->SpawnActorDeferred<APawn>(PawnClass, Xf, Owner, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Pawn)
	{
		return nullptr;
	}
	if (!Pawn->AIControllerClass || !Pawn->AIControllerClass->IsChildOf(ADLEnemyAIController::StaticClass()))
	{
		Pawn->AIControllerClass = ADLEnemyAIController::StaticClass();
	}
	Pawn->AutoPossessAI = EAutoPossessAI::Spawned;
	ApplyPrototypeEnemyInit(Pawn, Init);   // prototype pawn: Breach level / rank / name instead of level 1 Normal
	Pawn->FinishSpawning(Xf);

	UDLEnemyBrainComponent* Brain = Pawn->FindComponentByClass<UDLEnemyBrainComponent>();
	if (!Brain)
	{
		Brain = NewObject<UDLEnemyBrainComponent>(Pawn, TEXT("EnemyBrain"));
		Brain->RegisterComponent();
	}
	if (bAffix)
	{
		// Before InitFromSpawn so anything bound to the brain's init (boss bar) already sees the rolled name.
		UDLBossAffixComponent* Affix = NewObject<UDLBossAffixComponent>(Pawn, TEXT("BossAffixes"));
		Affix->RegisterComponent();
		Affix->SetRoll(Req.BossAffix, Req.BossAffixContext, Req.BossAffixTier, Req.BossAffixSeed);
	}
	Brain->InitFromSpawn(Init, nullptr);

	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn))
	{
		for (const TSubclassOf<UGameplayEffect>& GE : Req.ExtraEffects)
		{
			if (GE)
			{
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, Init.Level, ASC->MakeEffectContext());
				if (Spec.IsValid()) { ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get()); }
			}
		}
		if (bAffix)
		{
			// Affix mechanics: one infinite GE each (GE_<Affix>, may grant the GA that runs the mechanic).
			for (const TSubclassOf<UGameplayEffect>& GE : Req.BossAffix.Effects)
			{
				if (!GE) { continue; }
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, Init.Level, ASC->MakeEffectContext());
				if (!Spec.IsValid()) { continue; }
				for (const TPair<FGameplayTag, float>& SBC : Req.BossAffix.SetByCaller) { Spec.Data->SetSetByCallerMagnitude(SBC.Key, SBC.Value); }
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
			if (!Req.BossAffix.GrantedTags.IsEmpty())
			{
				// Server count + replicated copy so client cues / the boss bar can read Boss.Affix.* tags.
				for (const FGameplayTag& AffixTag : Req.BossAffix.GrantedTags)
				{
					ASC->AddLooseGameplayTag(AffixTag, 1, EGameplayTagReplicationState::TagAndCountToAll);
				}
			}
		}
	}
	else if (bAffix && !Req.BossAffix.Effects.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("DLBreachSpawn: boss '%s' has no AbilitySystemComponent, affix effects skipped"), *Req.EnemyId.ToString());
	}

	if (Req.bStreamingSource)
	{
		// Server-side World Partition streaming around the marching boss (only matters with server streaming on).
		UWorldPartitionStreamingSourceComponent* Src = NewObject<UWorldPartitionStreamingSourceComponent>(Pawn, TEXT("DLMarchStreamingSource"));
		Src->RegisterComponent();
		Src->EnableStreamingSource();
	}

	if (ADLEnemyAIController* AIC = Cast<ADLEnemyAIController>(Pawn->GetController()))
	{
		// enemy_ai_fix: a tree only when its asset exists; nullptr = the native C++ driver (no load warning per spawn).
		UStateTree* Tree = Req.StateTreeOverride;
		if (!Tree)
		{
			Tree = DLEnemyBehaviour::ResolveTree(Arch, Arch ? Arch->Archetype : EDLBehaviourArchetype::Brute);
		}
		AIC->StartEnemyLogic(Tree);
	}
	return Pawn;
}

static void FillAffix(FDLBreachSpawnRequest& Req, const FDLBossAffixRoll& Roll, FName Context, FName Tier, int32 Seed)
{
	if (!Roll.bRolled) { return; }
	Req.BossAffix = Roll;
	Req.BossAffixContext = Context;
	Req.BossAffixTier = Tier;
	Req.BossAffixSeed = Seed;
}

static void BaseNames(UWorld* World, FName EnemyId, FName RegionId, FText& OutName)
{
	OutName = FText::FromName(EnemyId);
	UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(World);
	if (const FSA_EnemiesRow* Row = Director ? Director->FindEnemyRow(EnemyId, RegionId) : nullptr)
	{
		OutName = FText::FromString(Row->DisplayName);
	}
}

FDLBossAffixRoll RollBoss(UWorld* World, FDLBreachSpawnRequest& Req, FName Context, FName Tier, FName Theme, int32 Seed)
{
	FText Base;
	BaseNames(World, Req.EnemyId, Req.RegionId, Base);
	// BaseName = the enemy's own name (kept by the Paragon and the SS tier); BaseEnemyName = the subtitle under the bar.
	const FDLBossAffixRoll Roll = UDLBossAffixLibrary::RollBossAffixes(Context, Tier, Theme, Base, Base, Seed);
	FillAffix(Req, Roll, Context, Tier, Seed);
	return Roll;
}

FDLBossAffixRoll RestoreBoss(UWorld* World, FDLBreachSpawnRequest& Req, FName Context, FName Tier, FName Theme, int32 Seed,
	FName PrefixId, FName SuffixId, const FText& GivenName)
{
	FText Base;
	BaseNames(World, Req.EnemyId, Req.RegionId, Base);
	FDLBossAffixRoll Roll = UDLBossAffixLibrary::RollBossAffixes(Context, Tier, Theme, Base, Base, Seed);
	const bool bSaved = !PrefixId.IsNone() || !SuffixId.IsNone();
	if (bSaved && (Roll.PrefixId != PrefixId || Roll.SuffixId != SuffixId))
	{
		// Tables changed since the save: keep the boss the players were told about.
		Roll = UDLBossAffixLibrary::RebuildRoll(PrefixId, SuffixId, GivenName, Base, Base, Tier);
	}
	FillAffix(Req, Roll, Context, Tier, Seed);
	return Roll;
}

} // namespace DLBreachSpawn
