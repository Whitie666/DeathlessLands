#include "Breach/DLBreachPortal.h"
#include "Breach/DLBreachEmergence.h"
#include "Breach/DLBossAffixComponent.h"

#include "Breach/DLBreachLayout.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Loot/DLLootTypes.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"

#define LOCTEXT_NAMESPACE "DLBreach"

ADLBreachPortal::ADLBreachPortal()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	bReplicates = true;
	SetReplicatingMovement(false);
	SetNetCullDistanceSquared(FMath::Square(40000.f));   // 400 m: the map marker covers the rest
	SetNetUpdateFrequency(2.f);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(Root);
	InteractSphere->InitSphereRadius(400.f);
	InteractSphere->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	InteractSphere->SetCanEverAffectNavigation(false);
	Emergence = CreateDefaultSubobject<UDLBreachEmergenceComponent>(TEXT("Emergence"));
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;   // spawned at runtime anyway; never streamed out on the server
#endif
}

void ADLBreachPortal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLBreachPortal, RepTier);
	DOREPLIFETIME(ADLBreachPortal, RepLevel);
	DOREPLIFETIME(ADLBreachPortal, RepState);
	DOREPLIFETIME(ADLBreachPortal, RepModifiers);
	DOREPLIFETIME(ADLBreachPortal, RepTheme);
	DOREPLIFETIME(ADLBreachPortal, RepRemaining);
}

void ADLBreachPortal::BeginPlay()
{
	Super::BeginPlay();
	RemainingStamp = FPlatformTime::Seconds();
}

void ADLBreachPortal::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		TeardownInterior();
	}
	Super::EndPlay(Reason);
}

// ---- Director API ---------------------------------------------------------------------------------

void ADLBreachPortal::InitFromSpec(const FDLBreachSpec& InSpec)
{
	Spec = InSpec;
	RoomStream.Initialize(Spec.Seed ^ 0x5bd1e995);
	RepTier = Spec.Tier;
	RepLevel = Spec.Level;
	RepState = Spec.State;
	RepModifiers = Spec.Modifiers;
	RepTheme = Spec.ThemeId;
	OnRep_Presentation();
	if (Emergence) { Emergence->ServerBegin(Spec); }   // tremor, rising cave, flames
}

void ADLBreachPortal::UpdateSpec(const FDLBreachSpec& InSpec)
{
	Spec = InSpec;
	RepTier = Spec.Tier;
	RepLevel = Spec.Level;
	RepState = Spec.State;
	OnRep_Presentation();
	// Rooms that have not woken yet fight at the new level (swelling makes the rest of the run harder).
	for (ADLBreachRoom* Room : Rooms)
	{
		if (Room && !Room->IsAwake()) { Room->EnemyLevel = Spec.Level; }
	}
}

void ADLBreachPortal::SetRemainingSeconds(float Seconds)
{
	// Replicate in whole seconds so the property only changes once a second.
	const float Rounded = FMath::CeilToFloat(FMath::Max(0.f, Seconds));
	if (!FMath::IsNearlyEqual(Rounded, RepRemaining))
	{
		RepRemaining = Rounded;
		RemainingStamp = FPlatformTime::Seconds();
	}
}

float ADLBreachPortal::GetRemainingSeconds() const
{
	return FMath::Max(0.f, RepRemaining - static_cast<float>(FPlatformTime::Seconds() - RemainingStamp));
}

void ADLBreachPortal::OnRep_Presentation()
{
	if (Emergence) { Emergence->OnPortalPresentationChanged(); }
	OnPresentationChanged();
}

void ADLBreachPortal::OnRep_Remaining()
{
	RemainingStamp = FPlatformTime::Seconds();
}

void ADLBreachPortal::CloseAndEject(EDLBreachState FinalState)
{
	Spec.State = FinalState;
	RepState = FinalState;
	OnRep_Presentation();
	OnBreachClosing(FinalState);
	TArray<APawn*> Inside = GetPlayersInside();
	for (APawn* P : Inside) { EjectPlayer(P); }
	TeardownInterior();
	SetActorTickEnabled(false);
	SetLifeSpan(5.f);   // lets clients play the closing VFX
}

// ---- Entry ----------------------------------------------------------------------------------------

bool ADLBreachPortal::ServerInteract(APawn* User)
{
	return EnterPlayer(User);
}

FText ADLBreachPortal::GetInteractPrompt(const APawn* User) const
{
	if (RepState != EDLBreachState::Open)
	{
		return FText::GetEmpty();
	}
	if (Emergence && !Emergence->IsOpenForEntry())
	{
		return LOCTEXT("BreachRising", "The Breach is still breaking through...");
	}
	return FText::Format(LOCTEXT("EnterBreach", "Enter the Breach (Tier {0}, level {1})"),
		FText::FromName(DLBreach::TierRowName(RepTier)), FText::AsNumber(RepLevel));
}

bool ADLBreachPortal::EnterPlayer(APawn* Player)
{
	if (!HasAuthority() || !Player || Spec.State != EDLBreachState::Open)
	{
		return false;
	}
	if (Emergence && !Emergence->IsOpenForEntry())
	{
		return false;   // still rising
	}
	if (Rooms.IsEmpty() && !BuildInterior())
	{
		return false;
	}
	const ADLBreachRoom* Entrance = Rooms.Num() > 0 ? Rooms[0].Get() : nullptr;
	if (!Entrance)
	{
		return false;
	}
	float HalfHeight = 90.f;
	if (const ACharacter* C = Cast<ACharacter>(Player)) { HalfHeight = C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
	const FVector Offset(FMath::FRandRange(-150.f, 150.f), FMath::FRandRange(-150.f, 150.f), 0.f);
	bool bGround = false;
	FVector Dest = DLBreachSpawn::ProjectToGround(GetWorld(), Entrance->GetActorLocation() + Offset, 400.f, HalfHeight, &bGround);
	if (!bGround)
	{
		// Try the room centre before giving up (the random offset may sit over a gap).
		Dest = DLBreachSpawn::ProjectToGround(GetWorld(), Entrance->GetActorLocation(), 400.f, HalfHeight, &bGround);
	}
	if (!bGround)
	{
		// No floor (room visual not built yet): never drop a hero 2.5 km (fall damage is lethal above 28 m).
		UE_LOG(LogTemp, Error, TEXT("Breach %d: the entrance room %s has no floor or navmesh; entry refused"), Spec.BreachId, *GetNameSafe(Entrance));
		return false;
	}
	if (!Player->TeleportTo(Dest, Player->GetActorRotation(), false, true))
	{
		return false;
	}
	PlayersInside.Add(Player);
	Contributors.Add(Player);
	ApplyPlayerModifiers(Player);
	EmptySince = 0.0;
	return true;
}

void ADLBreachPortal::EjectPlayer(APawn* Player)
{
	if (!Player)
	{
		return;
	}
	RemovePlayerModifiers(Player);
	PlayersInside.Remove(Player);
	float HalfHeight = 90.f;
	if (const ACharacter* C = Cast<ACharacter>(Player)) { HalfHeight = C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
	const FVector Ring = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 450.f;
	const FVector Dest = DLBreachSpawn::ProjectToGround(GetWorld(), GetActorLocation() + Ring, 300.f, HalfHeight);
	Player->TeleportTo(Dest, Player->GetActorRotation(), false, true);
}

TArray<APawn*> ADLBreachPortal::GetPlayersInside() const
{
	TArray<APawn*> Out;
	for (const TWeakObjectPtr<APawn>& W : PlayersInside)
	{
		if (APawn* P = W.Get()) { Out.Add(P); }
	}
	return Out;
}

// ---- Modifiers ------------------------------------------------------------------------------------

void ADLBreachPortal::ApplyPlayerModifiers(APawn* Player)
{
	if (PlayerModEffects.IsEmpty() || PlayerModHandles.Contains(Player))
	{
		return;
	}
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	if (!ASC)
	{
		return;
	}
	TArray<FActiveGameplayEffectHandle>& Handles = PlayerModHandles.Add(Player);
	for (const TSubclassOf<UGameplayEffect>& GE : PlayerModEffects)
	{
		const FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(GE, Spec.Level, ASC->MakeEffectContext());
		if (SpecHandle.IsValid()) { Handles.Add(ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get())); }
	}
}

void ADLBreachPortal::RemovePlayerModifiers(APawn* Player)
{
	TArray<FActiveGameplayEffectHandle> Handles;
	if (!PlayerModHandles.RemoveAndCopyValue(Player, Handles))
	{
		return;
	}
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player))
	{
		for (const FActiveGameplayEffectHandle& H : Handles) { ASC->RemoveActiveGameplayEffect(H); }
	}
}

// ---- Interior -------------------------------------------------------------------------------------

FBox ADLBreachPortal::GetInteriorBounds() const
{
	const float Half = UDLBreachSettings::Get()->SlotSpacing_cm * 0.5f;
	return FBox(InteriorOrigin - FVector(Half, Half, 6000.f), InteriorOrigin + FVector(Half, Half, 6000.f));
}

FName ADLBreachPortal::PickRoomRow(EDLBreachRoomKind Kind, int32 NeededDoors, int32& OutQuarter, int32& OutMeshDoors) const
{
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDataTable* Table = D ? D->GetRoomsTable() : nullptr;
	const FDLBreachThemeRow* Theme = D ? D->GetThemeRow(Spec.ThemeId) : nullptr;
	if (!Table)
	{
		return NAME_None;
	}
	const FName Kit = Theme ? Theme->RoomKit : NAME_None;

	struct FCand { FName Row; int32 Quarter; int32 Mesh; float Weight; };
	TArray<FCand> Best;
	int32 BestExtra = MAX_int32;
	// Pass 0: the theme's kit. Pass 1: any kit (so a half-built kit never breaks a Breach).
	for (int32 Pass = 0; Pass < 2 && Best.IsEmpty(); ++Pass)
	{
		for (const TPair<FName, uint8*>& It : Table->GetRowMap())
		{
			const FDLBreachRoomRow* Row = reinterpret_cast<const FDLBreachRoomRow*>(It.Value);
			if (!Row || Row->Kind != Kind || (Pass == 0 && Row->Kit != Kit))
			{
				continue;
			}
			for (int32 Q = 0; Q < 4; ++Q)
			{
				const int32 Rot = DLBreachDoor::Rotate(Row->DoorMask, Q);
				if ((Rot & NeededDoors) != NeededDoors)
				{
					continue;
				}
				const int32 Extra = DLBreachDoor::CountBits(Rot & ~NeededDoors);
				if (Extra < BestExtra)
				{
					BestExtra = Extra;
					Best.Reset();
				}
				if (Extra == BestExtra)
				{
					Best.Add({ It.Key, Q, Rot, FMath::Max(0.01f, Row->RollWeight) });
				}
			}
		}
	}
	if (Best.IsEmpty())
	{
		return NAME_None;
	}
	float Total = 0.f;
	for (const FCand& C : Best) { Total += C.Weight; }
	float Roll = RoomStream.FRandRange(0.f, Total);
	for (const FCand& C : Best)
	{
		Roll -= C.Weight;
		if (Roll <= 0.f)
		{
			OutQuarter = C.Quarter;
			OutMeshDoors = C.Mesh;
			return C.Row;
		}
	}
	OutQuarter = Best.Last().Quarter;
	OutMeshDoors = Best.Last().Mesh;
	return Best.Last().Row;
}

int32 ADLBreachPortal::RoomPoints(int32 Depth, FRandomStream& Rand) const
{
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const FDLBreachTierRow* Tier = D ? D->GetTierRow(Spec.Tier) : nullptr;
	const int32 Base = Tier ? Rand.RandRange(Tier->RoomPointsMin, FMath::Max(Tier->RoomPointsMin, Tier->RoomPointsMax)) : 8;
	// Deeper rooms are a little harder (+6% per step, guess).
	return FMath::RoundToInt(Base * CachedRoomPointsMult * (1.f + 0.06f * Depth));
}

bool ADLBreachPortal::BuildInterior()
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const FDLBreachTierRow* Tier = D ? D->GetTierRow(Spec.Tier) : nullptr;
	const FDLBreachThemeRow* Theme = D ? D->GetThemeRow(Spec.ThemeId) : nullptr;
	if (!D || !Tier || !Theme)
	{
		UE_LOG(LogTemp, Warning, TEXT("Breach %d: missing tier or theme row, cannot build"), Spec.BreachId);
		return false;
	}
	Slot = D->AcquireInteriorSlot();
	if (Slot == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("Breach %d: all %d interior slots in use"), Spec.BreachId, S->MaxSlots);
		return false;
	}
	InteriorOrigin = D->GetSlotOrigin(Slot);

	// Modifiers -> cached effects and multipliers.
	EnemyModEffects.Reset();
	PlayerModEffects.Reset();
	CachedRoomPointsMult = 1.f;
	CachedExtraEliteChance = 0.f;
	CachedExtraWardens = 0;
	for (const FName& ModId : Spec.Modifiers)
	{
		if (const FDLBreachModifierRow* Mod = D->GetModifierRow(ModId))
		{
			if (TSubclassOf<UGameplayEffect> GE = Mod->EnemyEffect.LoadSynchronous()) { EnemyModEffects.Add(GE); }
			if (TSubclassOf<UGameplayEffect> GE = Mod->PlayerEffect.LoadSynchronous()) { PlayerModEffects.Add(GE); }
			CachedRoomPointsMult *= Mod->RoomPointsMult;
			CachedExtraEliteChance += Mod->ExtraEliteChance;
			CachedExtraWardens += Mod->ExtraWardens;
		}
	}

	// Same seed -> same plan every time the interior is (re)built.
	FRandomStream Rand(Spec.Seed);
	const int32 Combat = Rand.RandRange(Tier->CombatRoomsMin, FMath::Max(Tier->CombatRoomsMin, Tier->CombatRoomsMax));
	FDLBreachLayout Layout;
	if (!Layout.Generate(Spec.Seed, Combat, Tier->VaultRoomsMax))
	{
		D->ReleaseInteriorSlot(Slot);
		Slot = INDEX_NONE;
		return false;
	}
	RoomStream.Initialize(Spec.Seed ^ 0x5bd1e995);

	TArray<FDLThemeEnemy> Pool;
	DLBreach::ParseThemeEnemies(Theme->Enemies, Pool);
	TArray<FDLThemeEnemy> Cheap;     // costs that fit any budget
	TArray<FDLThemeEnemy> Elites;
	for (const FDLThemeEnemy& E : Pool)
	{
		(E.Role == EDLRaidRole::Elite ? Elites : Cheap).Add(E);
	}
	TArray<FName> Wardens, Paragons;
	DLBreach::ParseNameList(Theme->Wardens, Wardens);
	DLBreach::ParseNameList(Theme->ParagonBosses, Paragons);

	auto SpendPoints = [&](int32 Points, TArray<FDLRoomSpawn>& Out)
	{
		int32 Spawn = Out.Num();
		int32 Guard = 64;
		while (Points > 0 && Guard-- > 0 && (Cheap.Num() > 0 || Elites.Num() > 0))
		{
			const bool bElite = Elites.Num() > 0 && Points >= 10 && (Rand.FRand() < 0.2f + CachedExtraEliteChance);
			const TArray<FDLThemeEnemy>& From = bElite ? Elites : (Cheap.Num() > 0 ? Cheap : Elites);
			const FDLThemeEnemy& Pick = From[Rand.RandRange(0, From.Num() - 1)];
			const int32 Cost = FMath::Max(1, FMath::RoundToInt(DLBreach::RoleCost(Pick.Role)));
			if (Cost > Points && !bElite)
			{
				// Too pricey: try once for something that fits, else stop.
				bool bFound = false;
				for (const FDLThemeEnemy& C : Cheap)
				{
					if (DLBreach::RoleCost(C.Role) <= Points) { Out.Add({ C.EnemyId, C.Role, Spawn++ }); Points -= FMath::Max(1, FMath::RoundToInt(DLBreach::RoleCost(C.Role))); bFound = true; break; }
				}
				if (!bFound) { break; }
				continue;
			}
			Out.Add({ Pick.EnemyId, Pick.Role, Spawn++ });
			Points -= Cost;
		}
	};

	UWorld* World = GetWorld();
	const float Cell = S->RoomCellSize_cm;
	Rooms.Reset();
	for (int32 i = 0; i < Layout.Rooms.Num(); ++i)
	{
		const FDLBreachLayoutRoom& LR = Layout.Rooms[i];
		int32 Quarter = 0, MeshDoors = 0;
		FName RowName = PickRoomRow(LR.Kind, LR.DoorMask, Quarter, MeshDoors);
		if (RowName.IsNone() && LR.Kind != EDLBreachRoomKind::Combat)
		{
			RowName = PickRoomRow(EDLBreachRoomKind::Combat, LR.DoorMask, Quarter, MeshDoors);   // kit has no special room yet
		}
		if (RowName.IsNone())
		{
			UE_LOG(LogTemp, Error, TEXT("Breach %d: no room in DT_BreachRooms fits doors %d (kind %d). Add a 4-door room to every kit."), Spec.BreachId, LR.DoorMask, (int32)LR.Kind);
			TeardownInterior();
			return false;
		}
		const FVector Loc = InteriorOrigin + FVector(LR.Cell.X * Cell, LR.Cell.Y * Cell, 0.f);
		const FTransform Xf(FRotator(0.f, Quarter * 90.f, 0.f), Loc);
		ADLBreachRoom* Room = World->SpawnActorDeferred<ADLBreachRoom>(ADLBreachRoom::StaticClass(), Xf, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Room)
		{
			continue;
		}
		Room->Setup(this, RowName, LR.Kind, LR.DoorMask, MeshDoors, LR.Depth);
		Room->EnemyLevel = Spec.Level;
		Room->LayoutIndex = i;
		switch (LR.Kind)
		{
		case EDLBreachRoomKind::Combat:
			SpendPoints(RoomPoints(LR.Depth, Rand), Room->Roster);
			break;
		case EDLBreachRoomKind::Vault:
			if (Rand.FRand() < 0.5f) { SpendPoints(10, Room->Roster); }   // half the vaults are guarded (guess)
			break;
		case EDLBreachRoomKind::Heart:
		{
			int32 SpawnIdx = 0;
			if (Tier->bParagonBoss && Paragons.Num() > 0)
			{
				Room->Roster.Add({ Paragons[Rand.RandRange(0, Paragons.Num() - 1)], EDLRaidRole::Paragon, SpawnIdx++ });
			}
			const int32 NumWardens = (Tier->bParagonBoss && Paragons.Num() > 0 ? 0 : Tier->Wardens) + CachedExtraWardens;
			for (int32 w = 0; w < NumWardens && Wardens.Num() > 0; ++w)
			{
				Room->Roster.Add({ Wardens[Rand.RandRange(0, Wardens.Num() - 1)], EDLRaidRole::Warden, SpawnIdx++ });
			}
			SpendPoints(RoomPoints(LR.Depth, Rand) / 2, Room->Roster);   // the Warden's guard
			break;
		}
		default:
			break;
		}
		// Enemies killed before an empty-interior teardown stay dead (the rolls above ran anyway, so the seed plan is unchanged).
		if (KilledRosterSlots.Num() > 0)
		{
			Room->Roster.RemoveAll([this, i](const FDLRoomSpawn& R) { return KilledRosterSlots.Contains(FIntPoint(i, R.SpawnPoint)); });
		}
		Room->FinishSpawning(Xf);
		Rooms.Add(Room);
	}

	// Heart, exit and vault chests.
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	for (ADLBreachRoom* Room : Rooms)
	{
		if (!Room) { continue; }
		const FVector Feature = Room->GetFeaturePoint() + FVector(0, 0, 50.f);
		if (Room->GetKind() == EDLBreachRoomKind::Heart)
		{
			UClass* HeartClass = S->HeartClass.IsNull() ? ADLBreachHeart::StaticClass() : S->HeartClass.LoadSynchronous();
			Heart = World->SpawnActor<ADLBreachHeart>(HeartClass ? HeartClass : ADLBreachHeart::StaticClass(), FTransform(Feature), P);
			if (Heart) { Heart->Setup(this, 3000.f * (1.f + 0.1f * Spec.Level)); }   // guess: ~20 s for a level-matched party
		}
		else if (Room->GetKind() == EDLBreachRoomKind::Entrance)
		{
			UClass* ExitClass = S->ExitClass.IsNull() ? ADLBreachExit::StaticClass() : S->ExitClass.LoadSynchronous();
			Exit = World->SpawnActor<ADLBreachExit>(ExitClass ? ExitClass : ADLBreachExit::StaticClass(), FTransform(Feature), P);
			if (Exit) { Exit->Setup(this); }
		}
		else if (Room->GetKind() == EDLBreachRoomKind::Vault && !OpenedVaultRooms.Contains(Room->LayoutIndex))
		{
			UClass* ChestClass = S->ChestClass.IsNull() ? ADLBreachChest::StaticClass() : S->ChestClass.LoadSynchronous();
			if (ADLBreachChest* Chest = World->SpawnActor<ADLBreachChest>(ChestClass ? ChestClass : ADLBreachChest::StaticClass(), FTransform(Feature), P))
			{
				FDLLootContext Ctx;
				Ctx.LootSource = TEXT("LS_CampChest");
				Ctx.FamilyRow = Theme->FamilyLoot;
				Ctx.Region = Spec.RegionId;
				Ctx.Level = Spec.Level;
				Chest->Setup(Ctx, 0, 0, this);
				Chest->VaultRoomIndex = Room->LayoutIndex;
				Chests.Add(Chest);
			}
		}
	}
	UE_LOG(LogTemp, Log, TEXT("Breach %d built in slot %d: %d rooms, theme %s, level %d"), Spec.BreachId, Slot, Rooms.Num(), *Spec.ThemeId.ToString(), Spec.Level);
	return true;
}

void ADLBreachPortal::TeardownInterior()
{
	for (const TPair<TWeakObjectPtr<APawn>, TArray<FActiveGameplayEffectHandle>>& It : PlayerModHandles)
	{
		if (APawn* P = It.Key.Get())
		{
			if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(P))
			{
				for (const FActiveGameplayEffectHandle& H : It.Value) { ASC->RemoveActiveGameplayEffect(H); }
			}
		}
	}
	PlayerModHandles.Reset();
	PlayersInside.Reset();
	for (ADLBreachRoom* Room : Rooms) { if (Room) { Room->Destroy(); } }
	Rooms.Reset();
	if (Heart) { Heart->Destroy(); Heart = nullptr; }
	if (Exit) { Exit->Destroy(); Exit = nullptr; }
	for (ADLBreachChest* C : Chests) { if (C) { C->Destroy(); } }
	Chests.Reset();
	if (Slot != INDEX_NONE)
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->ReleaseInteriorSlot(Slot); }
		Slot = INDEX_NONE;
	}
}

void ADLBreachPortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || Rooms.IsEmpty())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextInteriorTick)
	{
		NextInteriorTick = Now + 0.5;
		ServerInteriorTick();
	}
}

void ADLBreachPortal::ServerInteriorTick()
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	if (!D)
	{
		return;
	}
	const FBox Bounds = GetInteriorBounds();

	// Who is inside right now (covers deaths, revives, disconnects, other ways in).
	TSet<TWeakObjectPtr<APawn>> Now;
	for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns())
	{
		APawn* P = W.Get();
		if (P && Bounds.IsInside(P->GetActorLocation()))
		{
			Now.Add(P);
			if (!PlayersInside.Contains(P)) { ApplyPlayerModifiers(P); Contributors.Add(P); }
		}
	}
	for (const TWeakObjectPtr<APawn>& W : PlayersInside)
	{
		if (!Now.Contains(W) && W.IsValid()) { RemovePlayerModifiers(W.Get()); }
	}
	PlayersInside = MoveTemp(Now);

	// Wake rooms near players. With sealing on, only when the player is well inside the room.
	const float WakeR = S->bSealRoomsInCombat ? S->RoomCellSize_cm * 0.3f : S->RoomWakeRadius_m * 100.f;
	for (ADLBreachRoom* Room : Rooms)
	{
		if (!Room) { continue; }
		if (!Room->IsAwake())
		{
			for (const TWeakObjectPtr<APawn>& W : PlayersInside)
			{
				if (const APawn* P = W.Get(); P && FVector::Dist2D(P->GetActorLocation(), Room->GetActorLocation()) < WakeR)
				{
					Room->EnemyLevel = Spec.Level;
					Room->Wake();
					break;
				}
			}
		}
		Room->ServerTick();
		if (Room->GetKind() == EDLBreachRoomKind::Heart && Heart && Room->IsAwake())
		{
			Heart->SetVulnerable(Room->WardensAlive() == 0);
		}
	}

	// Nobody inside an open Breach for a while: free the slot (rebuilt fresh from the seed on next entry).
	if (PlayersInside.IsEmpty() && Spec.State == EDLBreachState::Open)
	{
		const double T = GetWorld()->GetTimeSeconds();
		if (EmptySince <= 0.0) { EmptySince = T; }
		else if (T - EmptySince > S->EmptyInteriorTeardown_s) { TeardownInterior(); EmptySince = 0.0; }
	}
	else
	{
		EmptySince = 0.0;
	}
}

void ADLBreachPortal::OnRoomEnemyDied(ADLBreachRoom* Room, APawn* Enemy, AActor* Killer, int32 RosterSlot)
{
	// Each roster slot counts once, also across interior rebuilds (no farming the affix bonus).
	if (Room && RosterSlot != INDEX_NONE)
	{
		bool bAlreadyKilled = false;
		KilledRosterSlots.Add(FIntPoint(Room->LayoutIndex, RosterSlot), &bAlreadyKilled);
		if (bAlreadyKilled)
		{
			return;
		}
	}
	// Room bookkeeping happens in the room's ServerTick; hook quest "kill N Breach mobs" here if needed.
	// Boss affixes add their loot bonus to the Heart chest (Minor +5%, Major +10%, Mythic +20%; some add gold).
	float Rarity = 0.f, Quantity = 0.f, Gold = 1.f;
	UDLBossAffixComponent::GetLootBonus(Enemy, Rarity, Quantity, Gold);
	AffixRarityBonus += Rarity;
	AffixQuantityBonus += Quantity;
	AffixGoldMult *= Gold;
}

void ADLBreachPortal::OnHeartDestroyed(AActor* Killer)
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	if (!D || Spec.State != EDLBreachState::Open)
	{
		return;
	}
	const FDLBreachTierRow* Tier = D->GetTierRow(Spec.Tier);
	const FDLBreachThemeRow* Theme = D->GetThemeRow(Spec.ThemeId);
	const UDLBreachSettings* S = UDLBreachSettings::Get();

	// The Heart chest: tier loot + modifier bonuses.
	float Quantity = Tier ? Tier->LootQuantityBonus : 0.f;
	float Rarity = Tier ? Tier->LootRarityBonus : 0.f;
	for (const FName& ModId : Spec.Modifiers)
	{
		if (const FDLBreachModifierRow* Mod = D->GetModifierRow(ModId)) { Quantity += Mod->LootQuantityBonus; Rarity += Mod->LootRarityBonus; }
	}
	Quantity += AffixQuantityBonus;
	Rarity += AffixRarityBonus;
	int32 ExtraRolls = FMath::FloorToInt(Quantity);
	if (FMath::FRand() < Quantity - ExtraRolls) { ++ExtraRolls; }

	FDLLootContext Ctx;
	Ctx.LootSource = Tier ? Tier->ChestLootSource : FName(TEXT("LS_BreachBoss_C"));
	Ctx.FamilyRow = Theme ? Theme->FamilyLoot : NAME_None;
	Ctx.Region = Spec.RegionId;
	Ctx.Level = Spec.Level;
	Ctx.MagicFind = Rarity;
	Ctx.GoldFind = FMath::Max(0.f, AffixGoldMult - 1.f);   // "the Greedy" and friends
	const FVector Where = Heart ? Heart->GetActorLocation() : GetActorLocation();
	UClass* ChestClass = S->ChestClass.IsNull() ? ADLBreachChest::StaticClass() : S->ChestClass.LoadSynchronous();
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (ADLBreachChest* Chest = GetWorld()->SpawnActor<ADLBreachChest>(ChestClass ? ChestClass : ADLBreachChest::StaticClass(), FTransform(Where), P))
	{
		Chest->Setup(Ctx, ExtraRolls, Tier ? Tier->GuaranteedLegendaries : 0, this);
		Chests.Add(Chest);
	}

	TArray<APawn*> Party;
	for (const TWeakObjectPtr<APawn>& W : Contributors)
	{
		if (APawn* Pawn = W.Get()) { Party.Add(Pawn); }
	}
	D->NotifyBreachCleared(this, Party);
	Spec.State = EDLBreachState::Cleared;
	RepState = EDLBreachState::Cleared;
	OnRep_Presentation();
}

void ADLBreachPortal::OnChestOpened(ADLBreachChest* Chest, APawn* User, const FDLLootResult& Result)
{
	// An opened vault stays empty if the interior is torn down and rebuilt.
	if (Chest && Chest->VaultRoomIndex != INDEX_NONE)
	{
		OpenedVaultRooms.Add(Chest->VaultRoomIndex);
	}
}

#undef LOCTEXT_NAMESPACE
