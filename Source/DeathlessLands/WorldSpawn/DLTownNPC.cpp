#include "WorldSpawn/DLTownNPC.h"
#include "WorldSpawn/DLWorldSpawnBody.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Townsfolk/DLTownsfolkSubsystem.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Net/UnrealNetwork.h"

ADLTownNPC::ADLTownNPC()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(false);   // never moves; the spawn transform travels with the initial bunch
	SetNetUpdateFrequency(1.f);
	SetCanBeDamaged(false);

	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(34.f, 88.f);
	Capsule->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);   // interact / cursor traces find it
	Capsule->SetGenerateOverlapEvents(false);
	Capsule->SetCanEverAffectNavigation(false);
	RootComponent = Capsule;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Capsule);
	Mesh->SetRelativeLocation(FVector(0.f, 0.f, -88.f));
	Mesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh->bEnableUpdateRateOptimizations = true;

	PropMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropMesh"));
	PropMesh->SetupAttachment(Capsule);
	PropMesh->SetRelativeLocation(FVector(0.f, 0.f, -88.f));
	PropMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PropMesh->SetGenerateOverlapEvents(false);
	PropMesh->SetCanEverAffectNavigation(false);

	QuestNPC = CreateDefaultSubobject<UDLQuestNPCComponent>(TEXT("QuestNPC"));
}

void ADLTownNPC::InitFromSpawn(FName InNPCId, const FSoftObjectPath& InBody, bool bInIsBoard, const FString& InLabel, const FString& InServices)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	NPCId = InNPCId;
	bIsBoard = bInIsBoard;
	Body = TSoftObjectPtr<USkeletalMesh>(InBody);
	SpawnLabel = InLabel;
	Services = InServices;
	if (!S->TownFolkTag.IsNone()) { Tags.AddUnique(S->TownFolkTag); }
	Tags.AddUnique(TEXT("DLWorldSpawn"));
	SetNetCullDistanceSquared(FMath::Square(FMath::Max(1.f, S->NPCNetCullDistance_m) * 100.f));
	ApplyNPCId();
}

void ADLTownNPC::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLTownNPC, NPCId);
	DOREPLIFETIME(ADLTownNPC, bIsBoard);
	DOREPLIFETIME(ADLTownNPC, Body);
	DOREPLIFETIME_CONDITION(ADLTownNPC, SpawnLabel, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLTownNPC, Services, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLTownNPC, Townsfolk, COND_InitialOnly);
}

void ADLTownNPC::BeginPlay()
{
	// Settings are read here, not in the constructor (the config may not be loaded when the CDO is built).
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	const float HalfHeight = FMath::Max(10.f, S->NPCCapsuleHalfHeight_cm);
	Capsule->SetCapsuleSize(FMath::Max(5.f, S->NPCCapsuleRadius_cm), HalfHeight);
	Mesh->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeight));
	PropMesh->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeight));
	if (S->BodyCullDistance_cm > 0.f)
	{
		Mesh->SetCullDistance(S->BodyCullDistance_cm);
		PropMesh->SetCullDistance(S->BodyCullDistance_cm);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		Mesh->SetComponentTickEnabled(false);   // nothing to animate on a dedicated server
	}

	ApplyNPCId();          // before the quest component's BeginPlay registers it
	Super::BeginPlay();
	StartBodyLoad();
}

void ADLTownNPC::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BodyHandle.IsValid())
	{
		BodyHandle->CancelHandle();
		BodyHandle.Reset();
	}
	IdleClip = nullptr;
	Super::EndPlay(EndPlayReason);
}

void ADLTownNPC::OnRep_NPCId()
{
	ApplyNPCId();
}

void ADLTownNPC::OnRep_Body()
{
	if (HasActorBegunPlay())
	{
		StartBodyLoad();
	}
}

void ADLTownNPC::OnRep_Townsfolk()
{
	if (HasActorBegunPlay())
	{
		StartBodyLoad();
	}
}

void ADLTownNPC::ApplyNPCId()
{
	if (!QuestNPC)
	{
		return;
	}
	const FName OldId = QuestNPC->NPCId;
	QuestNPC->bIsBoard = bIsBoard;
	if (!QuestNPC->HasBegunPlay())
	{
		QuestNPC->NPCId = NPCId;   // its BeginPlay registers it with the quest world subsystem
		return;
	}
	// Late id (replication after BeginPlay): move the registration by hand.
	UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	if (OldId != NPCId && W)
	{
		if (!OldId.IsNone()) { W->UnregisterNPC(QuestNPC); }
		QuestNPC->NPCId = NPCId;
		W->RegisterNPC(QuestNPC);
	}
	else
	{
		QuestNPC->NPCId = NPCId;
	}
	QuestNPC->SetComponentTickEnabled(!bIsBoard && QuestNPC->BarkRange_m > 0.f && GetNetMode() != NM_DedicatedServer);
}

void ADLTownNPC::StartBodyLoad()
{
	if (bBodyRequested || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	TArray<FSoftObjectPath> Paths;
	if (bIsBoard)
	{
		const FSoftObjectPath Board = UDLWorldSpawnSettings::Get()->BoardMesh.ToSoftObjectPath();
		if (!Board.IsNull()) { Paths.Add(Board); }
		Mesh->SetVisibility(false);
	}
	else if (Townsfolk.IsValid())
	{
		// Creator look + random gear. The townsfolk subsystem streams, dresses and budgets it; false = not ready, use Body.
		UDLTownsfolkSubsystem* TF = UDLTownsfolkSubsystem::Get(this);
		if (TF && TF->Enqueue(this, Mesh, Townsfolk, /*bCrowd*/ false))
		{
			bBodyRequested = true;
			return;
		}
		if (!Body.IsNull()) { FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath()).GatherPaths(Paths); }
	}
	else if (!Body.IsNull())
	{
		FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath()).GatherPaths(Paths);
	}
	if (Paths.Num() == 0)
	{
		return;
	}
	bBodyRequested = true;
	BodyHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate::CreateUObject(this, &ADLTownNPC::OnBodyLoaded));
}

void ADLTownNPC::OnBodyLoaded()
{
	if (bIsBoard)
	{
		if (UStaticMesh* Board = UDLWorldSpawnSettings::Get()->BoardMesh.Get())
		{
			PropMesh->SetStaticMesh(Board);
		}
		return;
	}
	UAnimSequenceBase* Idle = nullptr;
	UAnimSequenceBase* Walk = nullptr;
	FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath()).Apply(Mesh, Idle, Walk);
	IdleClip = Idle;
}
