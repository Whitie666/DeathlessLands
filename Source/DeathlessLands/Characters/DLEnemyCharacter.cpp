#include "Characters/DLEnemyCharacter.h"
#include "Breach/DLBossAffixComponent.h"
#include "Characters/DLRagdollSubsystem.h"
#include "Glitchless.h"
#include "Characters/DLHeroCharacter.h"
#include "Abilities/DLAttributeSet.h"
#include "Loot/DLLootGenerator.h"
#include "Loot/DLLootPickup.h"
#include "Combat/DLProjectile.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Game/DLGameMode.h"
#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"   // hit_impacts look watchdog
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Misc/Paths.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "DeathlessLands.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyAIController.h"
#include "Abilities/DLAbilityTags.h"
#include "Core/DLBalance.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "Loot/DLLootSubsystem.h"
#include "Quests/DLQuestEvents.h"
#include "Social/DLSocialEvents.h"
#include "GameFramework/PlayerState.h"
#include "HUD/DLStatusEffects.h"
#include "HUD/DLMinimapWidget.h"
#include "Audio/DLFootstepComponent.h"
#include "Audio/DLCreatureVoiceComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "AI/DLThreatCueComponent.h"
#include "GameFramework/PlayerController.h"
#include "Perf/DLAssetKeepAlive.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "AI/DLEnemyAISettings.h"
#include "World/WorldTypes.h"   // FNightModifiersRow
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Breach/DLBreachSpawn.h"
#include "Abilities/DLSkillCombat.h"
#include "World/SATypes.h"   // FSA_EnemiesRow (summon picks)
#include "AI/DLEnemyNativeAbility.h"

namespace
{
	const TCHAR* NormalNames[] = { TEXT("Legion Grunt"), TEXT("Legion Blade"), TEXT("Iron Thrall"), TEXT("Warforged Reaver"), TEXT("Hollow Sentinel"), TEXT("Oathless Knight") };
	const TCHAR* EliteNames[] = { TEXT("Brute"), TEXT("Ravager"), TEXT("Behemoth"), TEXT("Maw"), TEXT("Devourer") };
	const TCHAR* ElitePrefixes[] = { TEXT("Burning"), TEXT("Frozen"), TEXT("Storm-touched"), TEXT("Venomous"), TEXT("Shadowed") };
	const EDLElement EliteElements[] = { EDLElement::Fire, EDLElement::Cold, EDLElement::Lightning, EDLElement::Poison, EDLElement::Shadow };
	const TCHAR* BossNames[] = { TEXT("Gorath the Unbroken"), TEXT("The Ashen King"), TEXT("Mother of Thorns"), TEXT("Vorn, Eater of Heroes") };
}

ADLEnemyCharacter::ADLEnemyCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	RankLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("RankLight"));
	RankLight->SetupAttachment(RootComponent);
	RankLight->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
	RankLight->SetCastShadows(false);
	RankLight->SetAttenuationRadius(400.f);
	RankLight->SetIntensity(0.f);

	// Debuff/buff rows on the pack HUD target frame read this (the pack enemy host is not used for prototype enemies).
	StatusEffects = CreateDefaultSubobject<UDLStatusEffectComponent>(TEXT("DLStatusEffects"));
	// Same names as DLHosts::AddEnemyComponents.
	Footsteps = CreateDefaultSubobject<UDLFootstepComponent>(TEXT("DLFootsteps"));
	CreatureVoice = CreateDefaultSubobject<UDLCreatureVoiceComponent>(TEXT("DLCreatureVoice"));
	// Same fall damage as heroes: knocking an enemy off a cliff counts (traversal README / DT_FallRules).
	// No tick: that is the hero HUD height warning.
	FallDamage = CreateDefaultSubobject<UDLFallDamageComponent>(TEXT("DLFallDamage"));
	if (FallDamage)
	{
		FallDamage->PrimaryComponentTick.bCanEverTick = false;
	}

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->bOrientRotationToMovement = true;
		Move->RotationRate = FRotator(0.f, 540.f, 0.f);
		Move->bRunPhysicsWithNoController = true;
	}
}

void ADLEnemyCharacter::InitEnemy(EDLEnemyRank InRank, int32 InLevel)
{
	Rank = InRank;
	CharacterLevel = FMath::Max(1, InLevel);
	LookVariant = (uint8)FMath::RandRange(0, 250);

	switch (Rank)
	{
	case EDLEnemyRank::Normal:
		EnemyName = NormalNames[FMath::RandRange(0, UE_ARRAY_COUNT(NormalNames) - 1)];
		Element = EDLElement::Physical;
		AggroRadius = 1100.f;
		break;
	case EDLEnemyRank::Elite:
	{
		const int32 Index = FMath::RandRange(0, UE_ARRAY_COUNT(ElitePrefixes) - 1);
		EnemyName = FString::Printf(TEXT("%s %s"), ElitePrefixes[Index], EliteNames[FMath::RandRange(0, UE_ARRAY_COUNT(EliteNames) - 1)]);
		Element = EliteElements[Index];
		AggroRadius = 1500.f;
		break;
	}
	case EDLEnemyRank::Boss:
		EnemyName = BossNames[FMath::RandRange(0, UE_ARRAY_COUNT(BossNames) - 1)];
		Element = EliteElements[FMath::RandRange(0, UE_ARRAY_COUNT(EliteElements) - 1)];
		AggroRadius = 2200.f;
		break;
	}
}

void ADLEnemyCharacter::InitBehavior(const FDLEnemySetup& Setup)
{
	bAggressive = Setup.bAggressive;
	bFullCircleAggro = Setup.bFullCircleAggro;
	Behavior = Setup.Behavior;
	GroupId = Setup.GroupId;
	HomeYaw = Setup.FacingYaw;
	DesiredYaw = Setup.FacingYaw;
	PatrolPoints = Setup.PatrolPoints;
}

void ADLEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	ApplyRankLook();

	if (HasAuthority())
	{
		InitAbilityActorInfo();
		ApplyStats();
		// Rank tags read by UDLAbilitySettings::EliteOrBossTags (damage vs elite/boss, boss CC rules). Damage and
		// CC run on the server, so a server-only loose tag is enough. Named monsters count as elites.
		if (UAbilitySystemComponent* RankASC = GetAbilitySystemComponent())
		{
			const FName RankTagName = (Rank == EDLEnemyRank::Boss) ? FName(TEXT("Enemy.Boss"))
				: (Rank == EDLEnemyRank::Elite || Rank == EDLEnemyRank::Named) ? FName(TEXT("Enemy.Rank.Elite")) : NAME_None;
			const FGameplayTag RankTag = RankTagName.IsNone() ? FGameplayTag() : FGameplayTag::RequestGameplayTag(RankTagName, false);
			if (RankTag.IsValid() && !RankASC->HasMatchingGameplayTag(RankTag))
			{
				RankASC->AddLooseGameplayTag(RankTag);
			}
		}
		HomeLocation = GetActorLocation();
		IdleTimer = FMath::FRandRange(1.f, 4.f);
		NextSpecialTime = GetWorld()->GetTimeSeconds() + 6.f;

		// Night strength: table family first (pack / Breach spawns), else the ghostly Whisper look counts as a spirit.
		if (NightFamilyTag.IsNone() && bModelApplied && GetMesh() && GetMesh()->GetSkeletalMeshAsset()
			&& GetMesh()->GetSkeletalMeshAsset()->GetName().Contains(TEXT("Whisper")))
		{
			NightFamilyTag = TEXT("Enemy.Spirit");
		}
		if (!NightFamilyTag.IsNone())
		{
			if (UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(this))
			{
				Director->OnNightChanged.AddUniqueDynamic(this, &ThisClass::HandleNightChanged);
				ApplyNightStrength();
			}
		}
	}
}

void ADLEnemyCharacter::SetNightProfile(const FString& InFamily, FName InRegionId)
{
	const FString F = InFamily.TrimStartAndEnd();
	NightFamilyTag = (F.Equals(TEXT("Spirit"), ESearchCase::IgnoreCase) || F.Equals(TEXT("Undead"), ESearchCase::IgnoreCase))
		? FName(*(TEXT("Enemy.") + F.Left(1).ToUpper() + F.Mid(1).ToLower())) : NAME_None;
	NightRegionId = InRegionId;
}

void ADLEnemyCharacter::HandleNightChanged(bool bIsNight)
{
	ApplyNightStrength();
}

void ADLEnemyCharacter::ApplyNightStrength()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || IsDead())
	{
		return;
	}
	// A pack brain with the night GE asset already does this for every family: never scale twice.
	const bool bBrainNightGE = !UDLEnemyAISettings::Get()->NightEmpowerEffect.IsNull()
		&& UDLEnemyAISettings::Get()->NightEmpowerEffect.LoadSynchronous() != nullptr;
	const bool bBrainHandles = bBrainNightGE && FindComponentByClass<UDLEnemyBrainComponent>() != nullptr;
	float DamageMult = 1.f, HPMult = 1.f;
	const UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(this);
	if (!bBrainHandles && Director && Director->IsNight() && !NightFamilyTag.IsNone())
	{
		FName Region = NightRegionId;
		if (Region.IsNone())
		{
			if (const UDLWorldDirectorSubsystem* WD = UDLWorldDirectorSubsystem::Get(this)) { Region = WD->GetRegionAt(GetActorLocation()); }
		}
		if (const FNightModifiersRow* Rule = Director->GetNightRuleForRegion(Region))
		{
			TArray<FString> Parts;
			Rule->AffectedTags.ParseIntoArray(Parts, TEXT(";"));
			const FString Mine = NightFamilyTag.ToString();
			if (Parts.ContainsByPredicate([&Mine](const FString& P) { return P.TrimStartAndEnd().Equals(Mine, ESearchCase::IgnoreCase); }))
			{
				DamageMult = FMath::Max(0.1f, (Rule->DamageMult > 0.f ? Rule->DamageMult : 1.f) * Director->GetNightExtraMult());
				HPMult = FMath::Max(0.1f, (Rule->HPMult > 0.f ? Rule->HPMult : 1.f) * Director->GetNightExtraMult());
			}
		}
	}
	if (FMath::IsNearlyEqual(DamageMult, AppliedNightDamageMult) && FMath::IsNearlyEqual(HPMult, AppliedNightHPMult))
	{
		return;
	}
	const float DamageScale = DamageMult / AppliedNightDamageMult;
	const float HPScale = HPMult / AppliedNightHPMult;
	const float Damage = ASC->GetNumericAttributeBase(UDLAttributeSet::GetWeaponDamageAttribute());
	const float Life = ASC->GetNumericAttributeBase(UDLAttributeSet::GetLifeAttribute());
	const float Health = ASC->GetNumericAttributeBase(UDLAttributeSet::GetHealthAttribute());
	SetAttributeBase(UDLAttributeSet::GetWeaponDamageAttribute(), Damage * DamageScale);
	SetAttributeBase(UDLAttributeSet::GetLifeAttribute(), Life * HPScale);
	SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), Health * HPScale);   // same fraction of the new max
	AppliedNightDamageMult = DamageMult;
	AppliedNightHPMult = HPMult;
}

void ADLEnemyCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitAbilityActorInfo();
}

void ADLEnemyCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLEnemyCharacter, Rank);
	DOREPLIFETIME(ADLEnemyCharacter, EnemyName);
	DOREPLIFETIME(ADLEnemyCharacter, AggroRadius);
	DOREPLIFETIME(ADLEnemyCharacter, bAggroed);
	DOREPLIFETIME(ADLEnemyCharacter, Element);
	DOREPLIFETIME(ADLEnemyCharacter, LookVariant);
	DOREPLIFETIME(ADLEnemyCharacter, ForcedLook);
	DOREPLIFETIME(ADLEnemyCharacter, bAggressive);
	DOREPLIFETIME(ADLEnemyCharacter, bFullCircleAggro);
}

void ADLEnemyCharacter::OnRep_Rank()
{
	ApplyRankLook();
}

void ADLEnemyCharacter::OnRep_Aggroed()
{
	// A pawn with a pack brain gets its voices from the brain's AI state (UDLCreatureVoiceComponent::OnBrainStateChanged).
	if (bAggroed && !IsDead() && CreatureVoice && GetNetMode() != NM_DedicatedServer && !FindComponentByClass<UDLEnemyBrainComponent>())
	{
		CreatureVoice->PlayVoice(EDLCreatureVoice::Aggro);
	}
}

namespace
{
	struct FDLEnemyLook
	{
		const TCHAR* Name;
		EDLEnemyRank Rank;
		const TCHAR* Mesh;
		const TCHAR* AnimDir;
		const TCHAR* Idle;
		const TCHAR* Run;
		const TCHAR* Attacks[4];
		const TCHAR* Special;
		const TCHAR* Death;
		float Scale;
		bool bRanged;
		bool bNamedOnly = false;	// only where a spawn point asks for it by name (wildlife), never picked at random
		const TCHAR* Material = nullptr;	// optional tint (material instance package path, no ".Name") on every slot, clients only
	};

	using R = EDLEnemyRank;
#define DL_MINION_MELEE TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Animations/Melee")
#define DL_MINION_SUPER TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Animations/Super")
// Sketchfab boss/enemy models (fix pack boss_models): Tools/boss_models/import_boss_models.py imports each model to
// /Game/DL/Bosses/<Key>/SK_<Key> and writes its clips under <Key>/Anims with these fixed names.
#define DL_BOSSMODEL(Key) TEXT("/Game/DL/Bosses/" Key "/SK_" Key), TEXT("/Game/DL/Bosses/" Key "/Anims")
#define DL_BOSSANIMS(Key) TEXT("A_" Key "_Idle"), TEXT("A_" Key "_Run"), { TEXT("A_" Key "_Attack1"), TEXT("A_" Key "_Attack2"), TEXT("A_" Key "_Attack3"), TEXT("A_" Key "_Attack4") }, TEXT("A_" Key "_Special"), TEXT("A_" Key "_Death")
// New creature models (fix pack creatures_new, 8 Dec): Tools/creatures_new imports each model to
// /Game/DL/Creatures/<Key>/SK_<Key> with clips <Key>/Anims/A_<Key>_<Role> (same roles as the boss models).
#define DL_CREATURE(Key) TEXT("/Game/DL/Creatures/" Key "/SK_" Key), TEXT("/Game/DL/Creatures/" Key "/Anims")
#define DL_CREATUREANIMS(Key) TEXT("A_" Key "_Idle"), TEXT("A_" Key "_Run"), { TEXT("A_" Key "_Attack1"), TEXT("A_" Key "_Attack2"), TEXT("A_" Key "_Attack3"), TEXT("A_" Key "_Attack4") }, TEXT("A_" Key "_Special"), TEXT("A_" Key "_Death")
// A look can also use an existing pack mesh with clips retargeted into /Game/DL/Creatures/<Key>/Anims.
// One creature slot = 4 named-only looks: normal size, "(large)" x1.5, "(huge)" x2.5, "(ranged)" (keeps distance, shoots).
// Which downloaded model fills a slot is decided in Tools/creatures_new/creatures.json (no compile to change it).
#define DL_CREATURE_SLOT(Key) \
		{ TEXT(Key), R::Normal, DL_CREATURE(Key), DL_CREATUREANIMS(Key), 1.0f, false, true }, \
		{ TEXT(Key " (large)"), R::Elite, DL_CREATURE(Key), DL_CREATUREANIMS(Key), 1.5f, false, true }, \
		{ TEXT(Key " (huge)"), R::Boss, DL_CREATURE(Key), DL_CREATUREANIMS(Key), 2.5f, false, true }, \
		{ TEXT(Key " (ranged)"), R::Normal, DL_CREATURE(Key), DL_CREATUREANIMS(Key), 1.0f, true, true },
#define DL_HERO(Pack, Dir, MeshName) TEXT("/Game/Paragon" Pack "/Characters/Heroes/" Dir "/Meshes/" MeshName), TEXT("/Game/Paragon" Pack "/Characters/Heroes/" Dir "/Animations")

	// Every enemy model in the game. Looks whose pack is not in the project are skipped at run time.
	const FDLEnemyLook AllLooks[] =
	{
		// ---- normal ----
		{ TEXT("Dusk minion"), R::Normal, TEXT("/Game/ParagonMinions/Characters/Minions/Dusk_Minions/Meshes/Minion_Lane_Melee_Dusk"), DL_MINION_MELEE,
			TEXT("NonCombat_Idle"), TEXT("Combat_JogFwd"), { TEXT("Attack_A"), TEXT("Attack_B"), TEXT("Attack_C"), TEXT("Attack_D") }, nullptr, TEXT("Death_A"), 1.15f, false },
		{ TEXT("Dawn minion"), R::Normal, TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Meshes/Minion_Lane_Melee_Dawn"), DL_MINION_MELEE,
			TEXT("NonCombat_Idle"), TEXT("Combat_JogFwd"), { TEXT("Attack_A"), TEXT("Attack_B"), TEXT("Attack_C"), TEXT("Attack_D") }, nullptr, TEXT("Death_B"), 1.15f, false },
		{ TEXT("Whisper"), R::Normal, TEXT("/Game/Whisper/Base_Mesh/SK_Whisper"), TEXT("/Game/Whisper/Animations"),
			TEXT("Anim_Whisper_Idle1"), TEXT("Anim_Whisper_Run"), { TEXT("Anim_Whisper_Attack1"), TEXT("Anim_Whisper_Attack2"), TEXT("Anim_Whisper_Attack3"), nullptr }, nullptr, TEXT("Anim_Whisper_Death"), 1.0f, false },
		{ TEXT("Monster"), R::Normal, TEXT("/Game/Monster/Mesh/SKM_Monster"), TEXT("/Game/Monster/Demo/Animations"),
			TEXT("AS_Idle_Monster"), TEXT("AS_Run_Monster"), { TEXT("AS_Jump_Start_Monster"), nullptr, nullptr, nullptr }, nullptr, nullptr, 1.0f, false },

		// ---- wildlife (named spawns only: the wolf packs in the woods around Hearthmere) ----
		{ TEXT("Grey wolf"), R::Normal, TEXT("/Game/AnimalVarietyPack/Wolf/Meshes/SK_Wolf"), TEXT("/Game/AnimalVarietyPack/Wolf/Animations"),
			TEXT("ANIM_Wolf_IdleAggressive"), TEXT("ANIM_Wolf_Run"), { TEXT("ANIM_Wolf_Bite"), TEXT("ANIM_Wolf_RunBite"), TEXT("ANIM_Wolf_JumpBite"), nullptr }, TEXT("ANIM_Wolf_Howl"), TEXT("ANIM_Wolf_Death"), 1.0f, false, true },
		{ TEXT("Alpha wolf"), R::Elite, TEXT("/Game/AnimalVarietyPack/Wolf/Meshes/SK_Wolf"), TEXT("/Game/AnimalVarietyPack/Wolf/Animations"),
			TEXT("ANIM_Wolf_IdleAggressive"), TEXT("ANIM_Wolf_Run"), { TEXT("ANIM_Wolf_Bite"), TEXT("ANIM_Wolf_JumpBite"), TEXT("ANIM_Wolf_RunBite"), nullptr }, TEXT("ANIM_Wolf_Howl"), TEXT("ANIM_Wolf_Death"), 1.35f, false, true },

		// ---- elite ----
		{ TEXT("Red buff"), R::Elite, TEXT("/Game/ParagonMinions/Characters/Buff/Buff_Red/Meshes/Buff_Red"), TEXT("/Game/ParagonMinions/Characters/Buff/Buff_Red/Animations"),
			TEXT("Idle"), TEXT("Run_Fwd"), { TEXT("Attack_Punch_01"), TEXT("Attack_Punch_02"), TEXT("Attack_SmallCombo"), nullptr }, TEXT("Attack_BigSmash"), TEXT("Death_Fwd"), 0.95f, false },
		{ TEXT("Black buff"), R::Elite, TEXT("/Game/ParagonMinions/Characters/Buff/Buff_Black/Meshes/Buff_Black"), TEXT("/Game/ParagonMinions/Characters/Buff/Buff_Black/Animations"),
			TEXT("Idle"), TEXT("Run_FWD"), { TEXT("BiteAttack_A"), TEXT("BiteAttack_B"), TEXT("BiteAttack_Fast"), nullptr }, TEXT("Spit_Attack"), TEXT("Death_front"), 0.95f, false },
		{ TEXT("Super minion"), R::Elite, TEXT("/Game/ParagonMinions/Characters/Minions/Dusk_Minions/Meshes/Minion_Lane_Super_Dusk"), DL_MINION_SUPER,
			TEXT("Idle"), TEXT("NonCombat_Jog_Fwd"), { TEXT("Attack_A"), TEXT("Attack_B"), TEXT("Attack_C"), TEXT("Attack_D") }, TEXT("Attack_E"), TEXT("Death_Front"), 1.1f, false },
		{ TEXT("Clown"), R::Elite, TEXT("/Game/clown_monster/Meshes/base_mesh/SKM_base_mesh"), TEXT("/Game/clown_monster/demo/animation"),
			TEXT("anim_idle_1"), TEXT("anim_run_1"), { TEXT("anim_attack_1"), TEXT("anim_attack_2"), TEXT("anim_attack_3"), TEXT("anim_attack_4") }, TEXT("anim_rage"), TEXT("anim_death"), 1.25f, false },

		// ---- bosses: Paragon heroes ----
		{ TEXT("Sevarog"), R::Boss, DL_HERO("Sevarog", "Sevarog", "Sevarog"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Swing1_Medium"), TEXT("Swing2_Medium"), TEXT("Swing3_Medium"), nullptr }, TEXT("Subjugation"), TEXT("Death_front"), 1.3f, false },
		{ TEXT("Kwang"), R::Boss, DL_HERO("Kwang", "Kwang", "Kwang_GDC"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("PrimaryAttack_A_Slow"), TEXT("PrimaryAttack_B_Slow"), TEXT("PrimaryAttack_C_Slow"), TEXT("PrimaryAttack_D_Slow") }, TEXT("Ability_R"), TEXT("Death_Bwd"), 1.5f, false },
		{ TEXT("Khaimera"), R::Boss, DL_HERO("Khaimera", "Khaimera", "Khaimera"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Melee_A"), TEXT("Melee_B"), TEXT("Melee_C"), nullptr }, TEXT("R_Ability"), TEXT("Death_A"), 1.45f, false },
		{ TEXT("Terra"), R::Boss, DL_HERO("Terra", "Terra", "Terra"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Melee_A_slow"), TEXT("Primary_Melee_B_slow"), TEXT("Primary_Melee_C_slow"), TEXT("Primary_Melee_D_slow") }, TEXT("R_Intro"), TEXT("Death"), 1.5f, false },
		{ TEXT("Serath"), R::Boss, DL_HERO("Serath", "Serath", "Serath"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Attack_A_Slow"), TEXT("Primary_Attack_B_Slow"), TEXT("Primary_Attack_A_Medium"), TEXT("Primary_Attack_B_Medium") }, TEXT("R_Ability_Intro"), TEXT("Death_Fwd"), 1.5f, false },
		{ TEXT("Countess"), R::Boss, DL_HERO("Countess", "Countess", "SM_Countess"),
			TEXT("Idle_Relaxed"), TEXT("Jog_Fwd"), { TEXT("Primary_Attack_A_Slow"), TEXT("Primary_Attack_B_Slow"), TEXT("Primary_Attack_A_Normal"), TEXT("Primary_Attack_B_Normal") }, TEXT("Ability_RMB"), TEXT("Death"), 1.5f, false },
		{ TEXT("Shinbi"), R::Boss, DL_HERO("Shinbi", "Shinbi", "Shinbi"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("PrimaryMelee_B_Slow"), TEXT("PrimaryMelee_C_Slow"), TEXT("PrimaryMelee_D_Slow"), nullptr }, TEXT("Ability_R_PeaceOut"), TEXT("Death_A"), 1.5f, false },
		{ TEXT("Boris"), R::Boss, DL_HERO("Boris", "Boris", "Boris"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_A"), TEXT("Primary_B"), TEXT("Primary_C"), TEXT("Primary_D") }, TEXT("Ultimate"), TEXT("Death"), 1.35f, false },
		// Ranged bosses keep their distance and shoot.
		{ TEXT("Morigesh"), R::Boss, DL_HERO("Morigesh", "Morigesh", "Morigesh"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("PrimaryAttack_A_Slow"), TEXT("PrimaryAttack_B_Slow"), TEXT("PrimaryAttack_C_Slow"), nullptr }, TEXT("Ability_R"), TEXT("Death"), 1.5f, true },
		{ TEXT("Phase"), R::Boss, DL_HERO("Phase", "Phase", "Phase_GDC"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Attack_A_Slow"), TEXT("Primary_Attack_A_Medium"), TEXT("Primary_Attack_B_Medium"), nullptr }, TEXT("R_Ability_Intro"), TEXT("Death"), 1.5f, true },
		{ TEXT("Gideon"), R::Boss, DL_HERO("Gideon", "Gideon", "Gideon"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Attack_A_Medium"), TEXT("Primary_Attack_B_Medium"), TEXT("Primary_Attack_C_Medium"), nullptr }, TEXT("Burden"), TEXT("Death_Fwd"), 1.5f, true },
		{ TEXT("Revenant"), R::Boss, DL_HERO("Revenant", "Revenant", "Revenant"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Fire_Slow"), TEXT("Primary_Fire_Med"), nullptr, nullptr }, TEXT("R_Ability"), TEXT("Death_Forward"), 1.5f, true },
		{ TEXT("Sparrow"), R::Boss, DL_HERO("Sparrow", "Sparrow", "Sparrow"),
			TEXT("idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Fire_Slow"), TEXT("Primary_Fire_Med"), nullptr, nullptr }, TEXT("R_Ability_Med_Fire"), TEXT("Death_Fwd"), 1.5f, true },
		{ TEXT("Belica"), R::Boss, DL_HERO("LtBelica", "Belica", "Belica"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Primary_Fire_Slow"), TEXT("Primary_Fire_Med"), nullptr, nullptr }, TEXT("R_Ability"), TEXT("Death_A"), 1.5f, true },
		{ TEXT("Dekker"), R::Boss, DL_HERO("Dekker", "Dekker", "Dekker"),
			TEXT("Idle"), TEXT("Jog_Fwd"), { TEXT("Fire_Med"), TEXT("Fire_Fast"), nullptr, nullptr }, TEXT("Ability_R_V2"), TEXT("Death_Fwd"), 1.5f, true },
		{ TEXT("Gadget"), R::Boss, DL_HERO("Gadget", "Gadget", "Gadget"),
			TEXT("Idle"), TEXT("Run_Fwd"), { TEXT("LMB_Fire_A"), TEXT("LMB_Fire_B"), nullptr, nullptr }, TEXT("Ability_Q"), TEXT("Death_Fwd"), 1.5f, true },
		{ TEXT("Wraith"), R::Boss, DL_HERO("Wraith", "Wraith", "Wraith"),
			TEXT("Idle_NonCombat"), TEXT("Jog_Fwd"), { TEXT("Fire_A_Slow"), TEXT("Fire_A_Fast_V1"), nullptr, nullptr }, TEXT("Ability_R"), TEXT("Death_Forward"), 1.5f, true },

		// ---- Sketchfab models (fix pack boss_models, 6 Dec). Named only: used where [DeathlessLands.EnemyLooks] maps an
		// enemy id to them, never in the random pools. Credits (CC-BY-4.0) in Tools/boss_models/CREDITS_3D.md. ----
		{ TEXT("Possessed undead"), R::Normal, DL_BOSSMODEL("PossessedUndead"), DL_BOSSANIMS("PossessedUndead"), 1.0f, false, true },
		{ TEXT("Possessed undead (drowned)"), R::Normal, DL_BOSSMODEL("PossessedUndead"), DL_BOSSANIMS("PossessedUndead"), 1.0f, false, true,
			TEXT("/Game/DL/Bosses/PossessedUndead/MI_PossessedUndead_Drowned") },
		{ TEXT("Possessed undead (grave)"), R::Elite, DL_BOSSMODEL("PossessedUndead"), DL_BOSSANIMS("PossessedUndead"), 1.5f, false, true,
			TEXT("/Game/DL/Bosses/PossessedUndead/MI_PossessedUndead_Grave") },
		{ TEXT("Red dragon"), R::Boss, DL_BOSSMODEL("RedDragon"), DL_BOSSANIMS("RedDragon"), 1.0f, false, true },
		{ TEXT("Red dragon (twin pyre)"), R::Boss, DL_BOSSMODEL("RedDragon"), DL_BOSSANIMS("RedDragon"), 0.55f, false, true,
			TEXT("/Game/DL/Bosses/RedDragon/MI_RedDragon_Ash") },
		{ TEXT("Frost wyrmling"), R::Normal, DL_BOSSMODEL("RedDragon"), DL_BOSSANIMS("RedDragon"), 0.3f, false, true,
			TEXT("/Game/DL/Bosses/RedDragon/MI_RedDragon_Frost") },
		{ TEXT("Undead wizard"), R::Boss, DL_BOSSMODEL("UndeadWizard"), DL_BOSSANIMS("UndeadWizard"), 1.2f, true, true },
		{ TEXT("Cursed bishop"), R::Elite, DL_BOSSMODEL("CursedBishop"), DL_BOSSANIMS("CursedBishop"), 1.3f, false, true },
		{ TEXT("Dragon nemesis"), R::Boss, DL_BOSSMODEL("DragonNemesis"), DL_BOSSANIMS("DragonNemesis"), 1.3f, false, true },
		{ TEXT("Aetherion nemesis"), R::Boss, DL_BOSSMODEL("AetherionNemesis"), DL_BOSSANIMS("AetherionNemesis"), 1.3f, false, true },
		{ TEXT("Varkhen"), R::Boss, DL_BOSSMODEL("Varkhen"), DL_BOSSANIMS("Varkhen"), 1.3f, false, true,
			TEXT("/Game/DL/Bosses/Varkhen/MI_Varkhen_Bright") },

		// ---- New creatures (fix pack creatures_new, 8 Dec; Whitie's Downloads\NEW models). Named only, mapped by enemy id in
		// [DeathlessLands.EnemyLooks]. A slot whose model is not imported is skipped (the enemy keeps a random look). ----
		// Rats: Hearthmere Undercroft (Sewer Rat, Rat Matriarch, Bloated Gnawbelly) and Stormcrown wreck rats.
		{ TEXT("Rat"), R::Normal, DL_CREATURE("Rat"), DL_CREATUREANIMS("Rat"), 1.0f, false, true },
		{ TEXT("Rat (large)"), R::Normal, DL_CREATURE("Rat"), DL_CREATUREANIMS("Rat"), 1.6f, false, true,
			TEXT("/Game/DL/Creatures/Rat/MI_Rat_Wreck") },
		{ TEXT("Rat matriarch"), R::Elite, DL_CREATURE("Rat"), DL_CREATUREANIMS("Rat"), 2.6f, false, true,
			TEXT("/Game/DL/Creatures/Rat/MI_Rat_Matriarch") },
		// ---- Owned packs that never had an enemy look (fix pack creatures_new v2, 8 Dec). Native clips, no import needed. ----
		{ TEXT("Boar"), R::Normal, TEXT("/Game/AnimalVarietyPack/Pig/Meshes/SK_Pig"), TEXT("/Game/AnimalVarietyPack/Pig/Animations"),
			TEXT("ANIM_Pig_IdleBreathe"), TEXT("ANIM_Pig_Run"), { TEXT("ANIM_Pig_attack"), TEXT("ANIM_Pig_ComboAttackForward"), TEXT("ANIM_Pig_JumpAttack"), nullptr }, TEXT("ANIM_Pig_SniffleforFood"), TEXT("ANIM_Pig_Death"), 1.00f, false, true },
		{ TEXT("Boar (thorn)"), R::Elite, TEXT("/Game/AnimalVarietyPack/Pig/Meshes/SK_Pig"), TEXT("/Game/AnimalVarietyPack/Pig/Animations"),
			TEXT("ANIM_Pig_IdleBreathe"), TEXT("ANIM_Pig_Run"), { TEXT("ANIM_Pig_attack"), TEXT("ANIM_Pig_ComboAttackForward"), TEXT("ANIM_Pig_JumpAttack"), nullptr }, TEXT("ANIM_Pig_SniffleforFood"), TEXT("ANIM_Pig_Death"), 1.40f, false, true },
		{ TEXT("Fox"), R::Normal, TEXT("/Game/AnimalVarietyPack/Fox/Meshes/SK_Fox"), TEXT("/Game/AnimalVarietyPack/Fox/Animations"),
			TEXT("ANIM_Fox_IdleAggressive"), TEXT("ANIM_Fox_Run"), { TEXT("ANIM_Fox_Bite"), TEXT("ANIM_Fox_RunBite"), TEXT("ANIM_Fox_JumpBite"), nullptr }, TEXT("ANIM_Fox_IdleLookAround"), TEXT("ANIM_Fox_Death"), 1.00f, false, true },
		{ TEXT("Fox (spirit)"), R::Normal, TEXT("/Game/AnimalVarietyPack/Fox/Meshes/SK_Fox"), TEXT("/Game/AnimalVarietyPack/Fox/Animations"),
			TEXT("ANIM_Fox_IdleAggressive"), TEXT("ANIM_Fox_Run"), { TEXT("ANIM_Fox_Bite"), TEXT("ANIM_Fox_RunBite"), TEXT("ANIM_Fox_JumpBite"), nullptr }, TEXT("ANIM_Fox_IdleLookAround"), TEXT("ANIM_Fox_Death"), 1.50f, false, true },
		{ TEXT("Fox (corrupted)"), R::Boss, TEXT("/Game/AnimalVarietyPack/Fox/Meshes/SK_Fox"), TEXT("/Game/AnimalVarietyPack/Fox/Animations"),
			TEXT("ANIM_Fox_IdleAggressive"), TEXT("ANIM_Fox_Run"), { TEXT("ANIM_Fox_Bite"), TEXT("ANIM_Fox_RunBite"), TEXT("ANIM_Fox_JumpBite"), nullptr }, TEXT("ANIM_Fox_IdleLookAround"), TEXT("ANIM_Fox_Death"), 3.00f, false, true },
		{ TEXT("Crocodile"), R::Normal, TEXT("/Game/AfricanAnimalsPack/Crocodile/Meshes/SK_Crocodile"), TEXT("/Game/AfricanAnimalsPack/Crocodile/Animations"),
			TEXT("ANIM_Crocodile_Idle"), TEXT("ANIM_Crocodile_Walk"), { TEXT("ANIM_Crocodile_Bite"), TEXT("ANIM_Crocodile_BiteForward"), TEXT("ANIM_Crocodile_BiteHigh"), nullptr }, TEXT("ANIM_Crocodile_IdleRest1"), TEXT("ANIM_Crocodile_Death"), 1.00f, false, true },
		{ TEXT("Crocodile (bog)"), R::Normal, TEXT("/Game/AfricanAnimalsPack/Crocodile/Meshes/SK_Crocodile"), TEXT("/Game/AfricanAnimalsPack/Crocodile/Animations"),
			TEXT("ANIM_Crocodile_Idle"), TEXT("ANIM_Crocodile_Walk"), { TEXT("ANIM_Crocodile_Bite"), TEXT("ANIM_Crocodile_BiteForward"), TEXT("ANIM_Crocodile_BiteHigh"), nullptr }, TEXT("ANIM_Crocodile_IdleRest1"), TEXT("ANIM_Crocodile_Death"), 1.00f, false, true,
			TEXT("/Game/AfricanAnimalsPack/Crocodile/Materials/M_CrocodileDirty") },
		{ TEXT("Crocodile (small)"), R::Normal, TEXT("/Game/AfricanAnimalsPack/Crocodile/Meshes/SK_Crocodile"), TEXT("/Game/AfricanAnimalsPack/Crocodile/Animations"),
			TEXT("ANIM_Crocodile_Idle"), TEXT("ANIM_Crocodile_Walk"), { TEXT("ANIM_Crocodile_Bite"), TEXT("ANIM_Crocodile_BiteForward"), TEXT("ANIM_Crocodile_BiteHigh"), nullptr }, TEXT("ANIM_Crocodile_IdleRest1"), TEXT("ANIM_Crocodile_Death"), 0.55f, false, true },
		{ TEXT("Lioness"), R::Normal, TEXT("/Game/AfricanAnimalsPack/LionAndLioness/Meshes/SK_Lioness_LOD0"), TEXT("/Game/AfricanAnimalsPack/LionAndLioness/Animations"),
			TEXT("ANIM_Lion_IdleBreathe"), TEXT("ANIM_Lion_Run"), { TEXT("ANIM_Lion_Bite"), TEXT("ANIM_Lion_ClawsAttack"), TEXT("ANIM_Lion_JumpAttack"), nullptr }, TEXT("ANIM_Lion_Roar"), TEXT("ANIM_Lion_Death"), 1.00f, false, true },
		{ TEXT("Lion"), R::Elite, TEXT("/Game/AfricanAnimalsPack/LionAndLioness/Meshes/SK_Lion_LOD0"), TEXT("/Game/AfricanAnimalsPack/LionAndLioness/Animations"),
			TEXT("ANIM_Lion_IdleBreathe"), TEXT("ANIM_Lion_Run"), { TEXT("ANIM_Lion_Bite"), TEXT("ANIM_Lion_ClawsAttack"), TEXT("ANIM_Lion_JumpAttack"), nullptr }, TEXT("ANIM_Lion_Roar"), TEXT("ANIM_Lion_Death"), 1.15f, false, true },
		{ TEXT("Rhinoceros"), R::Normal, TEXT("/Game/AfricanAnimalsPack/Rhinoceros/Meshes/SK_Rhinoceros"), TEXT("/Game/AfricanAnimalsPack/Rhinoceros/Animations"),
			TEXT("ANIM_Rhinoceros_IdleBreathe"), TEXT("ANIM_Rhinoceros_Run"), { TEXT("ANIM_Rhinoceros_Attack1"), TEXT("ANIM_Rhinoceros_Attack2"), TEXT("ANIM_Rhinoceros_Attack2HitCombo"), nullptr }, TEXT("ANIM_Rhinoceros_IdleLookForFood"), TEXT("ANIM_Rhinoceros_Death"), 1.00f, false, true },
		{ TEXT("Barghest"), R::Normal, TEXT("/Game/QuadrapedCreatures/Barghest/Meshes/SK_BARGHEST"), TEXT("/Game/QuadrapedCreatures/Barghest/Animations"),
			TEXT("BARGHEST_idleAggressive"), TEXT("BARGHEST_run"), { TEXT("BARGHEST_biteNormal"), TEXT("BARGHEST_biteAggressive"), TEXT("BARGHEST_jumpBiteAggressive"), TEXT("BARGHEST_runBite") }, TEXT("BARGHEST_idleLookAround"), TEXT("BARGHEST_deathAggressive"), 1.00f, false, true },
		{ TEXT("Barghest (large)"), R::Elite, TEXT("/Game/QuadrapedCreatures/Barghest/Meshes/SK_BARGHEST"), TEXT("/Game/QuadrapedCreatures/Barghest/Animations"),
			TEXT("BARGHEST_idleAggressive"), TEXT("BARGHEST_run"), { TEXT("BARGHEST_biteNormal"), TEXT("BARGHEST_biteAggressive"), TEXT("BARGHEST_jumpBiteAggressive"), TEXT("BARGHEST_runBite") }, TEXT("BARGHEST_idleLookAround"), TEXT("BARGHEST_deathAggressive"), 1.35f, false, true },
		{ TEXT("Griffon"), R::Elite, TEXT("/Game/QuadrapedCreatures/Griffon/Meshes/SK_Griffon"), TEXT("/Game/QuadrapedCreatures/Griffon/Animations"),
			TEXT("ANIM_Griffon_Idle"), TEXT("ANIM_Griffon_Gallop"), { TEXT("ANIM_Griffon_BiteAttack"), TEXT("ANIM_Griffon_LeftClawsAttack"), TEXT("ANIM_Griffon_RightClawsAttack"), TEXT("ANIM_Griffon_2HitComboAttack") }, TEXT("ANIM_Griffon_FlyStationaryClawsAttack"), TEXT("ANIM_Griffon_Death"), 1.00f, false, true },
		{ TEXT("Mountain dragon (small)"), R::Normal, TEXT("/Game/QuadrapedCreatures/MountainDragon/Meshes/SK_MOUNTAIN_DRAGON"), TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations"),
			TEXT("ANIM_MOUNTAIN_DRAGON_idleBreathe"), TEXT("ANIM_MOUNTAIN_DRAGON_run"), { TEXT("ANIM_MOUNTAIN_DRAGON_bite"), TEXT("ANIM_MOUNTAIN_DRAGON_LeftClawsAttackForward"), TEXT("ANIM_MOUNTAIN_DRAGON_rightClawsAttackForward"), nullptr }, TEXT("ANIM_MOUNTAIN_DRAGON_spitFireBall"), TEXT("ANIM_MOUNTAIN_DRAGON_death"), 0.40f, false, true },
		{ TEXT("Terror bringer"), R::Boss, TEXT("/Game/FourEvilDragonsPBR/Meshes/DragonTheTerrorBringer/DragonTheTerrorBringerSK"), TEXT("/Game/FourEvilDragonsPBR/Animations/DragonTheTerrorBringer"),
			TEXT("Idle01Anim"), TEXT("RunAnim"), { TEXT("AttackMouthAnim"), TEXT("AttackWingClawAnim"), TEXT("AttackFlameAnim"), nullptr }, TEXT("ScreamAnim"), TEXT("DieAnim"), 1.00f, false, true },
		{ TEXT("Soul eater"), R::Boss, TEXT("/Game/FourEvilDragonsPBR/Meshes/DrangonTheSoulEater/DragonTheSoulEaterSK"), TEXT("/Game/FourEvilDragonsPBR/Animations/DragonTheSoulEater"),
			TEXT("Idle01Anim"), TEXT("RunAnim"), { TEXT("AttackMouthAnim"), TEXT("AttackTailAnim"), TEXT("AttackFireBallAnim"), nullptr }, TEXT("ScreamAnim"), TEXT("DieAnim"), 0.80f, false, true },
		{ TEXT("Usurper"), R::Boss, TEXT("/Game/FourEvilDragonsPBR/Meshes/DragonTheUsurper/DragonTheUsurperSK"), TEXT("/Game/FourEvilDragonsPBR/Animations/DragonTheUsurper"),
			TEXT("Idle01Anim"), TEXT("RunAnim"), { TEXT("AttackMouthAnim"), TEXT("AttackHandAnim"), TEXT("AttackFlameAnim"), nullptr }, TEXT("ScreamAnim"), TEXT("DieAnim"), 1.30f, false, true },
		{ TEXT("Nightmare"), R::Boss, TEXT("/Game/FourEvilDragonsPBR/Meshes/DragonTheNightmare/DragonTheNightmareSK"), TEXT("/Game/FourEvilDragonsPBR/Animations/DragonTheNightmare"),
			TEXT("Idle01Anim"), TEXT("RunAnim"), { TEXT("AttackMouthAnim"), TEXT("AttackHandAnim"), TEXT("AttackHornAnim"), nullptr }, TEXT("ScreamAnim"), TEXT("DieAnim"), 1.00f, false, true },
		{ TEXT("Kraken"), R::Boss, TEXT("/Game/Kraken/Meshes/KRAKEN"), TEXT("/Game/Kraken/Animations"),
			TEXT("KRAKEN_idle"), TEXT("KRAKEN_walk"), { TEXT("KRAKEN_smashAttack"), TEXT("KRAKEN_sweepAttack"), TEXT("KRAKEN_sweepAttack2HitCombo"), TEXT("KRAKEN_sweepSmashAttack3HitCombo") }, TEXT("KRAKEN_smashAttackForward"), TEXT("KRAKEN_death"), 1.00f, false, true },
		// ---- Imported / retargeted by Tools/creatures_new (clips A_<Key>_<Role> under /Game/DL/Creatures/<Key>/Anims). ----
		{ TEXT("Hyena"), R::Normal, DL_CREATURE("Hyena"), DL_CREATUREANIMS("Hyena"), 1.00f, false, true },
		{ TEXT("Hyena (ash)"), R::Normal, DL_CREATURE("Hyena"), DL_CREATUREANIMS("Hyena"), 1.10f, false, true,
			TEXT("/Game/DL/Creatures/Hyena/MI_Hyena_Ash") },
		{ TEXT("Mushroom demon"), R::Normal, DL_CREATURE("MushroomDemon"), DL_CREATUREANIMS("MushroomDemon"), 1.00f, false, true },
		{ TEXT("Mushroom demon (large)"), R::Elite, DL_CREATURE("MushroomDemon"), DL_CREATUREANIMS("MushroomDemon"), 1.50f, false, true },
		{ TEXT("Goblin"), R::Normal, TEXT("/Game/Swampgoblin/Mesh/SK_swampgoblin"), TEXT("/Game/DL/Creatures/Goblin/Anims"), DL_CREATUREANIMS("Goblin"), 1.00f, false, true },
		{ TEXT("Goblin (large)"), R::Elite, TEXT("/Game/Swampgoblin/Mesh/SK_swampgoblin"), TEXT("/Game/DL/Creatures/Goblin/Anims"), DL_CREATUREANIMS("Goblin"), 1.50f, false, true },
		{ TEXT("Marchosias"), R::Normal, TEXT("/Game/Ancient_Marchosias/SkeletalMeshes/SK_Marchosias"), TEXT("/Game/DL/Creatures/Marchosias/Anims"), DL_CREATUREANIMS("Marchosias"), 1.00f, false, true },
		{ TEXT("Marchosias (small)"), R::Normal, TEXT("/Game/Ancient_Marchosias/SkeletalMeshes/SK_Marchosias"), TEXT("/Game/DL/Creatures/Marchosias/Anims"), DL_CREATUREANIMS("Marchosias"), 0.70f, false, true },
		{ TEXT("Marchosias (large)"), R::Elite, TEXT("/Game/Ancient_Marchosias/SkeletalMeshes/SK_Marchosias"), TEXT("/Game/DL/Creatures/Marchosias/Anims"), DL_CREATUREANIMS("Marchosias"), 1.50f, false, true },
		{ TEXT("Knight"), R::Normal, TEXT("/Game/Warrior/Mesh/SK_Warrior"), TEXT("/Game/DL/Creatures/Knight/Anims"), DL_CREATUREANIMS("Knight"), 1.00f, false, true },
		{ TEXT("Knight (large)"), R::Elite, TEXT("/Game/Warrior/Mesh/SK_Warrior"), TEXT("/Game/DL/Creatures/Knight/Anims"), DL_CREATUREANIMS("Knight"), 1.30f, false, true },
		{ TEXT("Monster brute (large)"), R::Elite, TEXT("/Game/Monster/Mesh/SKM_Monster"), TEXT("/Game/DL/Creatures/MonsterBrute/Anims"), DL_CREATUREANIMS("MonsterBrute"), 1.40f, false, true },
		{ TEXT("Monster brute (huge)"), R::Boss, TEXT("/Game/Monster/Mesh/SKM_Monster"), TEXT("/Game/DL/Creatures/MonsterBrute/Anims"), DL_CREATUREANIMS("MonsterBrute"), 3.00f, false, true },
		// 8 free slots for later models (each: normal / large / huge / ranged). Creature01 = BaldricBell ratman (wreck rats).
		DL_CREATURE_SLOT("Creature01") DL_CREATURE_SLOT("Creature02") DL_CREATURE_SLOT("Creature03") DL_CREATURE_SLOT("Creature04")
		DL_CREATURE_SLOT("Creature05") DL_CREATURE_SLOT("Creature06") DL_CREATURE_SLOT("Creature07") DL_CREATURE_SLOT("Creature08")
	};
	// ForcedLook is replicated as int8.
	static_assert(UE_ARRAY_COUNT(AllLooks) <= 127, "ForcedLook is an int8: too many enemy looks");

	// PerfP1: loads go through UDLAssetKeepAlive. A look that was loaded once stays in memory for the session, so an
	// enemy that respawns after GC dropped its Paragon mesh/anims no longer re-loads them from disk on the game thread
	// (a FlushAsyncLoading hitch each time), and a missing pack path is not tried again on every spawn.
	template <typename T>
	T* LoadAsset(const UObject* Ctx, const TCHAR* Dir, const TCHAR* Name)
	{
		if (!Name)
		{
			return nullptr;
		}
		const FString Path = Dir ? FString::Printf(TEXT("%s/%s.%s"), Dir, Name, Name) : FString::Printf(TEXT("%s.%s"), Name, *FPaths::GetBaseFilename(Name));
		return Cast<T>(UDLAssetKeepAlive::LoadCached(Ctx, T::StaticClass(), Path));
	}
}

// ---- hit_impacts (8 Dec): look watchdog. Packaged build 1903 showed "Scar Husk" (look Creature05 (large): possessed
// undead mesh + retargeted Zombie Animation Pack clips) as a name plate with NO body. Mesh and clips are cooked, so the
// posed body itself was broken (retarget scale / root offset puts it far away or collapses it). Clients now check every
// freshly applied look; a broken one is remembered for the session and swapped for its fallback look.
namespace
{
	TSet<int32>& BrokenLooks()
	{
		static TSet<int32> Set;
		return Set;
	}

	int32 FindLookIndex(const FString& Name)
	{
		for (int32 i = 0; i < UE_ARRAY_COUNT(AllLooks); ++i)
		{
			if (Name.Equals(AllLooks[i].Name, ESearchCase::IgnoreCase)) { return i; }
		}
		return INDEX_NONE;
	}

	// [DeathlessLands.EnemyLooks] +Fallback=<Look name>=<Look name>: what a broken look turns into (read once).
	int32 FallbackLookFor(int32 LookIndex)
	{
		static TMap<FString, FString> Map;
		static bool bRead = false;
		if (!bRead && GConfig)
		{
			bRead = true;
			TArray<FString> Lines;
			GConfig->GetArray(TEXT("DeathlessLands.EnemyLooks"), TEXT("Fallback"), Lines, GGameIni);
			for (const FString& Line : Lines)
			{
				FString From, To;
				if (Line.Split(TEXT("="), &From, &To))
				{
					Map.Add(From.TrimStartAndEnd().ToLower(), To.TrimStartAndEnd());
				}
			}
		}
		if (LookIndex < 0 || LookIndex >= UE_ARRAY_COUNT(AllLooks)) { return INDEX_NONE; }
		FString Name = FString(AllLooks[LookIndex].Name).ToLower();
		const FString* To = Map.Find(Name);
		if (!To)
		{
			// "Creature05 (large)" falls back like "Creature05" when it has no own line.
			int32 Paren = INDEX_NONE;
			if (Name.FindChar(TEXT('('), Paren)) { To = Map.Find(Name.Left(Paren).TrimEnd()); }
		}
		const int32 Index = To ? FindLookIndex(*To) : INDEX_NONE;
		return (Index != INDEX_NONE && !BrokenLooks().Contains(Index)) ? Index : INDEX_NONE;
	}
}

bool ADLEnemyCharacter::IsLookMarkedBroken(int32 LookIndex)
{
	return BrokenLooks().Contains(LookIndex);
}

void ADLEnemyCharacter::ForceLookByName(const FString& LookName)
{
	for (int32 i = 0; i < UE_ARRAY_COUNT(AllLooks); ++i)
	{
		if (LookName.Equals(AllLooks[i].Name, ESearchCase::IgnoreCase))
		{
			ForcedLook = (int8)i;
			return;
		}
	}
}

bool ADLEnemyCharacter::ForceLookForEnemyId(FName EnemyId)
{
	if (EnemyId.IsNone())
	{
		return false;
	}
	// EnemyId -> look name, read once from DefaultGame.ini (edit there to remap without a compile).
	static TMap<FName, FString> Map;
	static bool bRead = false;
	if (!bRead && GConfig)
	{
		bRead = true;
		TArray<FString> Lines;
		GConfig->GetArray(TEXT("DeathlessLands.EnemyLooks"), TEXT("Look"), Lines, GGameIni);
		for (const FString& Line : Lines)
		{
			FString Id, Name;
			if (Line.Split(TEXT("="), &Id, &Name))
			{
				Map.Add(FName(*Id.TrimStartAndEnd()), Name.TrimStartAndEnd());
			}
		}
	}
	const FString* LookName = Map.Find(EnemyId);
	if (!LookName)
	{
		return false;
	}
	for (int32 i = 0; i < UE_ARRAY_COUNT(AllLooks); ++i)
	{
		if (!LookName->Equals(AllLooks[i].Name, ESearchCase::IgnoreCase))
		{
			continue;
		}
		// creatures_new: the mesh AND its idle clip must exist (a pack mesh whose retargeted clips are not made yet would T-pose).
		const FString IdlePath = (AllLooks[i].AnimDir && AllLooks[i].Idle) ? FString::Printf(TEXT("%s/%s"), AllLooks[i].AnimDir, AllLooks[i].Idle) : FString();
		const TCHAR* Missing = !FPackageName::DoesPackageExist(AllLooks[i].Mesh) ? AllLooks[i].Mesh
			: (!IdlePath.IsEmpty() && !FPackageName::DoesPackageExist(IdlePath)) ? *IdlePath : nullptr;
		if (Missing)
		{
			static TSet<FName> Warned;
			if (!Warned.Contains(EnemyId))
			{
				Warned.Add(EnemyId);
				UE_LOG(LogTemp, Warning, TEXT("EnemyLooks: %s -> '%s' but %s is not imported; random look used"), *EnemyId.ToString(), **LookName, Missing);
			}
			return false;
		}
		ForcedLook = (int8)i;
		return true;
	}
	UE_LOG(LogTemp, Warning, TEXT("EnemyLooks: %s -> unknown look '%s'"), *EnemyId.ToString(), **LookName);
	return false;
}

int32 ADLEnemyCharacter::GetNumLooks()
{
	return UE_ARRAY_COUNT(AllLooks);
}

FString ADLEnemyCharacter::GetLookName(int32 LookIndex)
{
	return (LookIndex >= 0 && LookIndex < UE_ARRAY_COUNT(AllLooks)) ? FString(AllLooks[LookIndex].Name) : FString();
}

EDLEnemyRank ADLEnemyCharacter::GetLookRank(int32 LookIndex)
{
	return (LookIndex >= 0 && LookIndex < UE_ARRAY_COUNT(AllLooks)) ? AllLooks[LookIndex].Rank : EDLEnemyRank::Normal;
}

bool ADLEnemyCharacter::ApplyModel()
{
	const FDLEnemyLook* Look = nullptr;
	USkeletalMesh* Model = nullptr;
	// hit_impacts: when the forced look is broken on this machine, the capsule still fits the forced (server's) look so
	// collision and feet height match the server; only the visible model is swapped.
	const FDLEnemyLook* FitLook = nullptr;
	USkeletalMesh* FitModel = nullptr;

	if (ForcedLook >= 0 && ForcedLook < UE_ARRAY_COUNT(AllLooks))
	{
		Look = &AllLooks[ForcedLook];
		Model = LoadAsset<USkeletalMesh>(this, nullptr, Look->Mesh);
		if (Model && BrokenLooks().Contains(ForcedLook))
		{
			FitLook = Look;
			FitModel = Model;
			Model = nullptr;
			const int32 Fallback = FallbackLookFor(ForcedLook);
			if (Fallback != INDEX_NONE)
			{
				Look = &AllLooks[Fallback];
				Model = LoadAsset<USkeletalMesh>(this, nullptr, Look->Mesh);
			}
		}
	}
	if (!Model)	// no forced look, or its pack is missing here: the random look of this rank
	{
		// Pick among the looks of this rank; if that pack is missing, walk on to the next one.
		TArray<const FDLEnemyLook*> Candidates;
		for (const FDLEnemyLook& Candidate : AllLooks)
		{
			if (Candidate.Rank == Rank && !Candidate.bNamedOnly && !BrokenLooks().Contains(int32(&Candidate - AllLooks)))
			{
				Candidates.Add(&Candidate);
			}
		}
		for (int32 i = 0; i < Candidates.Num() && !Model; ++i)
		{
			Look = Candidates[(LookVariant + i) % Candidates.Num()];
			Model = LoadAsset<USkeletalMesh>(this, nullptr, Look->Mesh);
		}
	}
	if (!Look || !Model)
	{
		return false;
	}
	bRangedAttack = Look->bRanged;


	if (!Model)
	{
		return false;
	}
	if (bModelApplied && GetMesh()->GetSkeletalMeshAsset() == Model)
	{
		return true;
	}
	bModelApplied = true;

	GetMesh()->SetAnimInstanceClass(nullptr);
	GetMesh()->EmptyOverrideMaterials();
	GetMesh()->SetSkeletalMeshAsset(Model);
	if ((!FitLook || !FitModel) && FitLookOverride >= 0 && FitLookOverride < UE_ARRAY_COUNT(AllLooks))
	{
		FitLook = &AllLooks[FitLookOverride];
		FitModel = LoadAsset<USkeletalMesh>(this, nullptr, FitLook->Mesh);
	}
	if (!FitLook || !FitModel)
	{
		FitLook = Look;
		FitModel = Model;
	}
	AppliedLook = (int8)(Look - AllLooks);
	bRangedAttack = FitLook->bRanged;	// behaviour follows the look the server chose
	SetActorScale3D(FVector(FitLook->Scale));
	// A substituted model keeps its own size inside the forced look's actor scale.
	GetMesh()->SetRelativeScale3D(FVector(Look->Scale / FMath::Max(0.01f, FitLook->Scale)));
	if (Look->Material && GetNetMode() != NM_DedicatedServer)
	{
		if (UMaterialInterface* Tint = LoadAsset<UMaterialInterface>(this, nullptr, Look->Material))
		{
			for (int32 Slot = 0; Slot < GetMesh()->GetNumMaterials(); ++Slot)
			{
				GetMesh()->SetMaterial(Slot, Tint);
			}
		}
	}

	// Fit the capsule to the model (feet at the mesh origin).
	const FBoxSphereBounds Bounds = FitModel->GetBounds();
	const float Height = FMath::Clamp((float)(Bounds.Origin.Z + Bounds.BoxExtent.Z) * 0.92f, 110.f, 420.f);
	const float HalfHeight = Height * 0.5f;
	const float Radius = FMath::Clamp((float)FMath::Min(Bounds.BoxExtent.X, Bounds.BoxExtent.Y) * 0.55f, 30.f, HalfHeight * 0.55f);
	GetCapsuleComponent()->SetCapsuleSize(Radius, HalfHeight);
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -HalfHeight), FRotator(0.f, -90.f, 0.f));
	RankLight->SetRelativeLocation(FVector(0.f, 0.f, HalfHeight * 0.5f));

	GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	bSingleNodeAnims = true;
	CurrentLoop = nullptr;

	if (GetNetMode() != NM_DedicatedServer)
	{
		IdleAnim = LoadAsset<UAnimSequenceBase>(this, Look->AnimDir, Look->Idle);
		RunAnim = LoadAsset<UAnimSequenceBase>(this, Look->AnimDir, Look->Run);
		DeathAnim = LoadAsset<UAnimSequenceBase>(this, Look->AnimDir, Look->Death);
		SpecialAnim = LoadAsset<UAnimSequenceBase>(this, Look->AnimDir, Look->Special);
		AttackAnims.Reset();
		for (const TCHAR* Name : Look->Attacks)
		{
			if (UAnimSequenceBase* Attack = LoadAsset<UAnimSequenceBase>(this, Look->AnimDir, Name))
			{
				AttackAnims.Add(Attack);
			}
		}
		UpdateLoopAnim();

		// hit_impacts: look watchdog (clients only, cheap, twice: idle pose, then after it may have started running).
		if (UWorld* World = GetWorld())
		{
			SavedAnimTickOption = (uint8)GetMesh()->VisibilityBasedAnimTickOption;
			GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			World->GetTimerManager().SetTimer(LookCheckTimer, FTimerDelegate::CreateUObject(this, &ADLEnemyCharacter::CheckLookSanity, 0), 0.7f, false);
		}
	}
	return true;
}

void ADLEnemyCharacter::CheckLookSanity(int32 Pass)
{
	USkeletalMeshComponent* M = GetMesh();
	UWorld* World = GetWorld();
	if (!M || !World || IsDead() || !bModelApplied || AppliedLook < 0 || GetNetMode() == NM_DedicatedServer)
	{
		if (M) { M->VisibilityBasedAnimTickOption = (EVisibilityBasedAnimTickOption)SavedAnimTickOption; }
		return;
	}
	FString Why;
	const USkeletalMesh* Asset = M->GetSkeletalMeshAsset();
	if (!Asset)
	{
		Why = TEXT("no mesh");
	}
	else
	{
		FSkeletalMeshRenderData* RD = const_cast<USkeletalMesh*>(Asset)->GetResourceForRendering();
		if (!RD || RD->LODRenderData.Num() == 0 || RD->LODRenderData[0].GetNumVertices() == 0)
		{
			Why = TEXT("mesh has no render data (not cooked fully)");
		}
		else if (Asset->GetBounds().BoxExtent.GetMax() < 3.f)
		{
			Why = TEXT("mesh is tiny (import scale)");
		}
	}
	if (Why.IsEmpty())
	{
		const TArray<FTransform>& Bones = M->GetComponentSpaceTransforms();
		if (Bones.Num() > 1)
		{
			FBox Box(ForceInit);
			const FTransform CT = M->GetComponentTransform();
			for (const FTransform& T : Bones)
			{
				Box += CT.TransformPosition(T.GetLocation());
			}
			const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const float Dist = FVector::Dist(Box.GetCenter(), GetActorLocation());
			const float Size = Box.GetSize().GetMax();
			if (Dist > FMath::Max(600.f, Half * 6.f))
			{
				Why = FString::Printf(TEXT("posed body is %.0f m away from the enemy (animation/retarget scale)"), Dist / 100.f);
			}
			else if (Size < 4.f)
			{
				Why = TEXT("posed body collapsed to a point");
			}
			else if (Size > FMath::Max(4000.f, Half * 40.f))
			{
				Why = FString::Printf(TEXT("posed body is %.0f m big (animation/retarget scale)"), Size / 100.f);
			}
		}
	}
	if (Why.IsEmpty())
	{
		if (Pass == 0)
		{
			World->GetTimerManager().SetTimer(LookCheckTimer, FTimerDelegate::CreateUObject(this, &ADLEnemyCharacter::CheckLookSanity, 1), 1.8f, false);
		}
		else
		{
			M->VisibilityBasedAnimTickOption = (EVisibilityBasedAnimTickOption)SavedAnimTickOption;
		}
		return;
	}
	const int32 Bad = AppliedLook;
	BrokenLooks().Add(Bad);
	UE_LOG(LogTemp, Warning, TEXT("EnemyLooks: look '%s' on '%s' is broken here (%s); switching to its fallback for this session"),
		AllLooks[Bad].Name, *EnemyName, *Why);
	M->VisibilityBasedAnimTickOption = (EVisibilityBasedAnimTickOption)SavedAnimTickOption;
	if (FitLookOverride < 0)
	{
		FitLookOverride = (int8)Bad;	// keep the capsule the server uses
	}
	bModelApplied = false;
	CurrentLoop = nullptr;
	ApplyRankLook();
}

void ADLEnemyCharacter::UpdateLoopAnim()
{
	if (!bSingleNodeAnims || IsDead() || !GetWorld() || GetWorld()->GetTimeSeconds() < OneShotEndTime)
	{
		return;
	}
	const float Speed = GetVelocity().Size2D();
	UAnimSequenceBase* Desired = (Speed > 25.f && RunAnim) ? RunAnim.Get() : IdleAnim.Get();
	if (Desired && Desired != CurrentLoop)
	{
		GetMesh()->PlayAnimation(Desired, true);
		CurrentLoop = Desired;
	}
	if (CurrentLoop && CurrentLoop == RunAnim)
	{
		GetMesh()->SetPlayRate(FMath::Clamp(Speed / 400.f, 0.6f, 1.6f));
	}
}

void ADLEnemyCharacter::PlayActionLocal(FName ActionId, float Duration)
{
	if (!bSingleNodeAnims || IsDead())
	{
		return;
	}
	UAnimSequenceBase* Sequence = nullptr;
	if (ActionId == TEXT("EnemySlam") && SpecialAnim)
	{
		Sequence = SpecialAnim;
	}
	else if (AttackAnims.Num() > 0)
	{
		Sequence = AttackAnims[FMath::RandRange(0, AttackAnims.Num() - 1)];
	}
	if (!Sequence)
	{
		return;
	}
	const float Length = FMath::Max(0.1f, Sequence->GetPlayLength());
	const float Rate = FMath::Clamp(Length / FMath::Max(0.2f, Duration), 0.5f, 3.f);
	GetMesh()->PlayAnimation(Sequence, false);
	GetMesh()->SetPlayRate(Rate);
	OneShotEndTime = GetWorld()->GetTimeSeconds() + Length / Rate;
	CurrentLoop = nullptr;
}

void ADLEnemyCharacter::OnDeathVisuals()
{
	const bool bFirstDeathVisuals = !bDeathVisualsPlayed;
	Super::OnDeathVisuals();
	if (bFirstDeathVisuals && CreatureVoice && GetNetMode() != NM_DedicatedServer && !FindComponentByClass<UDLEnemyBrainComponent>())
	{
		CreatureVoice->PlayVoice(EDLCreatureVoice::Death);
	}
	const UDLRagdollSubsystem* Ragdolls = UDLRagdollSubsystem::Get(this);
	const bool bRagdoll = Ragdolls && Ragdolls->IsRagdoll(this);
	if (bSingleNodeAnims && DeathAnim && !bRagdoll && GetNetMode() != NM_DedicatedServer)
	{
		GetMesh()->PlayAnimation(DeathAnim, false);
		GetMesh()->SetPlayRate(1.f);
		OneShotEndTime = TNumericLimits<float>::Max();
		CurrentLoop = nullptr;
	}
}

void ADLEnemyCharacter::ApplyRankLook()
{
	const bool bRealModel = ApplyModel();

	if (!bRealModel)
	{
		// Fallback look: grey mannequin, bigger for elites and bosses.
		float Scale = 1.f;
		switch (Rank)
		{
		case EDLEnemyRank::Elite: Scale = 1.3f; break;
		case EDLEnemyRank::Boss:  Scale = 2.0f; break;
		default: break;
		}
		SetActorScale3D(FVector(Scale));

		if (GetNetMode() != NM_DedicatedServer)
		{
			static TWeakObjectPtr<UMaterialInterface> GreyMaterial;
			if (!GreyMaterial.IsValid())
			{
				GreyMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
			}
			if (GreyMaterial.IsValid())
			{
				for (int32 i = 0; i < GetMesh()->GetNumMaterials(); ++i)
				{
					GetMesh()->SetMaterial(i, GreyMaterial.Get());
				}
			}
		}
	}

	// Elites and bosses glow in their element colour.
	if (Rank != EDLEnemyRank::Normal)
	{
		RankLight->SetLightColor(DLUtil::ElementColor(Element));
		RankLight->SetIntensity(Rank == EDLEnemyRank::Boss ? 9000.f : 5000.f);
		RankLight->SetAttenuationRadius(Rank == EDLEnemyRank::Boss ? 520.f : 380.f);
	}

	UpdateMapMarker();
}

void ADLEnemyCharacter::UpdateMapMarker()
{
	// Minimap markers are client-side UI data; runs from BeginPlay and OnRep_Rank.
	if (GetNetMode() == NM_DedicatedServer || !GetWorld())
	{
		return;
	}
	const bool bWantMarker = Rank == EDLEnemyRank::Elite || Rank == EDLEnemyRank::Named || Rank == EDLEnemyRank::Boss;
	if (!bWantMarker)
	{
		if (MapMarker)
		{
			MapMarker->DestroyComponent();
			MapMarker = nullptr;
		}
		return;
	}
	if (!MapMarker)
	{
		MapMarker = NewObject<UDLMinimapMarkerComponent>(this, NAME_None, RF_Transient);
		if (!MapMarker)
		{
			return;
		}
		MapMarker->Kind = (Rank == EDLEnemyRank::Boss) ? EDLMinimapMarkerKind::Boss : EDLMinimapMarkerKind::Elite;
		MapMarker->bClampToEdge = (Rank == EDLEnemyRank::Boss);
		MapMarker->Priority = (Rank == EDLEnemyRank::Boss) ? 40 : 30;
		MapMarker->RegisterComponent();   // registers with the marker subsystem in its BeginPlay
		return;
	}
	MapMarker->Kind = (Rank == EDLEnemyRank::Boss) ? EDLMinimapMarkerKind::Boss : EDLMinimapMarkerKind::Elite;
	MapMarker->bClampToEdge = (Rank == EDLEnemyRank::Boss);
}

void ADLEnemyCharacter::ApplyStats()
{
	// Enemy stats use the same level curve as items so nothing outscales by accident.
	const float Scale = DLUtil::LevelScale(CharacterLevel);
	float Health = 45.f * Scale;
	float Damage = 7.f * Scale;
	float Speed = 0.f;

	switch (Rank)
	{
	case EDLEnemyRank::Normal:
		AttackRange = 150.f; AttackWindup = 0.6f; AttackRecover = 1.2f;
		break;
	case EDLEnemyRank::Elite:
		Health *= 4.f; Damage *= 1.6f; Speed = 10.f;
		AttackRange = 190.f; AttackWindup = 0.55f; AttackRecover = 1.0f;
		break;
	case EDLEnemyRank::Boss:
		Health *= 20.f; Damage *= 2.5f; Speed = -10.f;
		AttackRange = 220.f; AttackWindup = 0.8f; AttackRecover = 1.2f;
		break;
	}

	SetAttributeBase(UDLAttributeSet::GetLifeAttribute(), Health);
	SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), Health);
	SetAttributeBase(UDLAttributeSet::GetManaAttribute(), 0.f);
	SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), 0.f);
	SetAttributeBase(UDLAttributeSet::GetWeaponDamageAttribute(), Damage);
	SetAttributeBase(UDLAttributeSet::GetDefenseAttribute(), 4.f * Scale);
	SetAttributeBase(UDLAttributeSet::GetCritChanceAttribute(), 5.f);
	SetAttributeBase(UDLAttributeSet::GetCritMultiplierAttribute(), 150.f);
	SetAttributeBase(UDLAttributeSet::GetMoveSpeedAttribute(), Speed);
	SetAttributeBase(UDLAttributeSet::GetLevelAttribute(), (float)CharacterLevel);

	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->BaseWalkSpeed = 420.f;
	}
	// Fresh base stats: any night scale is gone, re-apply it for the current time of day.
	AppliedNightDamageMult = 1.f;
	AppliedNightHPMult = 1.f;
	ApplyNightStrength();
}

ADLHeroCharacter* ADLEnemyCharacter::FindNearestHero(float MaxRange) const
{
	ADLHeroCharacter* Best = nullptr;
	float BestDistSq = FMath::Square(MaxRange);
	for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
	{
		ADLHeroCharacter* Hero = *It;
		if (Hero->IsDead() || Hero->IsDowned())
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Hero->GetActorLocation(), GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Hero;
		}
	}
	return Best;
}

void ADLEnemyCharacter::SetState(EDLEnemyState NewState, float Duration)
{
	State = NewState;
	StateTime = 0.f;
	StateDuration = Duration;
}

void ADLEnemyCharacter::OnDamageTaken(float Amount, bool bCrit, AActor* DamageInstigator)
{
	Super::OnDamageTaken(Amount, bCrit, DamageInstigator);

	// Getting hit always starts a fight, even for passive enemies or from outside their cone.
	// (Brain mode: the brain already heard the damage effect and engages, passive and neutral ones too.)
	if (!IsBrainDriven() && (State == EDLEnemyState::Idle || State == EDLEnemyState::Return))
	{
		if (ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(DamageInstigator))
		{
			EngageTarget(Hero, true);
		}
	}
}

void ADLEnemyCharacter::NoteHitLanded()
{
	if (const UWorld* World = GetWorld())
	{
		LastHitLandedTime = World->GetTimeSeconds();
	}
}

void ADLEnemyCharacter::EngageTarget(ADLHeroCharacter* Hero, bool bAlertGroup)
{
	if (!HasAuthority() || IsDead() || !Hero || Hero->IsDead() || Hero->IsDowned())
	{
		return;
	}
	if (IsBrainDriven())
	{
		// enemy_ai_fix: scripted engage on a pack enemy goes through its brain (threat, assist, leash stay consistent).
		if (UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
		{
			Brain->Engage(Hero, EDLAggroReason::Forced);
		}
		return;
	}
	if (State == EDLEnemyState::Idle || State == EDLEnemyState::Return)
	{
		Target = Hero;
		const bool bWasAggroed = bAggroed;
		bAggroed = true;
		if (!bWasAggroed && GetNetMode() != NM_DedicatedServer)
		{
			OnRep_Aggroed(); // listen host / standalone: no OnRep on the server
		}
		NoteHitLanded(); // the 20 s leash clock starts with the chase
		bHasIdleGoal = false;
		SetState(EDLEnemyState::Chase);
	}
	if (bAlertGroup && GroupId != 0)
	{
		for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
		{
			ADLEnemyCharacter* Other = *It;
			if (Other != this && Other->GroupId == GroupId && !Other->IsDead()
				&& FVector::DistSquared(Other->GetActorLocation(), GetActorLocation()) < FMath::Square(1500.f))
			{
				const bool bWasOutOfFight = Other->State == EDLEnemyState::Idle || Other->State == EDLEnemyState::Return;
				Other->EngageTarget(Hero, false);
				if (bWasOutOfFight && Other->Target.Get() == Hero)
				{
					Other->SendAssistCue(Hero);
				}
			}
		}
	}
}

ADLHeroCharacter* ADLEnemyCharacter::FindNoticedHero() const
{
	if (!bAggressive)
	{
		return nullptr;
	}
	const FVector Here = GetActorLocation();
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(AggroConeHalfAngle));
	const float BumpRange = 160.f + GetCapsuleComponent()->GetScaledCapsuleRadius();

	ADLHeroCharacter* Best = nullptr;
	float BestDistSq = FMath::Square(AggroRadius);
	for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
	{
		ADLHeroCharacter* Hero = *It;
		if (Hero->IsDead() || Hero->IsDowned())
		{
			continue;
		}
		const FVector Delta = Hero->GetActorLocation() - Here;
		const float DistSq = Delta.SizeSquared();
		if (DistSq >= BestDistSq)
		{
			continue;
		}
		// Sneaking up from behind works unless you bump into it.
		const bool bInCone = bFullCircleAggro || FVector::DotProduct(Forward, Delta.GetSafeNormal2D()) >= MinDot;
		if (!bInCone && DistSq > FMath::Square(BumpRange))
		{
			continue;
		}
		// Walls hide you.
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DLEnemySight), false, this);
		Params.AddIgnoredActor(Hero);
		const FVector Eye = Here + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.6f);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Hero->GetActorLocation(), ECC_WorldStatic, Params))
		{
			continue;
		}
		BestDistSq = DistSq;
		Best = Hero;
	}
	return Best;
}

ADLHeroCharacter* ADLEnemyCharacter::FindAssistTarget() const
{
	if (!bAggressive)
	{
		return nullptr;
	}
	const FVector Here = GetActorLocation();
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(AggroConeHalfAngle));
	const FVector Eye = Here + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.6f);

	ADLHeroCharacter* Best = nullptr;
	float BestDistSq = FMath::Square(AggroRadius);
	for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const ADLEnemyCharacter* Ally = *It;
		if (Ally == this || Ally->IsDead() || !Ally->bAggroed)
		{
			continue;
		}
		ADLHeroCharacter* Fighting = Ally->Target.Get();
		if (!Fighting || Fighting->IsDead() || Fighting->IsDowned())
		{
			continue;
		}
		const FVector Delta = Ally->GetActorLocation() - Here;
		const float DistSq = Delta.SizeSquared();
		if (DistSq >= BestDistSq)
		{
			continue;
		}
		// It has to see the ally (the hero itself may be outside its cone).
		if (!bFullCircleAggro && FVector::DotProduct(Forward, Delta.GetSafeNormal2D()) < MinDot)
		{
			continue;
		}
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DLEnemyAssistSight), false, this);
		Params.AddIgnoredActor(Ally);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Ally->GetActorLocation(), ECC_WorldStatic, Params))
		{
			continue;
		}
		BestDistSq = DistSq;
		Best = Fighting;
	}
	return Best;
}

void ADLEnemyCharacter::SendAssistCue(ADLHeroCharacter* Hero)
{
	APlayerController* PC = Hero ? Cast<APlayerController>(Hero->GetController()) : nullptr;
	if (UDLThreatCueComponent* CueComp = PC ? PC->FindComponentByClass<UDLThreatCueComponent>() : nullptr)
	{
		CueComp->ClientEnemyCue(this, EDLEnemyCue::AssistJoining);
	}
}

bool ADLEnemyCharacter::WalkTowards(const FVector& Point, float DeltaSeconds, float SpeedScale)
{
	const FVector Delta = Point - GetActorLocation();
	if (Delta.Size2D() < 90.f)
	{
		return true;
	}
	AddMovementInput(Delta.GetSafeNormal2D(), SpeedScale);
	return false;
}

void ADLEnemyCharacter::TickIdleBehavior(float DeltaSeconds)
{
	IdleTimer -= DeltaSeconds;

	// Walking somewhere.
	if (bHasIdleGoal)
	{
		IdleStuckTime = GetVelocity().Size2D() < 20.f ? IdleStuckTime + DeltaSeconds : 0.f;
		if (WalkTowards(IdleGoal, DeltaSeconds, 0.4f) || IdleStuckTime > 2.5f)
		{
			bHasIdleGoal = false;
			IdleStuckTime = 0.f;
			IdleTimer = FMath::FRandRange(2.f, 5.f);
			DesiredYaw = GetActorRotation().Yaw;
		}
		return;
	}

	// Standing: turn smoothly towards where we want to look.
	const FRotator Current = GetActorRotation();
	const FRotator Wanted(0.f, DesiredYaw, 0.f);
	if (!Current.Equals(Wanted, 1.f))
	{
		SetActorRotation(FMath::RInterpConstantTo(Current, Wanted, DeltaSeconds, 70.f));
	}

	if (IdleTimer > 0.f)
	{
		return;
	}

	switch (Behavior)
	{
	case EDLEnemyBehavior::Guard:
		// Look somewhere else for a while; the aggro cone sweeps with the body.
		DesiredYaw = HomeYaw + FMath::FRandRange(-75.f, 75.f);
		IdleTimer = FMath::FRandRange(3.f, 7.f);
		// Drifted off the post (after a fight)? Walk back.
		if (FVector::Dist2D(GetActorLocation(), HomeLocation) > 150.f)
		{
			IdleGoal = HomeLocation;
			bHasIdleGoal = true;
		}
		break;
	case EDLEnemyBehavior::Patrol:
		if (PatrolPoints.Num() > 0)
		{
			PatrolIndex = (PatrolIndex + 1) % PatrolPoints.Num();
			IdleGoal = PatrolPoints[PatrolIndex];
			bHasIdleGoal = true;
		}
		else
		{
			IdleTimer = 3.f;
		}
		break;
	case EDLEnemyBehavior::Wander:
	{
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const float Dist = FMath::FRandRange(250.f, 700.f);
		IdleGoal = HomeLocation + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f);
		bHasIdleGoal = true;
		break;
	}
	}
}

void ADLEnemyCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateLoopAnim();
	}
	if (HasAuthority())
	{
		SyncAmbushVisibility();   // enemy_ai_fix v2: hidden ambushers (bHidden replicates)
	}
	if (!HasAuthority() || IsDead())
	{
		return;
	}

	// Crowd control from pack skills (status GEs): a hard-controlled enemy neither moves nor attacks, a windup in
	// progress is interrupted, and its state timers and leash clock wait. Status.Root only stops its movement.
	const UAbilitySystemComponent* ControlASC = GetAbilitySystemComponent();
	if (DLAbilityTags::HasHardControl(ControlASC))
	{
		LastHitLandedTime += DeltaSeconds;
		if (State == EDLEnemyState::Windup)
		{
			SetState(EDLEnemyState::Recover, AttackRecover);
			ResetPendingAttack();   // a stunned caster loses the spell it was winding up
		}
		LungeHitTime = 0.0;         // a stunned charger's lunge does not land
		return;
	}
	const bool bMovementControlled = DLAbilityTags::IsMovementControlled(ControlASC);

	StateTime += DeltaSeconds;
	// enemy_ai_fix: a pack enemy has one AI, the brain + its controller. Only attack timing runs here.
	if (IsBrainDriven())
	{
		TickBrainDriven(DeltaSeconds);
		return;
	}
	const float LeashRange = 4000.f;

	ADLHeroCharacter* Hero = Target.Get();
	if (Hero && (Hero->IsDead() || Hero->IsDowned()))
	{
		// A downed hero is out of the fight: look for someone else (or go home).
		Hero = nullptr;
		Target = nullptr;
	}

	switch (State)
	{
	case EDLEnemyState::Idle:
	{
		ADLHeroCharacter* Assist = nullptr;
		ADLHeroCharacter* Found = FindNoticedHero();
		if (!Found)
		{
			AssistScanTimer -= DeltaSeconds;
			if (AssistScanTimer <= 0.f)
			{
				AssistScanTimer = 0.25f;
				Assist = FindAssistTarget();
			}
		}
		if (Found)
		{
			EngageTarget(Found, true);
		}
		else if (Assist)
		{
			// Joins an ally's fight it can see, with a warning on that hero's screen (the hero may not see it coming).
			EngageTarget(Assist, true);
			SendAssistCue(Assist);
		}
		else if (!bMovementControlled)
		{
			TickIdleBehavior(DeltaSeconds);
		}
		break;
	}
	case EDLEnemyState::Chase:
	{
		if (!Hero && bAggressive)
		{
			Hero = FindNearestHero(AggroRadius);
			Target = Hero;
		}
		// Leash: 20 s of chasing without landing a hit (MEMORY rule), or pulled too far from home.
		if (!Hero || FVector::Dist(GetActorLocation(), HomeLocation) > LeashRange
			|| GetWorld()->GetTimeSeconds() - LastHitLandedTime > LeashNoHitSeconds)
		{
			Target = nullptr;
			bAggroed = false;
			SetState(EDLEnemyState::Return);
			break;
		}

		const FVector ToHero = Hero->GetActorLocation() - GetActorLocation();
		const float Dist = ToHero.Size2D();
		// Shooters stop well short of the hero; brawlers walk into arm's reach.
		const float Reach = bRangedAttack ? 1300.f : (AttackRange * 0.75f + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X;

		// Bosses slam the ground under the hero every so often.
		if (Rank == EDLEnemyRank::Boss && GetWorld()->GetTimeSeconds() >= NextSpecialTime && Dist < 1400.f)
		{
			bSpecialAttack = true;
			SpecialPoint = Hero->GetActorLocation() - FVector(0.f, 0.f, Hero->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			NextSpecialTime = GetWorld()->GetTimeSeconds() + 9.f;
			StartAttack();
		}
		else if (Dist <= Reach)
		{
			// The leash clock pauses while the hero is in reach (dodging every swing in melee keeps the fight on).
			LastHitLandedTime += DeltaSeconds;
			bSpecialAttack = false;
			StartAttack();
		}
		else if (!bMovementControlled)
		{
			AddMovementInput(ToHero.GetSafeNormal2D(), 1.f);
		}
		break;
	}
	case EDLEnemyState::Windup:
		LastHitLandedTime += DeltaSeconds; // attacking, not chasing: the leash clock pauses
		if (StateTime >= StateDuration)
		{
			FinishAttack();
		}
		break;
	case EDLEnemyState::Recover:
		LastHitLandedTime += DeltaSeconds;
		if (StateTime >= StateDuration)
		{
			SetState(EDLEnemyState::Chase);
		}
		break;
	case EDLEnemyState::Return:
	{
		const FVector ToHome = HomeLocation - GetActorLocation();
		if (ToHome.Size2D() < 120.f)
		{
			SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), GetMaxHealth());
			DesiredYaw = HomeYaw;
			IdleTimer = 2.f;
			bHasIdleGoal = false;
			SetState(EDLEnemyState::Idle);
		}
		else if (!bMovementControlled)
		{
			AddMovementInput(ToHome.GetSafeNormal2D(), 1.f);
			// Stuck on the way home (no pathfinding yet): snap back.
			if (StateTime > 12.f)
			{
				SetActorLocation(HomeLocation, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		break;
	}
	}
}

namespace DLEnemyAttackRate
{
	// AttackSpeedPct (Slow / Chill, buffs) scales the prototype attack timing: windup and recover / (1 + pct / 100).
	static float Scale(const UDLAttributeSet* Attr)
	{
		return FMath::Max(0.1f, 1.f + (Attr ? Attr->GetAttackSpeedPct() : 0.f) / 100.f);
	}
}

void ADLEnemyCharacter::StartAttack()
{
	ADLHeroCharacter* Hero = Target.Get();
	const AActor* FaceTo = Hero ? static_cast<const AActor*>(Hero) : BrainTarget.Get();   // brain mode may target a pet / summon
	if (FaceTo && !bSpecialAttack)
	{
		FaceDirection(FaceTo->GetActorLocation() - GetActorLocation());
	}

	// enemy_ai_fix: a DT_EnemyAbilities row's Telegraph_s replaces the windup (still readable: 0.25 s minimum).
	const float BaseWindup = PendingWindup > 0.f ? FMath::Clamp(PendingWindup, 0.25f, 3.f) : (bSpecialAttack ? 1.3f : AttackWindup);
	const float Windup = BaseWindup / DLEnemyAttackRate::Scale(GetAttributes());
	SetState(EDLEnemyState::Windup, Windup);
	const bool bRoar = PendingKind == EDLEnemyAbilityKind::Summon || PendingKind == EDLEnemyAbilityKind::Buff;
	PlayAction((bSpecialAttack || bRoar) ? FName(TEXT("EnemySlam")) : FName(TEXT("EnemyAttack")), Windup + 0.45f);

	// enemy_ai_fix v2: Summon / Buff / Control / Movement / Charge rows get their own readable telegraph.
	if (IsUtilityKind(PendingKind))
	{
		FDLSpellCue UCue;
		UCue.SkillId = PendingAbility.IsNone() ? FName(TEXT("EnemyAttack")) : PendingAbility;
		UCue.bTelegraph = true;
		UCue.Element = Element;
		UCue.Duration = Windup;
		UCue.Start = GetActorLocation();
		switch (PendingKind)
		{
		case EDLEnemyAbilityKind::Control:
			UCue.Shape = EDLSkillShape::GroundAoE;   // lands where the target stood: step out of the circle
			UCue.End = PendingPoint;
			UCue.Radius = PendingRadius;
			break;
		case EDLEnemyAbilityKind::Charge:
			UCue.Shape = EDLSkillShape::Dash;
			UCue.End = FaceTo ? FaceTo->GetActorLocation() : GetActorLocation() + GetActorForwardVector() * 600.f;
			UCue.Radius = 90.f;
			break;
		case EDLEnemyAbilityKind::Movement:
			UCue.Shape = EDLSkillShape::SelfAoE;
			UCue.End = GetActorLocation();
			UCue.Radius = 120.f;
			break;
		default:   // Summon, Buff: a ring around the caster
			UCue.Shape = EDLSkillShape::SelfAoE;
			UCue.End = GetActorLocation();
			UCue.Radius = PendingKind == EDLEnemyAbilityKind::Buff ? 1500.f : 400.f;
			break;
		}
		Multicast_SpellCue(UCue);
		return;
	}

	// Red telegraph so players can read and dodge the hit.
	FDLSpellCue Cue;
	Cue.SkillId = bSpecialAttack ? FName(TEXT("EnemySlam")) : FName(TEXT("EnemyAttack"));
	Cue.bTelegraph = true;
	Cue.Element = Element;
	Cue.Duration = Windup;
	Cue.Start = GetActorLocation();
	if (bSpecialAttack)
	{
		Cue.Shape = EDLSkillShape::GroundAoE;
		Cue.End = SpecialPoint;
		Cue.Radius = SpecialRadius;
	}
	else if ((bRangedAttack || bPendingShot) && Hero)
	{
		Cue.Shape = EDLSkillShape::Dash;
		Cue.End = Hero->GetActorLocation();
		Cue.Radius = 70.f;
	}
	else
	{
		Cue.Shape = EDLSkillShape::MeleeArc;
		Cue.Radius = (AttackRange + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X;
		Cue.End = GetActorLocation() + GetActorForwardVector() * Cue.Radius;
	}
	Multicast_SpellCue(Cue);
}

void ADLEnemyCharacter::FinishAttack()
{
	if (IsUtilityKind(PendingKind))
	{
		FinishUtilityAbility();   // enemy_ai_fix v2
		return;
	}
	// Shooters fire a bolt at where the hero is now; it can be side-stepped or dodged through.
	if ((bRangedAttack || bPendingShot) && !bSpecialAttack)
	{
		if (ADLHeroCharacter* Hero = Target.Get())
		{
			const FVector Muzzle = GetActorLocation() + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.35f);
			const FVector Dir = (Hero->GetActorLocation() - Muzzle).GetSafeNormal();
			FaceDirection(Dir);
			bool bCrit = false;
			const float Damage = RollDamage(PendingDamageMult * GetBuffDamageMult(), false, 0.f, bCrit);
			ADLProjectile::Launch(this, Muzzle + Dir * (GetCapsuleComponent()->GetScaledCapsuleRadius() + 30.f), Dir, Damage, bCrit, 0.f, 0.f,
				Element == EDLElement::Physical ? EDLElement::Shadow : Element, TEXT("EnemyShot"), 2600.f, 0.f, 1500.f);
		}
		SetState(EDLEnemyState::Recover, AttackRecover / DLEnemyAttackRate::Scale(GetAttributes()));
		PendingDamageMult = 1.f;
		PendingWindup = 0.f;
		bPendingShot = false;
		return;
	}

	const float Reach = (AttackRange + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X;
	TArray<ADLCharacterBase*> Targets = bSpecialAttack ? FindHostilesInRadius(SpecialPoint, SpecialRadius) : FindHostilesInArc(Reach, 0.3f);
	if (Targets.Num() > 0)
	{
		NoteHitLanded();
	}
	for (ADLCharacterBase* Victim : Targets)
	{
		bool bCrit = false;
		const float Damage = RollDamage((bSpecialAttack ? 2.2f : 1.f) * PendingDamageMult * GetBuffDamageMult(), false, 0.f, bCrit);
		DealDamageTo(Victim, Damage, bCrit, 0.f, bSpecialAttack ? 700.f : (Rank == EDLEnemyRank::Boss ? 400.f : 0.f));
	}

	// The hit itself, in the enemy's element colour.
	FDLSpellCue Cue;
	Cue.SkillId = bSpecialAttack ? FName(TEXT("EnemySlam")) : FName(TEXT("EnemyAttack"));
	Cue.Element = Element;
	Cue.Duration = 0.25f;
	Cue.Start = GetActorLocation();
	if (bSpecialAttack)
	{
		Cue.Shape = EDLSkillShape::GroundAoE;
		Cue.End = SpecialPoint;
		Cue.Radius = SpecialRadius;
	}
	else
	{
		Cue.Shape = EDLSkillShape::MeleeArc;
		Cue.Radius = Reach;
		Cue.End = GetActorLocation() + GetActorForwardVector() * Reach;
	}
	Multicast_SpellCue(Cue);

	bSpecialAttack = false;
	PendingDamageMult = 1.f;
	PendingWindup = 0.f;
	bPendingShot = false;
	SetState(EDLEnemyState::Recover, AttackRecover / DLEnemyAttackRate::Scale(GetAttributes()));
}

// ---------------------------------------------------------------------------------------------
// enemy_ai_fix v2: native Summon / Buff / Control / Movement rows. The ability id (DT_EnemyAbilities row name) picks
// what the row does, so the 102 rows need no GA assets. Anything not matched gets the kind's default.
// ---------------------------------------------------------------------------------------------

// (DLEnemyNativeAbility: AI/DLEnemyNativeAbility.h)

// ---------------------------------------------------------------------------------------------
// enemy_ai_fix: brain-driven mode
// ---------------------------------------------------------------------------------------------

float ADLEnemyCharacter::GetAggroRadius() const
{
	if (const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		float Radius = 0.f, Half = 0.f;
		Brain->GetAggroRing(Radius, Half);
		return Radius;
	}
	return AggroRadius;
}

float ADLEnemyCharacter::GetAggroConeHalfAngle() const
{
	if (const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		float Radius = 0.f, Half = 0.f;
		Brain->GetAggroRing(Radius, Half);
		return Half;
	}
	return bFullCircleAggro ? 180.f : AggroConeHalfAngle;
}

bool ADLEnemyCharacter::IsAggressive() const
{
	if (const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		return Brain->ShowsAggressiveBar();   // Hostile = red bar; Neutral and Passive = yellow, never aggro on sight
	}
	return bAggressive;
}

bool ADLEnemyCharacter::HasFullCircleAggro() const
{
	return GetAggroConeHalfAngle() >= 180.f;
}

bool ADLEnemyCharacter::IsBrainDriven() const
{
	if (!HasAuthority())
	{
		return false;
	}
	const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>();
	return Brain && Brain->IsInitialized() && Cast<ADLEnemyAIController>(GetController()) != nullptr;
}

float ADLEnemyCharacter::GetBasicAttackRange_m() const
{
	if (bRangedAttack)
	{
		return 13.f;
	}
	// Where the prototype chase started swinging: inside the hit arc (AttackRange + capsule), so the swing lands.
	return (AttackRange * 0.75f + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X / 100.f;
}

bool ADLEnemyCharacter::BrainStartAttack(AActor* InTarget, EDLEnemyAbilityKind Kind, float DamageMult, float Telegraph_s, FName AbilityId)
{
	if (!HasAuthority() || IsDead() || !IsValid(InTarget) || IsBrainAttackBusy())
	{
		return false;
	}
	if (DLAbilityTags::HasHardControl(GetAbilitySystemComponent()))
	{
		return false;
	}
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(InTarget);
	const float Dist = FVector::Dist2D(GetActorLocation(), InTarget->GetActorLocation());
	const double Now = GetWorld()->GetTimeSeconds();
	bSpecialAttack = false;
	bPendingShot = false;
	PendingKind = EDLEnemyAbilityKind::Melee;
	PendingAbility = AbilityId;

	// enemy_ai_fix v2: Summon / Buff / Control / Movement rows and Charge lunges are played natively too.
	const bool bMoveLocked = DLAbilityTags::IsMovementControlled(GetAbilitySystemComponent());
	const float MeleeReach_cm = GetBasicAttackRange_m() * 100.f + 30.f;
	const bool bLunge = Kind == EDLEnemyAbilityKind::Charge && Dist > MeleeReach_cm;
	if (bLunge || Kind == EDLEnemyAbilityKind::Summon || Kind == EDLEnemyAbilityKind::Buff
		|| Kind == EDLEnemyAbilityKind::Control || Kind == EDLEnemyAbilityKind::Movement)
	{
		if ((bLunge || Kind == EDLEnemyAbilityKind::Movement) && bMoveLocked)
		{
			return false;   // rooted: no lunge, no dash
		}
		PendingKind = Kind;
		Target = Hero;
		BrainTarget = InTarget;
		PendingDamageMult = FMath::Max(DamageMult, 0.f);
		PendingWindup = Telegraph_s;
		if (Kind == EDLEnemyAbilityKind::Control)
		{
			// The circle is drawn where the target stands now; it lands there at the end of the windup (dodgeable).
			PendingPoint = InTarget->GetActorLocation();
			if (const ACharacter* TargetChar = Cast<ACharacter>(InTarget))
			{
				PendingPoint.Z -= TargetChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			}
			PendingRadius = DLEnemyNativeAbility::ClassifyControl(AbilityId).bArea ? 450.f : 220.f;
		}
		StartAttack();
		return true;
	}

	// Bosses slam the ground under their target every 9 s (prototype rule); AoE rows do the same on their cooldown.
	const bool bBossSlam = Rank == EDLEnemyRank::Boss && Now >= NextSpecialTime && Dist < 1400.f;
	if (Kind == EDLEnemyAbilityKind::AoE || bBossSlam)
	{
		bSpecialAttack = true;
		SpecialPoint = InTarget->GetActorLocation();
		if (const ACharacter* TargetChar = Cast<ACharacter>(InTarget))
		{
			SpecialPoint.Z -= TargetChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		}
		if (bBossSlam)
		{
			NextSpecialTime = static_cast<float>(Now) + 9.f;
		}
	}
	else if (Kind == EDLEnemyAbilityKind::Ranged || bRangedAttack)
	{
		if (!Hero)
		{
			return false;   // bolts are aimed at heroes
		}
		bPendingShot = true;
	}
	else if (Dist > GetBasicAttackRange_m() * 100.f + 30.f)
	{
		return false;
	}
	Target = Hero;
	BrainTarget = InTarget;
	PendingDamageMult = FMath::Max(DamageMult, 0.1f);
	PendingWindup = bBossSlam ? 0.f : Telegraph_s;
	StartAttack();
	return true;
}

void ADLEnemyCharacter::TickBrainDriven(float DeltaSeconds)
{
	// Mirror the brain's fight state for whatever reads IsAggroed() (HUD aggro ring colour, combat music).
	if (const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		const EDLEnemyAIState BrainState = Brain->GetAIState();
		const bool bFighting = BrainState == EDLEnemyAIState::Combat || BrainState == EDLEnemyAIState::Alert;
		if (bFighting != bAggroed)
		{
			bAggroed = bFighting;
		}
	}
	switch (State)
	{
	case EDLEnemyState::Windup:
		if (StateTime >= StateDuration)
		{
			FinishAttack();
		}
		break;
	case EDLEnemyState::Recover:
		if (LungeHitTime > 0.0 && GetWorld()->GetTimeSeconds() >= LungeHitTime)
		{
			LandLungeHit();   // enemy_ai_fix v2: the charge's swing at the end of the lunge
		}
		if (StateTime >= StateDuration)
		{
			SetState(EDLEnemyState::Idle);
		}
		break;
	case EDLEnemyState::Idle:
		break;
	default:
		// Chase / Return from before the brain took over: the controller moves it now.
		Target = nullptr;
		SetState(EDLEnemyState::Idle);
		break;
	}
}

// ---------------------------------------------------------------------------------------------
// enemy_ai_fix v2: native utility abilities
// ---------------------------------------------------------------------------------------------

bool ADLEnemyCharacter::IsUtilityKind(EDLEnemyAbilityKind Kind) const
{
	return Kind == EDLEnemyAbilityKind::Summon || Kind == EDLEnemyAbilityKind::Buff || Kind == EDLEnemyAbilityKind::Control
		|| Kind == EDLEnemyAbilityKind::Movement || Kind == EDLEnemyAbilityKind::Charge;
}

void ADLEnemyCharacter::ResetPendingAttack()
{
	PendingDamageMult = 1.f;
	PendingWindup = 0.f;
	bPendingShot = false;
	PendingKind = EDLEnemyAbilityKind::Melee;
	PendingAbility = NAME_None;
	PendingRadius = 0.f;
}

void ADLEnemyCharacter::ApplyBrainBuff(float Mult, float Duration_s)
{
	if (!HasAuthority() || IsDead() || Mult <= 0.f || Duration_s <= 0.f)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= BuffUntil || Mult > BuffDamageMult)
	{
		BuffDamageMult = Mult;
		BuffUntil = Now + Duration_s;
	}
	else if (FMath::IsNearlyEqual(Mult, BuffDamageMult))
	{
		BuffUntil = FMath::Max(BuffUntil, Now + Duration_s);   // refresh, no stacking
	}
}

float ADLEnemyCharacter::GetBuffDamageMult() const
{
	const UWorld* World = GetWorld();
	return (World && World->GetTimeSeconds() < BuffUntil) ? BuffDamageMult : 1.f;
}

void ADLEnemyCharacter::FinishUtilityAbility()
{
	const EDLEnemyAbilityKind Kind = PendingKind;
	if (Kind == EDLEnemyAbilityKind::Charge)
	{
		DoLunge();   // sets its own Recover and keeps the damage mult for the landing swing
		return;
	}
	switch (Kind)
	{
	case EDLEnemyAbilityKind::Control:  DoControl(Target.Get()); break;
	case EDLEnemyAbilityKind::Buff:     DoBuff(); break;
	case EDLEnemyAbilityKind::Summon:   DoSummon(); break;
	case EDLEnemyAbilityKind::Movement: DoMovement(); break;
	default: break;
	}
	ResetPendingAttack();
	SetState(EDLEnemyState::Recover, AttackRecover * 0.6f / DLEnemyAttackRate::Scale(GetAttributes()));
}

void ADLEnemyCharacter::DoControl(ADLHeroCharacter* Hero)
{
	const DLEnemyNativeAbility::FControlSpec Spec = DLEnemyNativeAbility::ClassifyControl(PendingAbility);
	// Lands on the circle drawn at the windup: whoever is still inside is caught (single-target rows: the one nearest
	// the centre, the target first).
	TArray<ADLCharacterBase*> Victims = FindHostilesInRadius(PendingPoint + FVector(0.f, 0.f, 90.f), PendingRadius + 60.f);
	if (!Spec.bArea && Victims.Num() > 1)
	{
		ADLCharacterBase* Best = nullptr;
		for (ADLCharacterBase* V : Victims)
		{
			if (V == Hero) { Best = V; break; }
			if (!Best || FVector::DistSquared2D(V->GetActorLocation(), PendingPoint) < FVector::DistSquared2D(Best->GetActorLocation(), PendingPoint))
			{
				Best = V;
			}
		}
		Victims.Reset();
		Victims.Add(Best);
	}

	FDLSkillHitContext Ctx;
	Ctx.SourceASC = GetAbilitySystemComponent();
	Ctx.SourceAvatar = this;
	Ctx.Origin = GetActorLocation();
	for (ADLCharacterBase* Victim : Victims)
	{
		if (!Victim)
		{
			continue;
		}
		if (Spec.DamageFrac > 0.f && PendingDamageMult > 0.f)
		{
			bool bCrit = false;
			const float Damage = RollDamage(Spec.DamageFrac * PendingDamageMult * GetBuffDamageMult(), false, 0.f, bCrit);
			DealDamageTo(Victim, Damage, bCrit, 0.f, 0.f);
		}
		UDLSkillCombat::ApplyStatus(Ctx, Victim, Spec.Status1, 100.f);
		if (!Spec.Status2.IsNone())
		{
			UDLSkillCombat::ApplyStatus(Ctx, Victim, Spec.Status2, 100.f);
		}
	}
	if (Victims.Num() > 0)
	{
		NoteHitLanded();   // a landed control counts as a hit for the 20 s leash (also for 0-damage charms and fears)
		if (UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
		{
			for (ADLCharacterBase* Victim : Victims)
			{
				if (Victim) { Brain->NotifyHitLanded(Victim); }
			}
		}
	}

	FDLSpellCue Cue;
	Cue.SkillId = PendingAbility;
	Cue.Element = Element;
	Cue.Duration = 0.3f;
	Cue.Shape = EDLSkillShape::GroundAoE;
	Cue.Start = GetActorLocation();
	Cue.End = PendingPoint;
	Cue.Radius = PendingRadius;
	Multicast_SpellCue(Cue);
}

void ADLEnemyCharacter::DoBuff()
{
	using DLEnemyNativeAbility::EBuff;
	const EBuff Type = DLEnemyNativeAbility::ClassifyBuff(PendingAbility);
	UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>();
	UAbilitySystemComponent* MyASC = GetAbilitySystemComponent();

	if (Type == EBuff::Alarm && Brain && BrainTarget.IsValid())
	{
		if (UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(this))
		{
			Director->RaiseAlarm(Brain, BrainTarget.Get(), DLEnemyNativeAbility::AlarmRadius_m);   // every non-passive ally in 30 m joins
		}
	}

	const FVector MyLoc = GetActorLocation();
	const float RadiusSq = FMath::Square(DLEnemyNativeAbility::BuffRadius_cm);
	for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
	{
		ADLEnemyCharacter* Ally = *It;
		if (!Ally || Ally->IsDead() || FVector::DistSquared(Ally->GetActorLocation(), MyLoc) > RadiusSq)
		{
			continue;
		}
		switch (Type)
		{
		case EBuff::Heal:
		case EBuff::Ward:
		{
			const UDLAttributeSet* AllyAttr = Ally->GetAttributes();
			const float Amount = (AllyAttr ? AllyAttr->GetLife() : 0.f) * DLEnemyNativeAbility::HealFrac;
			if (Type == EBuff::Heal)
			{
				UDLSkillCombat::ApplyHeal(MyASC, Ally, Amount, FGameplayTagContainer());
			}
			else
			{
				UDLSkillCombat::ApplyShield(MyASC, Ally, Amount);
			}
			break;
		}
		case EBuff::Alarm:
			Ally->ApplyBrainBuff(DLEnemyNativeAbility::AlarmBuffMult, DLEnemyNativeAbility::BuffDuration_s);
			break;
		default:
			Ally->ApplyBrainBuff(DLEnemyNativeAbility::BuffMult, DLEnemyNativeAbility::BuffDuration_s);
			break;
		}
	}

	FDLSpellCue Cue;
	Cue.SkillId = PendingAbility;
	Cue.Element = Element;
	Cue.Duration = 0.5f;
	Cue.Shape = EDLSkillShape::SelfAoE;
	Cue.Start = MyLoc;
	Cue.End = MyLoc;
	Cue.Radius = DLEnemyNativeAbility::BuffRadius_cm;
	Multicast_SpellCue(Cue);
}

void ADLEnemyCharacter::DoSummon()
{
	UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>();
	UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(this);
	UWorld* World = GetWorld();
	if (!Brain || !Director || !World || Brain->IsSummonedAdd())
	{
		return;
	}
	const FDLEnemySpawnInit& Init = Brain->GetSpawnInit();

	// What comes: a normal (1-star, not passive) enemy of the same family from the region's table, else a smaller,
	// weaker copy of the summoner (blood doubles, mirror clones).
	TArray<FName, TInlineAllocator<8>> Picks;
	if (UDataTable* Table = Director->GetRegionEnemiesTable(Init.RegionId))
	{
		if (Table->GetRowStruct() && Table->GetRowStruct()->IsChildOf(FSA_EnemiesRow::StaticStruct()) && !Init.Family.IsEmpty())
		{
			for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
			{
				const FSA_EnemiesRow* Row = reinterpret_cast<const FSA_EnemiesRow*>(Pair.Value);
				if (Row && Pair.Key != Init.EnemyId && !Row->Passive && Row->Stars <= 1 && Row->Family.Equals(Init.Family, ESearchCase::IgnoreCase))
				{
					Picks.Add(Pair.Key);
				}
			}
		}
	}
	const bool bCopy = Picks.IsEmpty();
	const FName AddId = bCopy ? Init.EnemyId : Picks[FMath::RandRange(0, Picks.Num() - 1)];
	if (AddId.IsNone())
	{
		return;
	}

	const int32 Wanted = (Rank == EDLEnemyRank::Boss) ? 3 : ((Rank == EDLEnemyRank::Elite || Init.Rank == EDLEnemyRank::Named) ? 2 : 1);
	const int32 Count = FMath::Min(Wanted, Brain->GetSummonCap() - Brain->NumLiveSummons());
	const FVector MyLoc = GetActorLocation();
	AActor* Foe = BrainTarget.Get();
	for (int32 i = 0; i < Count; ++i)
	{
		const float Angle = (2.f * PI * i) / FMath::Max(Count, 1) + FMath::FRandRange(-0.4f, 0.4f);
		FDLBreachSpawnRequest Req;
		Req.EnemyId = AddId;
		Req.RegionId = Init.RegionId;
		Req.Level = FMath::Max(1, Init.Level);
		Req.Location = DLBreachSpawn::RandomPointNear(World, MyLoc + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 300.f, 150.f);
		Req.Rotation = Foe ? (Foe->GetActorLocation() - MyLoc).GetSafeNormal2D().Rotation() : GetActorRotation();
		Req.HPMult = bCopy ? 0.3f : 0.6f;
		Req.DamageMult = bCopy ? 0.45f : 0.7f;
		Req.Scale = bCopy ? 0.7f : 1.f;
		Req.bOverrideRank = true;
		Req.RankOverride = EDLEnemyRank::Normal;
		Req.StarsOverride = 1;
		Req.DisplayPrefix = TEXT("Summoned");
		Req.WanderRadius_m = 2.f;
		Req.bIgnoreSpawnBudget = true;
		APawn* Add = DLBreachSpawn::SpawnEnemy(World, Req, this);
		if (!Add)
		{
			continue;
		}
		if (UDLEnemyBrainComponent* AddBrain = Add->FindComponentByClass<UDLEnemyBrainComponent>())
		{
			AddBrain->SetSummonedAdd(this);
			if (Foe)
			{
				AddBrain->Engage(Foe, EDLAggroReason::Forced);
			}
		}
		Add->SetLifeSpan(DLEnemyNativeAbility::SummonLifespan_s);
		Brain->NoteSummonedAdd(Add);

		FDLSpellCue Cue;
		Cue.SkillId = PendingAbility;
		Cue.Element = Element;
		Cue.Duration = 0.4f;
		Cue.Shape = EDLSkillShape::GroundAoE;
		Cue.Start = MyLoc;
		Cue.End = Add->GetActorLocation();
		Cue.Radius = 150.f;
		Multicast_SpellCue(Cue);
	}
}

void ADLEnemyCharacter::DoMovement()
{
	using DLEnemyNativeAbility::EMove;
	const EMove Type = DLEnemyNativeAbility::ClassifyMove(PendingAbility);
	const FVector MyLoc = GetActorLocation();
	const AActor* Foe = BrainTarget.Get();
	const FVector FoeLoc = Foe ? Foe->GetActorLocation() : MyLoc + GetActorForwardVector() * 500.f;
	const FVector ToFoe = (FoeLoc - MyLoc).GetSafeNormal2D();
	const float Dist = FVector::Dist2D(MyLoc, FoeLoc);
	const float Side = FMath::RandBool() ? 1.f : -1.f;

	switch (Type)
	{
	case EMove::Blink:
	{
		// Step through: reappear 2.5 m behind / beside the target, on ground, facing it.
		const FVector Dir = ToFoe.RotateAngleAxis(Side * FMath::FRandRange(20.f, 70.f), FVector::UpVector);
		bool bFound = false;
		const FVector Dest = DLBreachSpawn::ProjectToGround(GetWorld(), FoeLoc + Dir * 250.f, 300.f,
			GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), &bFound);
		if (bFound && TeleportTo(Dest, (FoeLoc - Dest).GetSafeNormal2D().Rotation()))
		{
			FDLSpellCue Cue;
			Cue.SkillId = PendingAbility;
			Cue.Element = Element;
			Cue.Duration = 0.3f;
			Cue.Shape = EDLSkillShape::Dash;
			Cue.Start = MyLoc;
			Cue.End = Dest;
			Cue.Radius = 60.f;
			Multicast_SpellCue(Cue);
		}
		break;
	}
	case EMove::Back:
	{
		const bool bFlee = PendingAbility.ToString().Contains(TEXT("Flee"));
		LaunchCharacter(-ToFoe * (bFlee ? 1300.f : 900.f) + FVector(0.f, 0.f, 250.f), true, true);
		break;
	}
	case EMove::Forward:
	{
		const float Reach = GetBasicAttackRange_m() * 100.f;
		const float Speed = FMath::Clamp((Dist - Reach * 0.7f) / 0.4f, 400.f, 1600.f);
		LaunchCharacter(ToFoe * Speed + FVector(0.f, 0.f, 150.f), true, true);
		break;
	}
	default:
	{
		const FVector Perp = FVector::CrossProduct(FVector::UpVector, ToFoe) * Side;
		LaunchCharacter((Perp * 0.85f - ToFoe * 0.15f).GetSafeNormal2D() * 800.f + FVector(0.f, 0.f, 200.f), true, true);
		break;
	}
	}
}

void ADLEnemyCharacter::DoLunge()
{
	const AActor* Foe = BrainTarget.Get();
	const FVector MyLoc = GetActorLocation();
	const FVector FoeLoc = Foe ? Foe->GetActorLocation() : MyLoc + GetActorForwardVector() * 600.f;
	const FVector Dir = (FoeLoc - MyLoc).GetSafeNormal2D();
	const float Reach = (AttackRange + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X;
	const float Dist = FVector::Dist2D(MyLoc, FoeLoc);
	constexpr float LungeTime_s = 0.4f;
	FaceDirection(Dir);
	if (Dist > Reach * 0.8f)
	{
		const float Speed = FMath::Clamp((Dist - Reach * 0.7f) / LungeTime_s, 600.f, 2400.f);
		LaunchCharacter(Dir * Speed + FVector(0.f, 0.f, 180.f), true, true);
	}
	PendingKind = EDLEnemyAbilityKind::Melee;   // the landing swing is a normal hit with the row's damage mult
	LungeHitTime = GetWorld()->GetTimeSeconds() + LungeTime_s;
	SetState(EDLEnemyState::Recover, LungeTime_s + AttackRecover / DLEnemyAttackRate::Scale(GetAttributes()));
}

void ADLEnemyCharacter::LandLungeHit()
{
	LungeHitTime = 0.0;
	const float Reach = (AttackRange + GetCapsuleComponent()->GetUnscaledCapsuleRadius()) * GetActorScale3D().X;
	TArray<ADLCharacterBase*> Victims = FindHostilesInArc(Reach * 1.15f, 0.2f);
	if (Victims.Num() > 0)
	{
		NoteHitLanded();
	}
	for (ADLCharacterBase* Victim : Victims)
	{
		bool bCrit = false;
		const float Damage = RollDamage(PendingDamageMult * GetBuffDamageMult(), false, 0.f, bCrit);
		DealDamageTo(Victim, Damage, bCrit, 0.f, 300.f);
	}
	FDLSpellCue Cue;
	Cue.SkillId = PendingAbility.IsNone() ? FName(TEXT("EnemyAttack")) : PendingAbility;
	Cue.Element = Element;
	Cue.Duration = 0.25f;
	Cue.Shape = EDLSkillShape::MeleeArc;
	Cue.Start = GetActorLocation();
	Cue.Radius = Reach * 1.15f;
	Cue.End = GetActorLocation() + GetActorForwardVector() * Cue.Radius;
	Multicast_SpellCue(Cue);
	ResetPendingAttack();
}

void ADLEnemyCharacter::SyncAmbushVisibility()
{
	if (IsDead())
	{
		return;   // the ragdoll subsystem owns a corpse's visibility
	}
	UDLEnemyBrainComponent* Brain = CachedBrainForVisuals.Get();
	if (!Brain)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now < NextVisualsBrainLookup)
		{
			return;
		}
		NextVisualsBrainLookup = Now + 1.0;   // prototype pawns have no brain: look again once a second, not every frame
		Brain = FindComponentByClass<UDLEnemyBrainComponent>();
		CachedBrainForVisuals = Brain;
		if (!Brain && !bAmbushHiddenApplied)
		{
			return;
		}
	}
	const bool bHide = Brain && Brain->IsHidden();
	if (bHide == bAmbushHiddenApplied)
	{
		return;
	}
	bAmbushHiddenApplied = bHide;
	SetActorHiddenInGame(bHide);   // replicates: mesh, nameplate and rank light vanish on every client
	if (!bHide)
	{
		// Pop out of the ground / water / disguise.
		PlayAction(FName(TEXT("EnemySlam")), 0.8f);
		FDLSpellCue Cue;
		Cue.SkillId = FName(TEXT("EnemyReveal"));
		Cue.Element = Element;
		Cue.Duration = 0.4f;
		Cue.Shape = EDLSkillShape::SelfAoE;
		Cue.Start = GetActorLocation();
		Cue.End = GetActorLocation();
		Cue.Radius = 250.f;
		Multicast_SpellCue(Cue);
	}
}

void ADLEnemyCharacter::HandleDeath(AActor* Killer)
{
	if (!HasAuthority() || IsDead())
	{
		return;
	}
	Super::HandleDeath(Killer);
	bAggroed = false;

	ADLHeroCharacter* KillerHero = Cast<ADLHeroCharacter>(Killer);
	LungeHitTime = 0.0;

	// enemy_ai_fix v2: a summoner's adds crumble with it; a summoned add gives no XP, loot or kill credit (no farming).
	if (UDLEnemyBrainComponent* DeathBrain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		DeathBrain->DespawnSummons();
		if (DeathBrain->IsSummonedAdd())
		{
			SetLifeSpan(3.f);
			return;
		}
	}

	// Analytics: kills are counted (batched by the plugin); boss kills are tracked one by one.
	{
		const TCHAR* RankName = Rank == EDLEnemyRank::Boss ? TEXT("boss") : (Rank == EDLEnemyRank::Elite ? TEXT("elite") : TEXT("normal"));
		FGlitchlessAttributes A;
		A.Add(TEXT("rank"), RankName);
		FGlitchless::Count(TEXT("enemy_kill"), A);
		if (Rank == EDLEnemyRank::Boss)
		{
			FGlitchlessAttributes B;
			B.Add(TEXT("boss"), EnemyName);
			B.Add(TEXT("level"), CharacterLevel);
			FGlitchless::Track(TEXT("boss_kill"), B);
		}
	}

	// XP (balance 4 Dec): fixed amount from the enemy row (XPFracAtLevel x XPUnit) x level difference, shared by the killer's party in range.
	{
		const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>();
		float XPFrac = Brain ? Brain->GetXPFracAtLevel() : 0.f;
		if (XPFrac <= 0.f)
		{
			// No row (prototype spawns): the balance sheet medians, normal 35, elite 200, boss 500 XP.
			XPFrac = Rank == EDLEnemyRank::Boss ? 0.5f : (Rank == EDLEnemyRank::Elite ? 0.2f : 0.035f);
		}
		DLBalance::GrantKillXP(this, KillerHero, XPFrac, CharacterLevel);
	}

	// Loot. The server rolls everything, exactly once per kill (owner decision 3). With the pack item tables loaded,
	// the whole drop goes through the pack: gear (Need / Greed for Rare and better in a group, Common / Magic round-robin
	// into the bags, solo straight to the killer), gold (min 100/mob), materials, mount, relic, the named monster's
	// unique item and the group personal bonus each kill. Only when that is not possible (tables not imported yet, or no
	// hero killer with a pack inventory) the prototype gear roller and the pack extras below run instead, never both.
	if (!DLEnemyLootDistributePack(Killer))
	{
		FRandomStream Stream(FMath::Rand());
		const float MagicFind = (KillerHero && KillerHero->GetAttributes()) ? KillerHero->GetAttributes()->GetMagicFind() : 0.f;
		TArray<FDLItem> Drops;
		DLLoot::RollEnemyDrops(Stream, Rank, CharacterLevel, MagicFind, Drops);
		for (int32 i = 0; i < Drops.Num(); ++i)
		{
			UE_LOG(LogDeathless, Log, TEXT("%s dropped %s (%s, ilvl %d)"), *EnemyName, *Drops[i].Name, *DLUtil::RarityName(Drops[i].Rarity), Drops[i].ItemLevel);
			{
				FGlitchlessAttributes L;
				L.Add(TEXT("rarity"), DLUtil::RarityName(Drops[i].Rarity));
				FGlitchless::Count(TEXT("loot_drop"), L);
				if (Drops[i].Rarity == EDLRarity::Legendary)
				{
					FGlitchless::Track(TEXT("legendary_drop"), Drops[i].Name);
				}
			}
			const float Angle = Stream.FRandRange(0.f, 2.f * PI);
			const float Dist = Stream.FRandRange(40.f, 160.f);
			ADLLootPickup::SpawnLoot(GetWorld(), Drops[i], GetActorLocation() + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f));
		}

		// Pack wallet, materials, sigils and mounts (gold min 100/mob, mount 1 in 300, group personal bonus). Gear stays
		// on the prototype roller above in this fallback: the pack items are dropped from this roll so no kill drops two
		// sets of gear.
		DLEnemyLootGrantPackExtras(Stream, KillerHero);
	}

	// Quest and social credit (kill objectives, kill counters, achievements, leaderboards).
	if (const UDLEnemyBrainComponent* KillBrain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		UDLQuestEvents::ReportEnemyKilled(KillBrain, Killer);
		UDLSocialEvents::ReportEnemyKilled(KillBrain, Killer);
	}
	else
	{
		if (APlayerState* KillerPS = UDLQuestEvents::ResolveHero(Killer))
		{
			FDLQuestKillInfo Kill;
			Kill.Level = CharacterLevel;
			Kill.Location = GetActorLocation();
			Kill.RankValue = static_cast<uint8>(Rank); Kill.DisplayName = GetDisplayName(); // R5 quest rules: dungeon boss, camp chief
			// Prototype enemies have no archetype row: the model name gives the family ("Grey wolf" -> "Wolf").
			FString LookName = GetLookName(ForcedLook);
			int32 Space = INDEX_NONE;
			if (LookName.FindLastChar(TEXT(' '), Space))
			{
				LookName = LookName.RightChop(Space + 1);
			}
			if (!LookName.IsEmpty())
			{
				Kill.Family = LookName.Left(1).ToUpper() + LookName.RightChop(1);
			}
			UDLQuestEvents::ReportKill(KillerPS, Kill);
		}
		UDLSocialEvents::ReportEnemyKilledByRank(this, (uint8)Rank, NAME_None, Killer);
	}

	if (ADLGameMode* GM = GetWorld()->GetAuthGameMode<ADLGameMode>())
	{
		GM->OnEnemyDied(this, KillerHero);
	}
	SetLifeSpan(6.f);
}

bool ADLEnemyCharacter::DLEnemyLootDistributePack(AActor* Killer)
{
	UWorld* World = GetWorld();
	UDLLootDistributionSubsystem* LootDist = World ? World->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr;
	APlayerState* KillerPS = UDLQuestEvents::ResolveHero(Killer);
	if (!LootDist || !KillerPS)
	{
		return false;
	}

	// Spawner / Breach enemies carry their spawn data on the brain (loot table, region, named item + chance, prefix).
	// The prototype rank folds Named into Elite, so the brain's rank wins when it has one.
	FDLEnemySpawnInit Info;
	const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>();
	if (Brain && !Brain->GetSpawnInit().EnemyId.IsNone())
	{
		Info = Brain->GetSpawnInit();
	}
	else
	{
		Info.Rank = Rank;
	}
	Info.Level = CharacterLevel;
	Info.bPassive = Info.bPassive || !bAggressive;

	TArray<FDLItemInstance> Gear;
	if (!LootDist->DistributeEnemyKill(KillerPS, GetActorLocation(), Info, FText::FromString(EnemyName), &Gear, this))
	{
		return false;
	}
	for (const FDLItemInstance& Item : Gear)
	{
		const FString ItemName = Item.UniqueId.IsNone() ? Item.BaseId.ToString() : Item.UniqueId.ToString();
		UE_LOG(LogDeathless, Log, TEXT("%s dropped %s (%s, ilvl %d)"), *EnemyName, *ItemName, *DLUtil::RarityName(Item.Rarity), Item.ItemLevel);
		FGlitchlessAttributes L;
		L.Add(TEXT("rarity"), DLUtil::RarityName(Item.Rarity));
		FGlitchless::Count(TEXT("loot_drop"), L);
		if (Item.Rarity == EDLRarity::Legendary)
		{
			FGlitchless::Track(TEXT("legendary_drop"), ItemName);
		}
	}
	return true;
}

void ADLEnemyCharacter::DLEnemyLootGrantPackExtras(FRandomStream& Stream, ADLHeroCharacter* KillerHero)
{
	APlayerState* KillerPS = KillerHero ? KillerHero->GetPlayerState() : nullptr;
	UWorld* World = GetWorld();
	UDLLootDistributionSubsystem* LootDist = World ? World->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr;
	UDLLootSubsystem* LootRoller = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!KillerPS || !LootDist || !UDLInventoryComponent::FindFor(KillerPS))
	{
		return;
	}
	const FVector Where = GetActorLocation();
	FDLLootContext Ctx;
	Ctx.LootSource = Rank == EDLEnemyRank::Boss ? FName(TEXT("LS_RareBoss"))
		: (Rank == EDLEnemyRank::Elite ? FName(TEXT("LS_Elite")) : (bAggressive ? FName(TEXT("LS_Normal")) : FName(TEXT("LS_Passive"))));
	Ctx.Level = CharacterLevel;
	Ctx.NearbyPlayers = FMath::Max(1, LootDist->GetLootGroup(KillerPS, Where).Num());
	if (const UDLAttributeSet* KA = KillerHero->GetAttributes())
	{
		Ctx.MagicFind = KA->GetMagicFind() / 100.f; // attribute is a percentage, the roller wants 1.0 = 100%
	}

	// Loot tables not imported yet (decision 6): a C++ fallback keeps the two hard rules, min 100 gold and the 1/300 mount.
	const bool bHasLootTables = LootRoller && LootRoller->GetGlobal(TEXT("MinGoldPerMob"), -1.f) >= 0.f;
	FDLLootResult Result;
	if (bHasLootTables)
	{
		Result = LootRoller->RollLoot(Ctx);
		Result.Items.Reset();
	}
	else
	{
		const int64 RankMult = Rank == EDLEnemyRank::Boss ? 10 : (Rank == EDLEnemyRank::Elite ? 3 : 1);
		Result.Gold = (int64)Stream.RandRange(100, 200) * RankMult + 10 * CharacterLevel;
		Result.bMount = Stream.FRand() < 1.f / 300.f;
	}
	// Boss affixes (fallback path, loot tables not imported or no pack inventory): the gold part of the affix bonus.
	{
		float AffixRarity = 0.f, AffixQuantity = 0.f, AffixGold = 1.f;
		UDLBossAffixComponent::GetLootBonus(this, AffixRarity, AffixQuantity, AffixGold);
		Result.Gold = (int64)(Result.Gold * FMath::Max(1.f, AffixGold) * (1.f + FMath::Max(0.f, AffixQuantity)));
	}
	const FText SourceName = FText::FromString(EnemyName);
	LootDist->DistributeResult(KillerPS, Where, Result, SourceName);

	// Group play: each nearby member's personal bonus (gold, family material, stone, crystal) straight to the bag.
	if (bHasLootTables && Ctx.NearbyPlayers > 1)
	{
		for (APlayerState* Member : LootDist->GetLootGroup(KillerPS, Where))
		{
			UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(Member);
			if (!Inv)
			{
				continue;
			}
			const FDLLootResult Bonus = LootRoller->RollPersonalBonus(Ctx, 1);
			if (Bonus.Gold > 0)
			{
				Inv->AddGold(Bonus.Gold, TEXT("PersonalBonus"));
			}
			for (const FDLStackDrop& S : Bonus.Stacks)
			{
				Inv->AddOrDrop(FDLInventoryEntry::MakeStack(S.ItemId, S.Count, S.Level));
			}
		}
	}
}

int32 ADLEnemyCharacter::GetStarCount() const
{
	if (const UDLEnemyBrainComponent* Brain = FindComponentByClass<UDLEnemyBrainComponent>())
	{
		if (Brain->GetStars() > 0) { return FMath::Clamp(Brain->GetStars(), 1, 5); }
	}
	return Rank == EDLEnemyRank::Boss ? 3 : (Rank == EDLEnemyRank::Elite ? 2 : 1);
}
