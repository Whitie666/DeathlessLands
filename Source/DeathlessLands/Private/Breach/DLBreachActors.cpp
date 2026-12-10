#include "Breach/DLBreachActors.h"
#include "Breach/DLBreachGreyRoom.h"   // g7 R5: grey-box rooms until the Kit_Breach PLAs exist

#include "Breach/DLBreachLayout.h"
#include "Breach/DLBreachPortal.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Loot/DLLootSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

#define LOCTEXT_NAMESPACE "DLBreach"

// =============================================================================================
// Room
// =============================================================================================

ADLBreachRoom::ADLBreachRoom()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(false);
	bAlwaysRelevant = false;
	SetNetCullDistanceSquared(FMath::Square(150000.f));   // the whole interior (rooms 40 m, up to ~20 cells)
	SetNetUpdateFrequency(2.f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADLBreachRoom::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ADLBreachRoom, RoomRow, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLBreachRoom, UsedDoors, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLBreachRoom, MeshDoors, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLBreachRoom, Kind, COND_InitialOnly);
	DOREPLIFETIME(ADLBreachRoom, bSealed);
}

void ADLBreachRoom::Setup(ADLBreachPortal* InPortal, FName InRoomRow, EDLBreachRoomKind InKind, int32 InUsedDoors, int32 InMeshDoors, int32 InDepth)
{
	Portal = InPortal;
	RoomRow = InRoomRow;
	Kind = InKind;
	UsedDoors = InUsedDoors;
	MeshDoors = InMeshDoors;
	Depth = InDepth;
}

void ADLBreachRoom::BeginPlay()
{
	Super::BeginPlay();
	// Replicated InitialOnly properties are already set when BeginPlay runs on clients.
	SpawnVisuals();
	UpdateSeals();
}

void ADLBreachRoom::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		for (const TWeakObjectPtr<APawn>& P : Living)
		{
			if (APawn* Pawn = P.Get()) { Pawn->Destroy(); }
		}
	}
	Living.Reset();
	if (Visual) { Visual->Destroy(); }
	for (AActor* A : Caps) { if (A) { A->Destroy(); } }
	for (AActor* A : Seals) { if (A) { A->Destroy(); } }
	Caps.Reset();
	Seals.Reset();
	Super::EndPlay(Reason);
}

void ADLBreachRoom::SpawnVisuals()
{
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDataTable* RoomsTable = D ? D->GetRoomsTable() : nullptr;
	if (!RoomsTable)
	{
		// Clients: the director subsystem does not exist; load the table straight from the settings.
		RoomsTable = UDLBreachSettings::Get()->RoomsTable.LoadSynchronous();
	}
	const FDLBreachRoomRow* Row = RoomsTable ? RoomsTable->FindRow<FDLBreachRoomRow>(RoomRow, TEXT("DLBreachRoom"), false) : nullptr;
	if (!Row)
	{
		return;
	}
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.ObjectFlags |= RF_Transient;
	if (UClass* VisualClass = ADLBreachGreyRoom::OrGrey(Row->VisualClass.LoadSynchronous()))
	{
		// Local, non-replicated copy on every machine (server needs it for collision and navmesh).
		Visual = GetWorld()->SpawnActor<AActor>(VisualClass, GetActorTransform(), P);
		if (Visual) { Visual->SetReplicates(false); }
		ADLBreachGreyRoom::BuildIfGrey(Visual, MeshDoors);   // g7 R5: no-op for a real PLA
	}
	// Wall caps on doorways the mesh has but the layout does not use.
	const int32 CapMask = MeshDoors & ~UsedDoors;
	if (UClass* CapClass = ADLBreachGreyDoorCap::OrGrey(Row->DoorCapClass.LoadSynchronous()))
	{
		const float Half = UDLBreachSettings::Get()->RoomCellSize_cm * 0.5f;
		for (int32 Bit = 0; Bit < 4; ++Bit)
		{
			if (!(CapMask & (1 << Bit))) { continue; }
			const FIntPoint S = DLBreachDoor::Step(Bit);
			const FVector Loc = GetActorLocation() + FVector(S.X * Half, S.Y * Half, 0.f);
			const FRotator Rot(0.f, Bit * 90.f, 0.f);
			if (AActor* Cap = GetWorld()->SpawnActor<AActor>(CapClass, FTransform(Rot, Loc), P))
			{
				Cap->SetReplicates(false);
				Caps.Add(Cap);
			}
		}
	}
}

void ADLBreachRoom::OnRep_Sealed()
{
	UpdateSeals();
}

void ADLBreachRoom::UpdateSeals()
{
	for (AActor* A : Seals) { if (A) { A->Destroy(); } }
	Seals.Reset();
	if (!bSealed)
	{
		return;
	}
	const UDataTable* RoomsTable = UDLBreachSettings::Get()->RoomsTable.LoadSynchronous();
	const FDLBreachRoomRow* Row = RoomsTable ? RoomsTable->FindRow<FDLBreachRoomRow>(RoomRow, TEXT("DLBreachRoom"), false) : nullptr;
	UClass* CapClass = Row ? ADLBreachGreyDoorCap::OrGrey(Row->DoorCapClass.LoadSynchronous()) : nullptr;
	if (!CapClass)
	{
		return;
	}
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const float Half = UDLBreachSettings::Get()->RoomCellSize_cm * 0.5f;
	for (int32 Bit = 0; Bit < 4; ++Bit)
	{
		if (!(UsedDoors & (1 << Bit))) { continue; }
		const FIntPoint S = DLBreachDoor::Step(Bit);
		const FVector Loc = GetActorLocation() + FVector(S.X * Half, S.Y * Half, 0.f);
		if (AActor* Seal = GetWorld()->SpawnActor<AActor>(CapClass, FTransform(FRotator(0.f, Bit * 90.f, 0.f), Loc), P))
		{
			Seal->SetReplicates(false);
			Seals.Add(Seal);
		}
	}
}

FVector ADLBreachRoom::GetSpawnPoint(int32 Index) const
{
	const UDataTable* RoomsTable = UDLBreachSettings::Get()->RoomsTable.LoadSynchronous();
	const FDLBreachRoomRow* Row = RoomsTable ? RoomsTable->FindRow<FDLBreachRoomRow>(RoomRow, TEXT("DLBreachRoom"), false) : nullptr;
	if (Row && Row->SpawnPoints.Num() > 0)
	{
		return GetActorTransform().TransformPosition(Row->SpawnPoints[Index % Row->SpawnPoints.Num()]);
	}
	const float R = UDLBreachSettings::Get()->RoomCellSize_cm * 0.3f;
	const float Angle = Index * 2.39996f;   // golden angle ring
	const float Ring = R * (0.5f + 0.5f * ((Index % 5) / 4.f));
	return GetActorLocation() + FVector(FMath::Cos(Angle) * Ring, FMath::Sin(Angle) * Ring, 0.f);
}

FVector ADLBreachRoom::GetFeaturePoint() const
{
	const UDataTable* RoomsTable = UDLBreachSettings::Get()->RoomsTable.LoadSynchronous();
	const FDLBreachRoomRow* Row = RoomsTable ? RoomsTable->FindRow<FDLBreachRoomRow>(RoomRow, TEXT("DLBreachRoom"), false) : nullptr;
	return GetActorTransform().TransformPosition(Row ? Row->FeaturePoint : FVector::ZeroVector);
}

void ADLBreachRoom::Wake()
{
	if (bAwake || !HasAuthority())
	{
		return;
	}
	bAwake = true;
	NextRoster = 0;
	if (Roster.IsEmpty())
	{
		bCleared = true;
		return;
	}
	if (UDLBreachSettings::Get()->bSealRoomsInCombat && Kind != EDLBreachRoomKind::Entrance)
	{
		bSealed = true;
		UpdateSeals();
	}
}

void ADLBreachRoom::ServerTick()
{
	if (!bAwake || bCleared)
	{
		return;
	}
	ADLBreachPortal* P = Portal.Get();
	UWorld* World = GetWorld();
	while (P && NextRoster < Roster.Num())
	{
		const FDLRoomSpawn& S = Roster[NextRoster];
		FDLBreachSpawnRequest Req;
		Req.EnemyId = S.EnemyId;
		Req.RegionId = P->GetSpec().RegionId;   // that region's copy of shared ids
		Req.Level = EnemyLevel;
		Req.Location = GetSpawnPoint(S.SpawnPoint);
		Req.Rotation = (GetActorLocation() - Req.Location).Rotation();
		Req.Rotation.Pitch = 0.f;
		Req.IdleMode = EDLIdleMode::Guard;
		Req.ExtraEffects = P->GetEnemyModifierEffects();
		if (S.Role == EDLRaidRole::Warden || S.Role == EDLRaidRole::Paragon)
		{
			Req.bIgnoreSpawnBudget = true;
			Req.bOverrideRank = true;
			Req.RankOverride = EDLEnemyRank::Boss;
			Req.StarsOverride = S.Role == EDLRaidRole::Paragon ? 5 : 4;   // S-rank Warden = Champion, SS Paragon = Legend (balance 4 Dec)
			Req.Scale = S.Role == EDLRaidRole::Paragon ? 2.f : 1.4f;   // Paragon heroes scaled up as bosses
			Req.AggroProfileOverride = TEXT("AP_Boss");                // no leash, the room is its arena
			const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
			const FDLBreachTierRow* Tier = D ? D->GetTierRow(P->GetSpec().Tier) : nullptr;
			Req.LootTableOverride = Tier ? Tier->ChestLootSource : NAME_None;
			Req.HPMult = S.Role == EDLRaidRole::Paragon ? 80.f : 25.f;   // rank health multipliers from the doc
			// Random boss prefix / postfix / given name (shared roller, code/boss-affixes). Same Breach seed = same boss.
			const FName Context = S.Role == EDLRaidRole::Paragon ? FName(TEXT("BreachParagon"))
				: Kind == EDLBreachRoomKind::Heart ? FName(TEXT("BreachWarden")) : FName(TEXT("BreachRoomBoss"));
			// Keyed by the roster slot (not the spawn order) so a rebuilt room with dead bosses filtered out rolls the same affixes.
			const int32 Seed = (int32)HashCombine(GetTypeHash(P->GetSpec().Seed), GetTypeHash(Depth * 1000 + S.SpawnPoint));
			DLBreachSpawn::RollBoss(World, Req, Context, DLBreach::TierRowName(P->GetSpec().Tier), P->GetSpec().ThemeId, Seed);
		}
		else if (S.Role == EDLRaidRole::Elite)
		{
			Req.bOverrideRank = true;
			Req.RankOverride = EDLEnemyRank::Elite;
			Req.StarsOverride = 2;
		}
		if (Req.LootTableOverride.IsNone()) { Req.LootTableOverride = TEXT("LS_BreachMob"); }
		APawn* Pawn = DLBreachSpawn::SpawnEnemy(World, Req, this);
		if (!Pawn)
		{
			// Budget used up this frame (or a missing row: skip it so the room can still clear).
			if (!Req.bIgnoreSpawnBudget && DLBreachSpawn::RowExists(World, Req.EnemyId)) { return; }
			++NextRoster;
			continue;
		}
		if (UDLEnemyBrainComponent* Brain = Pawn->FindComponentByClass<UDLEnemyBrainComponent>())
		{
			Brain->OnDied.AddUniqueDynamic(this, &ThisClass::HandleEnemyDied);
		}
		Pawn->Tags.Add(S.Role == EDLRaidRole::Warden || S.Role == EDLRaidRole::Paragon ? FName(TEXT("BreachWarden")) : FName(TEXT("BreachMob")));
		Living.Add(Pawn);
		SpawnedSlots.Emplace(Pawn, S.SpawnPoint);
		++NextRoster;
	}
	// Deaths the brain did not broadcast (or that happened before the bind) still count once.
	for (int32 i = SpawnedSlots.Num() - 1; i >= 0; --i)
	{
		APawn* Fallen = SpawnedSlots[i].Key.Get();
		if (DLBreachSpawn::IsPawnDead(Fallen))
		{
			const int32 FallenSlot = SpawnedSlots[i].Value;
			SpawnedSlots.RemoveAtSwap(i);
			if (P) { P->OnRoomEnemyDied(this, Fallen, nullptr, FallenSlot); }
		}
	}
	if (NextRoster >= Roster.Num())
	{
		Living.RemoveAll([](const TWeakObjectPtr<APawn>& W) { return DLBreachSpawn::IsPawnDead(W.Get()); });
		if (Living.IsEmpty())
		{
			bCleared = true;
			if (bSealed) { bSealed = false; UpdateSeals(); }
		}
	}
}

int32 ADLBreachRoom::WardensAlive() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<APawn>& W : Living)
	{
		const APawn* P = W.Get();
		if (P && !DLBreachSpawn::IsPawnDead(P) && P->Tags.Contains(TEXT("BreachWarden"))) { ++N; }
	}
	// Wardens not spawned yet count as alive.
	for (int32 i = NextRoster; i < Roster.Num(); ++i)
	{
		if (Roster[i].Role == EDLRaidRole::Warden || Roster[i].Role == EDLRaidRole::Paragon) { ++N; }
	}
	return N;
}

void ADLBreachRoom::HandleEnemyDied(UDLEnemyBrainComponent* Brain, AActor* Killer)
{
	APawn* Pawn = Brain ? Brain->GetPawn() : nullptr;
	if (Pawn) { Pawn->SetLifeSpan(15.f); }
	ReportRosterDeath(Pawn, Killer);
}

void ADLBreachRoom::ReportRosterDeath(APawn* Pawn, AActor* Killer)
{
	if (!Pawn)
	{
		return;   // ServerTick reports destroyed pawns itself
	}
	int32 SlotIdx = INDEX_NONE;
	int32 Found = INDEX_NONE;
	for (int32 i = 0; i < SpawnedSlots.Num(); ++i)
	{
		if (SpawnedSlots[i].Key.Get() == Pawn)
		{
			SlotIdx = SpawnedSlots[i].Value;
			Found = i;
			break;
		}
	}
	if (Found == INDEX_NONE)
	{
		return;   // not ours, or already reported
	}
	SpawnedSlots.RemoveAtSwap(Found);
	if (ADLBreachPortal* P = Portal.Get()) { P->OnRoomEnemyDied(this, Pawn, Killer, SlotIdx); }
}

// =============================================================================================
// Heart
// =============================================================================================

ADLBreachHeart::ADLBreachHeart()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	// WorldStatic object type: hero projectiles (which block on WorldStatic only) stop on the Heart and burst there.
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCanEverAffectNavigation(false);
	// Grey-box fallback until HeartClass (BP) sets a real mesh.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BreachHeartMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (BreachHeartMesh.Succeeded()) { Mesh->SetStaticMesh(BreachHeartMesh.Object); }
	SetCanBeDamaged(true);
}

void ADLBreachHeart::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLBreachHeart, HP);
	DOREPLIFETIME(ADLBreachHeart, MaxHP);
	DOREPLIFETIME(ADLBreachHeart, bVulnerable);
}

void ADLBreachHeart::Setup(ADLBreachPortal* InPortal, float InMaxHP)
{
	Portal = InPortal;
	MaxHP = FMath::Max(1.f, InMaxHP);
	HP = MaxHP;
}

void ADLBreachHeart::SetVulnerable(bool bInVulnerable)
{
	if (bVulnerable != bInVulnerable)
	{
		bVulnerable = bInVulnerable;
		OnRep_Heart();
	}
}

void ADLBreachHeart::ApplyHeartDamage(float Amount, AActor* DamageInstigator)
{
	if (!HasAuthority() || bShattered || !bVulnerable || Amount <= 0.f)
	{
		return;
	}
	HP = FMath::Max(0.f, HP - Amount);
	OnRep_Heart();
	if (HP <= 0.f)
	{
		bShattered = true;
		OnHeartShattered();
		if (ADLBreachPortal* P = Portal.Get()) { P->OnHeartDestroyed(DamageInstigator); }
	}
}

void ADLBreachHeart::DamageHeartsNear(AActor* Source, const FVector& Origin, const FVector& Forward, float Reach, float MinDot, float Amount)
{
	UWorld* World = Source ? Source->GetWorld() : nullptr;
	if (!World || !Source->HasAuthority() || Amount <= 0.f)
	{
		return;
	}
	const FVector Fwd2D = Forward.GetSafeNormal2D();
	int32 Checked = 0;
	for (TActorIterator<ADLBreachHeart> It(World); It && Checked < 24; ++It, ++Checked)
	{
		ADLBreachHeart* H = *It;
		if (!H || H->bShattered || !H->bVulnerable)
		{
			continue;
		}
		const FVector To = H->GetActorLocation() - Origin;
		const float Dist2D = To.Size2D();
		if (Dist2D > Reach + 150.f || FMath::Abs(To.Z) > Reach + 400.f)
		{
			continue;
		}
		if (MinDot > -1.f && Dist2D > 150.f && !Fwd2D.IsNearlyZero()
			&& FVector::DotProduct(Fwd2D, FVector(To.X, To.Y, 0.f) / Dist2D) < MinDot)
		{
			continue;
		}
		H->ApplyHeartDamage(Amount, Source);
	}
}

float ADLBreachHeart::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Applied = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	ApplyHeartDamage(DamageAmount, EventInstigator ? EventInstigator->GetPawn() : DamageCauser);
	return Applied;
}

void ADLBreachHeart::OnRep_Heart()
{
	OnHeartChanged();
}

// =============================================================================================
// Chest
// =============================================================================================

ADLBreachChest::ADLBreachChest()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Mesh->SetCanEverAffectNavigation(false);
	// Grey-box fallback until ChestClass (BP) sets a real mesh.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BreachChestMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (BreachChestMesh.Succeeded()) { Mesh->SetStaticMesh(BreachChestMesh.Object); }
}

void ADLBreachChest::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLBreachChest, bOpened);
}

void ADLBreachChest::Setup(const FDLLootContext& InContext, int32 InExtraItemRolls, int32 InGuaranteedLegendaries, ADLBreachPortal* InPortal)
{
	Context = InContext;
	ExtraItemRolls = InExtraItemRolls;
	GuaranteedLegendaries = InGuaranteedLegendaries;
	Portal = InPortal;
}

bool ADLBreachChest::ServerInteract(APawn* User)
{
	if (bOpened || !HasAuthority())
	{
		return false;
	}
	UDLLootSubsystem* Loot = GetWorld()->GetSubsystem<UDLLootSubsystem>();
	if (!Loot)
	{
		return false;
	}
	bOpened = true;
	OnOpened();

	TArray<APawn*> Recipients;
	if (ADLBreachPortal* P = Portal.Get()) { Recipients = P->GetPlayersInside(); }
	if (User)
	{
		// The opener leads the hand-out (gold remainder, solo reservation).
		Recipients.Remove(User);
		Recipients.Insert(User, 0);
	}
	FDLLootContext Ctx = Context;
	Ctx.NearbyPlayers = FMath::Max(1, Recipients.Num());

	FDLLootResult Result = Loot->RollLoot(Ctx);
	// Item quantity bonus (tier + modifiers): whole extra rolls of the same source.
	for (int32 i = 0; i < ExtraItemRolls; ++i)
	{
		const FDLLootResult Extra = Loot->RollLoot(Ctx);
		Result.Items.Append(Extra.Items);
		Result.Stacks.Append(Extra.Stacks);
		Result.Gold += Extra.Gold;
	}
	for (int32 i = 0; i < GuaranteedLegendaries; ++i)
	{
		Result.Items.Add(Loot->RollItem(EDLRarity::Legendary, Ctx.Level));
	}
	if (ADLBreachPortal* P = Portal.Get()) { P->OnChestOpened(this, User, Result); }
	if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
	{
		D->BroadcastLoot(Result, GetActorLocation(), Recipients, Ctx.LootSource);
	}
	SetLifeSpan(30.f);
	return true;
}

FText ADLBreachChest::GetInteractPrompt(const APawn* User) const
{
	return bOpened ? FText::GetEmpty() : LOCTEXT("OpenChest", "Open the Breach chest");
}

// =============================================================================================
// Exit
// =============================================================================================

ADLBreachExit::ADLBreachExit()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Mesh->SetCanEverAffectNavigation(false);
	// Grey-box fallback until ExitClass (BP) sets a real mesh.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BreachExitMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (BreachExitMesh.Succeeded()) { Mesh->SetStaticMesh(BreachExitMesh.Object); }
}

void ADLBreachExit::Setup(ADLBreachPortal* InPortal)
{
	Portal = InPortal;
}

bool ADLBreachExit::ServerInteract(APawn* User)
{
	ADLBreachPortal* P = Portal.Get();
	if (!P || !User)
	{
		return false;
	}
	P->EjectPlayer(User);
	return true;
}

FText ADLBreachExit::GetInteractPrompt(const APawn* User) const
{
	return LOCTEXT("LeaveBreach", "Leave the Breach (the timer keeps running)");
}

#undef LOCTEXT_NAMESPACE
