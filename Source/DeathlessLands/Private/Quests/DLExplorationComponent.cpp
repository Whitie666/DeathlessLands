#include "Quests/DLExplorationComponent.h"
#include "Codex/DLCodexComponent.h"
#include "UI/Loading/DLLoadingSubsystem.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestHeroInterface.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLWaystone.h"
#include "Characters/DLHeroCharacter.h"
#include "Glitchless.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"   // playtest_8dec_b
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "WorldPartition/WorldPartitionRuntimeCell.h"
#include "WorldPartition/WorldPartitionStreamingSource.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLExplore, Log, All);

namespace
{
	constexpr int32 SnapshotChunkBytes = 8 * 1024;
}

UDLExplorationComponent::UDLExplorationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLExplorationComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLExplorationComponent, Discovered, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLExplorationComponent, Waystones, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLExplorationComponent, Achievements, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLExplorationComponent, RegionsCompleted, COND_OwnerOnly);
}

UDLExplorationComponent* UDLExplorationComponent::FindFor(const AActor* Actor)
{
	if (!Actor) return nullptr;
	if (const APlayerState* PS = Cast<APlayerState>(Actor)) return PS->FindComponentByClass<UDLExplorationComponent>();
	if (const APawn* Pawn = Cast<APawn>(Actor)) return Pawn->GetPlayerState() ? Pawn->GetPlayerState()->FindComponentByClass<UDLExplorationComponent>() : nullptr;
	if (const AController* C = Cast<AController>(Actor)) return C->PlayerState ? C->PlayerState->FindComponentByClass<UDLExplorationComponent>() : nullptr;
	return Actor->FindComponentByClass<UDLExplorationComponent>();
}

UDLExplorationComponent* UDLExplorationComponent::GetLocal(const UObject* WorldContext)
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(WorldContext, 0);
	return PC ? FindFor(PC) : nullptr;
}

const UDLQuestDatabase* UDLExplorationComponent::DB() const { return UDLQuestDatabase::Get(this); }

APawn* UDLExplorationComponent::GetHeroPawn() const
{
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	return PS ? PS->GetPawn() : nullptr;
}

void UDLExplorationComponent::BeginPlay()
{
	Super::BeginPlay();
	const UDLQuestDatabase* D = DB();
	const int32 N = D ? D->GetFogGridSize() : 512;
	if (FogBits.Num() != N * N) { FogBits.Init(false, N * N); RebuildCounters(); }

	if (GetOwner()->HasAuthority())
	{
		const float Interval = FMath::Max(0.1f, UDLQuestSettings::Get()->ExplorationTickSeconds);
		GetWorld()->GetTimerManager().SetTimer(TickTimer, this, &UDLExplorationComponent::ServerTick, Interval, true, Interval);
	}
}

void UDLExplorationComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(TickTimer);
		W->GetTimerManager().ClearTimer(ArrivalTimeout);
		W->GetTimerManager().ClearTimer(TextureTimer);
		W->GetTimerManager().ClearTimer(StreamingPoll);
	}
	FogTexture = nullptr;
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------
// Fog grid
// ---------------------------------------------------------------------------------------------

bool UDLExplorationComponent::SetCell(int32 Index)
{
	if (!FogBits.IsValidIndex(Index) || FogBits[Index]) return false;
	FogBits[Index] = true;
	if (const UDLQuestDatabase* D = DB())
	{
		const uint8 R = D->GetCellRegion(Index);
		if (R != 255)
		{
			++TotalRevealedLand;
			if (R < 250 && RegionRevealed.IsValidIndex(R)) ++RegionRevealed[R];
		}
	}
	return true;
}

void UDLExplorationComponent::RebuildCounters()
{
	const UDLQuestDatabase* D = DB();
	RegionRevealed.Init(0, D ? D->GetFogRegions().Num() : 0);
	TotalRevealedLand = 0;
	if (!D) return;
	for (TConstSetBitIterator<> It(FogBits); It; ++It)
	{
		const uint8 R = D->GetCellRegion(It.GetIndex());
		if (R == 255) continue;
		++TotalRevealedLand;
		if (R < 250 && RegionRevealed.IsValidIndex(R)) ++RegionRevealed[R];
	}
}

bool UDLExplorationComponent::IsRevealedAt(FVector WorldLocation) const
{
	const UDLQuestDatabase* D = DB();
	const int32 I = D ? D->WorldToCell(WorldLocation) : INDEX_NONE;
	return FogBits.IsValidIndex(I) && FogBits[I];
}

float UDLExplorationComponent::GetRegionUncovered(FName RegionId) const
{
	const UDLQuestDatabase* D = DB();
	if (!D) return 0.f;
	const int32 Idx = D->GetFogRegions().IndexOfByKey(RegionId);
	const int32 Land = D->GetRegionLandCells(Idx);
	return (Land > 0 && RegionRevealed.IsValidIndex(Idx)) ? FMath::Clamp((float)RegionRevealed[Idx] / Land, 0.f, 1.f) : 0.f;
}

float UDLExplorationComponent::GetWorldUncovered() const
{
	const UDLQuestDatabase* D = DB();
	const int32 Land = D ? D->GetTotalLandCells() : 0;
	return Land > 0 ? FMath::Clamp((float)TotalRevealedLand / Land, 0.f, 1.f) : 0.f;
}

void UDLExplorationComponent::RevealCircle(FVector Center, float Radius_m)
{
	const UDLQuestDatabase* D = DB();
	if (!D || !GetOwner()->HasAuthority()) return;
	const int32 N = D->GetFogGridSize();
	const float Cell = D->GetCellSize_cm();
	const float R = Radius_m * 100.f;
	const FIntPoint C = D->WorldToCellXY(Center);
	const int32 Span = FMath::CeilToInt32(R / Cell) + 1;
	TSet<uint8> Touched;

	for (int32 Y = FMath::Max(0, C.Y - Span); Y <= FMath::Min(N - 1, C.Y + Span); ++Y)
	{
		for (int32 X = FMath::Max(0, C.X - Span); X <= FMath::Min(N - 1, C.X + Span); ++X)
		{
			const FVector CellCenter = D->CellToWorld(X, Y);
			if (FVector::DistSquared2D(CellCenter, Center) > FMath::Square(R + Cell * 0.5f)) continue;
			const int32 Index = Y * N + X;
			if (SetCell(Index))
			{
				PendingCells.Add(Index);
				Touched.Add(D->GetCellRegion(Index));
			}
		}
	}
	for (uint8 Region : Touched) CheckRegionCompletion(Region);
}

void UDLExplorationComponent::CheckRegionCompletion(uint8 RegionIndex)
{
	const UDLQuestDatabase* D = DB();
	if (!D || RegionIndex >= 250 || !D->GetFogRegions().IsValidIndex(RegionIndex)) return;
	const FName RegionId = D->GetFogRegions()[RegionIndex];
	if (RegionsCompleted.Contains(RegionId)) return;
	if (GetRegionUncovered(RegionId) < UDLQuestSettings::Get()->RegionCompleteFraction) return;

	RegionsCompleted.Add(RegionId);
	Client_RegionUncovered(RegionId);
	FString Key = RegionId.ToString();
	Key.RemoveFromStart(TEXT("R_"));
	GrantAchievement(FName(*(TEXT("ACH_Region_") + Key)));   // ignored if the table has no row for it

	if (GetWorldUncovered() >= UDLQuestSettings::Get()->RegionCompleteFraction)
	{
		GrantAchievement(UDLQuestSettings::Get()->CartographerAchievement);
	}
}

void UDLExplorationComponent::FlushPendingCells()
{
	if (PendingCells.Num() == 0) return;
	Client_RevealCells(PendingCells);
	PendingCells.Reset();
}

void UDLExplorationComponent::Client_RevealCells_Implementation(const TArray<int32>& Cells)
{
	ApplyCellsClient(Cells);
}

void UDLExplorationComponent::ApplyCellsClient(const TArray<int32>& Cells)
{
	if (GetOwner()->HasAuthority()) { bFogTextureDirty = true; UpdateFogTexture(); OnFogUpdated.Broadcast(); return; }  // listen server: bits already set
	const UDLQuestDatabase* D = DB();
	const int32 N = D ? D->GetFogGridSize() : 512;
	if (FogBits.Num() != N * N) { FogBits.Init(false, N * N); RebuildCounters(); }
	for (int32 I : Cells) SetCell(I);
	bFogTextureDirty = true;
	UpdateFogTexture();
	OnFogUpdated.Broadcast();
}

void UDLExplorationComponent::Server_RequestFogSnapshot_Implementation()
{
	SendFogSnapshot();
}

void UDLExplorationComponent::SendFogSnapshot()
{
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	const APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
	if (!PC || PC->IsLocalController()) return;   // standalone / listen host shares the bits

	const int32 Bytes = (FogBits.Num() + 7) / 8;
	TArray<uint8> All;
	All.SetNumZeroed(Bytes);
	for (TConstSetBitIterator<> It(FogBits); It; ++It) All[It.GetIndex() >> 3] |= (1 << (It.GetIndex() & 7));
	for (int32 Off = 0; Off < Bytes; Off += SnapshotChunkBytes)
	{
		const int32 Len = FMath::Min(SnapshotChunkBytes, Bytes - Off);
		TArray<uint8> Chunk(All.GetData() + Off, Len);
		Client_FogSnapshot(Chunk, Off, Off + Len >= Bytes);
	}
}

void UDLExplorationComponent::Client_FogSnapshot_Implementation(const TArray<uint8>& Chunk, int32 ByteOffset, bool bLast)
{
	if (ByteOffset == 0) SnapshotBuffer.Reset();
	if (SnapshotBuffer.Num() < ByteOffset + Chunk.Num()) SnapshotBuffer.SetNumZeroed(ByteOffset + Chunk.Num());
	FMemory::Memcpy(SnapshotBuffer.GetData() + ByteOffset, Chunk.GetData(), Chunk.Num());
	if (!bLast) return;

	const UDLQuestDatabase* D = DB();
	const int32 N = D ? D->GetFogGridSize() : 512;
	FogBits.Init(false, N * N);
	for (int32 I = 0; I < FogBits.Num() && (I >> 3) < SnapshotBuffer.Num(); ++I)
	{
		if (SnapshotBuffer[I >> 3] & (1 << (I & 7))) FogBits[I] = true;
	}
	SnapshotBuffer.Empty();
	RebuildCounters();
	bFogTextureDirty = true;
	UpdateFogTexture();
	OnFogUpdated.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Fog texture (client)
// ---------------------------------------------------------------------------------------------

UTexture2D* UDLExplorationComponent::GetFogTexture()
{
	if (!FogTexture)
	{
		const UDLQuestDatabase* D = DB();
		const int32 N = D ? D->GetFogGridSize() : 512;
		FogTexture = UTexture2D::CreateTransient(N, N, PF_G8, TEXT("DL_FogOfWar"));
		if (FogTexture)
		{
			FogTexture->SRGB = false;
			FogTexture->Filter = TF_Bilinear;
			FogTexture->AddressX = TA_Clamp;
			FogTexture->AddressY = TA_Clamp;
			FogTexture->NeverStream = true;
			FogTexture->UpdateResource();
			bFogTextureDirty = true;
			LastTextureUpdate = 0.0;
			UpdateFogTexture();
		}
		// First map open on a remote client: make sure the full fog arrived (the join-time snapshot can race the PlayerState).
		if (!GetOwner()->HasAuthority()) Server_RequestFogSnapshot();
	}
	return FogTexture;
}

void UDLExplorationComponent::UpdateFogTexture()
{
	if (!FogTexture || !bFogTextureDirty) return;
	// At most twice a second: the fog only grows, nobody sees a 0.5 s delay.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastTextureUpdate < 0.5)
	{
		if (!GetWorld()->GetTimerManager().IsTimerActive(TextureTimer))
		{
			GetWorld()->GetTimerManager().SetTimer(TextureTimer, this, &UDLExplorationComponent::UpdateFogTexture, 0.5f, false);
		}
		return;
	}
	LastTextureUpdate = Now;
	bFogTextureDirty = false;

	const int32 N = FogTexture->GetSizeX();
	uint8* Pixels = (uint8*)FMemory::Malloc(N * N);
	FMemory::Memzero(Pixels, N * N);
	for (TConstSetBitIterator<> It(FogBits); It; ++It)
	{
		if (It.GetIndex() < N * N) Pixels[It.GetIndex()] = 255;
	}
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, N, N);
	FogTexture->UpdateTextureRegions(0, 1, Region, N, 1, Pixels,
		[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			FMemory::Free(SrcData);
			delete Regions;
		});
}

// ---------------------------------------------------------------------------------------------
// Server tick: reveal, discover, proximity objectives
// ---------------------------------------------------------------------------------------------

void UDLExplorationComponent::ServerTick()
{
	APawn* Pawn = GetHeroPawn();
	if (!Pawn) return;
	const FVector Loc = Pawn->GetActorLocation();
	RevealCircle(Loc, UDLQuestSettings::Get()->RevealRadius_m);
	CheckDiscoveries(Loc);
	CheckProximityObjectives(Pawn);
	FlushPendingCells();
}

void UDLExplorationComponent::CheckDiscoveries(const FVector& Loc)
{
	const UDLQuestDatabase* D = DB();
	if (!D) return;
	for (const FName& Id : D->GetAllLocationIds())
	{
		if (Discovered.Contains(Id)) continue;
		const FWorldLocationsRow* L = D->FindLocation(Id);
		if (!L || L->DiscoverRadius_m <= 0) continue;
		const FVector P(L->UE_X_cm, L->UE_Y_cm, L->UE_Z_cm);
		if (FVector::DistSquared2D(P, Loc) > FMath::Square(L->DiscoverRadius_m * 100.f)) continue;
		// Vistas and climb tops: you have to be up there.
		if (L->ClimbHeight_m > 0 && Loc.Z < P.Z + L->ClimbHeight_m * 100.f - 400.f) continue;
		DiscoverLocation(Id, false);
	}
}

void UDLExplorationComponent::DiscoverLocation(FName LocationId, bool bSilent)
{
	const UDLQuestDatabase* D = DB();
	const FWorldLocationsRow* L = D ? D->FindLocation(LocationId) : nullptr;
	if (!L || Discovered.Contains(LocationId)) return;
	Discovered.Add(LocationId);
	UDLCodexComponent::Report(GetOwner(), EDLCodexUnlock::Discover, LocationId.ToString());   // lore codex (R5 g8)

	APlayerState* PS = Cast<APlayerState>(GetOwner());
	const FVector P(L->UE_X_cm, L->UE_Y_cm, L->UE_Z_cm);
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	const bool bVista = L->Kind == TEXT("Vista") || L->ClimbHeight_m > 0;
	// playtest_8dec_b (Whitie 8 Dec "why is this uncovered on the map on its own"): discovering a place revealed a circle
	// of its whole DiscoverRadius_m (often 300-500 m) around the place's centre, so walking past the edge of a big landmark
	// opened a round patch far from where the hero went. Now only climbed vistas reveal their view; any other place is
	// revealed by walking (ServerTick), plus the silent start places (Hearthmere). dl.Fog.DiscoverReveal 1 = old rule.
	static IConsoleVariable* CVarDiscoverReveal = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.Fog.DiscoverReveal"), 0,
		TEXT("1 = discovering a place reveals a circle of its discover radius around it (old). 0 = only climbed vistas and start places reveal."));
	if (bVista)
	{
		RevealCircle(P, S->VistaRevealRadius_m);
	}
	else if (bSilent || (CVarDiscoverReveal && CVarDiscoverReveal->GetInt() != 0))
	{
		RevealCircle(P, FMath::Max<float>(S->RevealRadius_m, L->DiscoverRadius_m));
	}

	int64 XP = 0;
	if (!bSilent && L->DiscoverXPFrac > 0.f)
	{
		if (UObject* Hero = IDLQuestHeroInterface::FindImplementer(PS))
		{
			const int32 Level = IDLQuestHeroInterface::Execute_GetHeroLevel(Hero);
			XP = (int64)FMath::RoundToDouble(L->DiscoverXPFrac * (double)S->XPUnit);   // flat units (balance 4 Dec)
			(void)Level;
			IDLQuestHeroInterface::Execute_GrantXP(Hero, XP, LocationId);
		}
	}
	if (!bSilent)
	{
		if (!L->Achievement.IsNone()) GrantAchievement(L->Achievement);
		if (L->Region != TEXT("R_Hearthmere")) GrantAchievement(S->FirstStepsAchievement);
		Client_Discovered(LocationId, XP, L->Achievement);
		FGlitchless::Track(TEXT("location_discovered"), LocationId.ToString());
	}
	if (L->Kind == TEXT("Town") && S->bAttuneOnDiscover && !L->Waystone.IsNone())
	{
		AttuneWaystone(L->Waystone);
	}

	UDLQuestEvents::ReportEvent(PS, TEXT("Discover"), LocationId);
	UDLQuestEvents::ReportEvent(PS, TEXT("Reach"), LocationId);
	UE_LOG(LogDLExplore, Log, TEXT("%s discovered %s (+%lld XP)"), *GetNameSafe(PS), *LocationId.ToString(), XP);
}

void UDLExplorationComponent::Client_Discovered_Implementation(FName LocationId, int64 XP, FName AchievementId)
{
	const UDLQuestDatabase* D = DB();
	const FWorldLocationsRow* L = D ? D->FindLocation(LocationId) : nullptr;
	const FText PlaceName = L ? FText::FromString(L->LocationName) : FText::FromName(LocationId);
	OnLocationDiscovered.Broadcast(LocationId, PlaceName, XP, AchievementId);
	if (!OnLocationDiscovered.IsBound())
	{
		// No discovery toast widget: the hero log line the prototype discovery used to print.
		if (ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetHeroPawn()))
		{
			const FString Line = XP > 0 ? FString::Printf(TEXT("Discovered %s (+%lld XP)"), *PlaceName.ToString(), XP)
				: FString::Printf(TEXT("Discovered %s"), *PlaceName.ToString());
			Hero->AddLocalLog(Line, FLinearColor(1.f, 0.85f, 0.35f));
		}
	}
}

void UDLExplorationComponent::CheckProximityObjectives(APawn* Pawn)
{
	UDLQuestComponent* Quests = UDLQuestComponent::FindFor(GetOwner());
	const UDLQuestDatabase* D = DB();
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	if (!Quests || !D || !W) return;
	APlayerState* PS = Cast<APlayerState>(GetOwner());
	const FVector Loc = Pawn->GetActorLocation();

	struct FHit { FName Type; FName Target; };
	TArray<FHit> Hits;
	// WaitForNight / WaitForWeather / Collect are only evaluated by TryAutoComplete; nothing reports night, weather
	// or bag changes to quests, so re-check them from this server tick while such a step is current.
	bool bExploreNeedsTimeRecheck = false;
	bool bExploreScriptedBreachStep = false;
	for (const FDLQuestProgress& P : Quests->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = D->FindObjective(P.QuestId, P.Step);
		if (O && O->Type == TEXT("CloseBreach") && !O->Location.IsNone())
		{
			bExploreScriptedBreachStep = true;   // re-open a scripted Breach that expired (or after a relog)
			continue;
		}
		if (O && (O->Type == TEXT("WaitForNight") || O->Type == TEXT("WaitForWeather") || O->Type == TEXT("Collect")))
		{
			bExploreNeedsTimeRecheck = true;
			continue;
		}
		if (!O || !D->IsProximityObjective(O->Type)) continue;

		FVector At; float Radius = 0.f;
		if (!W->ResolveLocation(O->Target, At, Radius) && !W->ResolveLocation(O->Location, At, Radius)) continue;
		if (FVector::DistSquared2D(At, Loc) > FMath::Square(Radius)) continue;

		if (O->Type == TEXT("Climb"))
		{
			if (Loc.Z < At.Z - 300.f) continue;
		}
		else if (O->Type == TEXT("Glide"))
		{
			const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
			const FGameplayTag Gliding = DLQuestTags::Find(*UDLQuestSettings::Get()->GlidingTag.ToString());
			if (!ASC || !Gliding.IsValid() || !ASC->HasMatchingGameplayTag(Gliding)) continue;
		}
		else if (O->Type == TEXT("Dive"))
		{
			const ACharacter* Ch = Cast<ACharacter>(Pawn);
			if (!Ch || !DLMoveIsSwimming(Ch->GetCharacterMovement())) continue;   // engine or prototype (custom) swim
		}
		else if (O->Type == TEXT("Land"))
		{
			const ACharacter* Ch = Cast<ACharacter>(Pawn);
			if (Ch && Ch->GetCharacterMovement() && Ch->GetCharacterMovement()->IsFalling()) continue;
		}
		else if (FMath::Abs(At.Z - Loc.Z) > FMath::Max(Radius, 1500.f))
		{
			continue;   // Reach on a cliff top vs the cave below
		}
		Hits.Add({ O->Type, O->Target });
	}
	for (const FHit& H : Hits) UDLQuestEvents::ReportEvent(PS, H.Type, H.Target);
	if (bExploreNeedsTimeRecheck)
	{
		Quests->RecheckObjectives();
	}
	if (bExploreScriptedBreachStep)
	{
		Quests->EnsureScriptedBreaches();
	}
	Quests->TurnInWhereGiverMissing(Loc);
}

// ---------------------------------------------------------------------------------------------
// Waystones and achievements
// ---------------------------------------------------------------------------------------------

void UDLExplorationComponent::AttuneWaystone(FName WaystoneId)
{
	const UDLQuestDatabase* D = DB();
	if (!D || !D->FindWaystone(WaystoneId) || Waystones.Contains(WaystoneId)) return;
	Waystones.Add(WaystoneId);
	OnRep_Waystones();

	APlayerState* PS = Cast<APlayerState>(GetOwner());
	UDLQuestEvents::ReportEvent(PS, TEXT("Attune"), WaystoneId);

	bool bAll = true;
	for (const FName& Id : D->GetAllWaystoneIds()) { if (!Waystones.Contains(Id)) { bAll = false; break; } }
	if (bAll) GrantAchievement(UDLQuestSettings::Get()->AllTownsAchievement);
}

void UDLExplorationComponent::OnRep_Waystones()
{
	OnWaystoneAttuned.Broadcast(Waystones.Num() ? Waystones.Last() : NAME_None);
}

void UDLExplorationComponent::GrantAchievement(FName AchievementId)
{
	const UDLQuestDatabase* D = DB();
	const FDLAchievementRow* Row = D ? D->FindAchievement(AchievementId) : nullptr;
	if (!Row || Achievements.Contains(AchievementId)) return;
	Achievements.Add(AchievementId);

	APlayerState* PS = Cast<APlayerState>(GetOwner());
	if (UObject* Hero = IDLQuestHeroInterface::FindImplementer(PS))
	{
		IDLQuestHeroInterface::Execute_GrantAchievementReward(Hero, AchievementId, Row->Reward);
	}
	OnAchievementUnlockedServer.Broadcast(PS, AchievementId);
	Client_Achievement(AchievementId);
}

void UDLExplorationComponent::Client_Achievement_Implementation(FName AchievementId)
{
	const UDLQuestDatabase* D = DB();
	if (const FDLAchievementRow* Row = D ? D->FindAchievement(AchievementId) : nullptr)
	{
		OnAchievementUnlocked.Broadcast(AchievementId, *Row);
	}
}

void UDLExplorationComponent::Client_RegionUncovered_Implementation(FName RegionId)
{
	OnRegionUncovered.Broadcast(RegionId);
}

// ---------------------------------------------------------------------------------------------
// New hero, reset, save
// ---------------------------------------------------------------------------------------------

void UDLExplorationComponent::InitNewHero()
{
	const UDLQuestDatabase* D = DB();
	if (!D) return;
	for (const FName& Id : UDLQuestSettings::Get()->StartRevealedLocations) DiscoverLocation(Id, /*bSilent*/ true);
	for (const FName& Id : D->GetAllWaystoneIds())
	{
		const FDLWaystoneRow* W = D->FindWaystone(Id);
		if (W && W->bStartAttuned && !Waystones.Contains(Id)) { Waystones.Add(Id); }
	}
	OnRep_Waystones();
	FlushPendingCells();
}

void UDLExplorationComponent::ResetAll()
{
	const UDLQuestDatabase* D = DB();
	const int32 N = D ? D->GetFogGridSize() : 512;
	FogBits.Init(false, N * N);
	RebuildCounters();
	Discovered.Reset();
	Waystones.Reset();
	Achievements.Reset();
	RegionsCompleted.Reset();
	PendingCells.Reset();
	PendingReturn = NAME_None;
	SendFogSnapshot();
}

void UDLExplorationComponent::AdminRevealAll()
{
	for (int32 I = 0; I < FogBits.Num(); ++I) SetCell(I);
	SendFogSnapshot();
	bFogTextureDirty = true;
	UpdateFogTexture();
	OnFogUpdated.Broadcast();
}

FDLExplorationSaveData UDLExplorationComponent::ExportSave() const
{
	FDLExplorationSaveData S;
	const UDLQuestDatabase* D = DB();
	S.GridSize = D ? D->GetFogGridSize() : 512;
	S.FogBits.SetNumZeroed((FogBits.Num() + 7) / 8);
	for (TConstSetBitIterator<> It(FogBits); It; ++It) S.FogBits[It.GetIndex() >> 3] |= (1 << (It.GetIndex() & 7));
	S.Discovered = Discovered;
	S.Waystones = Waystones;
	S.Achievements = Achievements;
	S.RegionsCompleted = RegionsCompleted;
	return S;
}

void UDLExplorationComponent::ImportSave(const FDLExplorationSaveData& Data)
{
	const UDLQuestDatabase* D = DB();
	const int32 N = D ? D->GetFogGridSize() : 512;
	FogBits.Init(false, N * N);
	if (Data.GridSize == N)
	{
		for (int32 I = 0; I < FogBits.Num() && (I >> 3) < Data.FogBits.Num(); ++I)
		{
			if (Data.FogBits[I >> 3] & (1 << (I & 7))) FogBits[I] = true;
		}
	}
	else
	{
		UE_LOG(LogDLExplore, Warning, TEXT("Fog save grid %d != %d: fog reset, discoveries kept."), Data.GridSize, N);
	}
	RebuildCounters();
	Discovered = Data.Discovered;
	Waystones = Data.Waystones;
	Achievements = Data.Achievements;
	RegionsCompleted = Data.RegionsCompleted;
	// Re-reveal around known places (also covers a grid size change).
	if (Data.GridSize != N) for (const FName& Id : Discovered) if (const FWorldLocationsRow* L = D ? D->FindLocation(Id) : nullptr)
	{
		RevealCircle(FVector(L->UE_X_cm, L->UE_Y_cm, L->UE_Z_cm), FMath::Max<float>(UDLQuestSettings::Get()->RevealRadius_m, L->DiscoverRadius_m));
	}
	PendingCells.Reset();
	OnRep_Waystones();
	SendFogSnapshot();
}

// ---------------------------------------------------------------------------------------------
// Return Spell (server side + arrival)
// ---------------------------------------------------------------------------------------------

float UDLExplorationComponent::GetReturnCooldownSeconds() const
{
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	return S->ReturnCooldownSeconds * (Achievements.Contains(S->AllTownsAchievement) ? S->AllTownsCooldownMult : 1.f);
}

void UDLExplorationComponent::Server_RequestReturn_Implementation(FName WaystoneId)
{
	if (!Waystones.Contains(WaystoneId) || !ArrivingWaystone.IsNone()) return;
	APawn* Pawn = GetHeroPawn();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
	if (!ASC) return;
	PendingReturn = WaystoneId;
	if (!ASC->TryActivateAbilitiesByTag(FGameplayTagContainer(DLQuestTags::Ability_ReturnSpell)))
	{
		PendingReturn = NAME_None;   // on cooldown, blocked (in combat, channeling) or not learned yet
	}
}

FName UDLExplorationComponent::ConsumePendingReturn()
{
	FName W = PendingReturn;
	PendingReturn = NAME_None;
	// R5: cast without a picked town (ability started directly, no picker): the nearest attuned Waystone.
	const APawn* ReturnPawn = W.IsNone() ? GetHeroPawn() : nullptr;
	const UDLQuestDatabase* ReturnDB = ReturnPawn ? DB() : nullptr;
	float ReturnBestSq = TNumericLimits<float>::Max();
	for (const FName& Id : ReturnDB ? Waystones : TArray<FName>())
	{
		if (const FDLWaystoneRow* Row = ReturnDB->FindWaystone(Id))
		{
			const float D = FVector::DistSquared2D(Row->GetLocation(), ReturnPawn->GetActorLocation());
			if (D < ReturnBestSq) { ReturnBestSq = D; W = Id; }
		}
	}
	return W;
}

bool UDLExplorationComponent::PerformReturn(FName WaystoneId)
{
	const UDLQuestDatabase* D = DB();
	const FDLWaystoneRow* Row = D ? D->FindWaystone(WaystoneId) : nullptr;
	APawn* Pawn = GetHeroPawn();
	if (!Row || !Pawn || !Waystones.Contains(WaystoneId)) return false;

	FVector Dest = Row->GetLocation() + FVector(300.f, 0.f, 120.f);
	FRotator Rot = Pawn->GetActorRotation();
	if (const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this))
	{
		if (const ADLWaystone* Stone = W->FindWaystone(WaystoneId))
		{
			const FTransform T = Stone->GetReturnTransform();
			Dest = T.GetLocation();
			Rot = T.Rotator();
		}
	}
	if (!Pawn->TeleportTo(Dest, Rot))
	{
		Pawn->SetActorLocation(Dest, false, nullptr, ETeleportType::TeleportPhysics);
	}

	// Hold the hero until their client has the town loaded (no falling through unstreamed ground).
	if (ACharacter* Ch = Cast<ACharacter>(Pawn))
	{
		Ch->GetCharacterMovement()->DisableMovement();
	}
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn))
	{
		ASC->AddLooseGameplayTag(DLQuestTags::State_Returning);
	}
	ArrivingWaystone = WaystoneId;
	GetWorld()->GetTimerManager().SetTimer(ArrivalTimeout, this, &UDLExplorationComponent::FinishArrival,
		UDLQuestSettings::Get()->ArrivalStreamingTimeout + 2.f, false);
	Client_BeginArrival(WaystoneId, Dest);

	UDLQuestEvents::ReportEvent(Cast<APlayerState>(GetOwner()), TEXT("CastReturn"), Row->TownId);
	return true;
}

void UDLExplorationComponent::Server_ArrivalReady_Implementation()
{
	FinishArrival();
}

void UDLExplorationComponent::FinishArrival()
{
	if (ArrivingWaystone.IsNone()) return;
	ArrivingWaystone = NAME_None;
	GetWorld()->GetTimerManager().ClearTimer(ArrivalTimeout);
	APawn* Pawn = GetHeroPawn();
	if (ACharacter* Ch = Cast<ACharacter>(Pawn))
	{
		Ch->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	}
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn))
	{
		ASC->RemoveLooseGameplayTag(DLQuestTags::State_Returning);
	}
}

void UDLExplorationComponent::Client_BeginArrival_Implementation(FName WaystoneId, FVector_NetQuantize Location)
{
	ArrivalLocation = Location;
	ArrivalStart = GetWorld()->GetTimeSeconds();
	OnReturnArrival.Broadcast(WaystoneId, false);
	if (UDLLoadingSubsystem* LS = UDLLoadingSubsystem::Get(this)) { LS->BeginSoftWait(Location); }   // R5 g8: region loading overlay
	GetWorld()->GetTimerManager().SetTimer(StreamingPoll, this, &UDLExplorationComponent::ClientPollStreaming, 0.25f, true, 0.25f);
}

void UDLExplorationComponent::ClientPollStreaming()
{
	bool bReady = true;
	if (const UWorldPartitionSubsystem* WP = GetWorld()->GetSubsystem<UWorldPartitionSubsystem>())
	{
		// 5.8: if this struct moved, the fallback below (timeout) still releases the hero.
		FWorldPartitionStreamingQuerySource Source(ArrivalLocation);
		Source.bSpatialQuery = true;
		Source.bUseGridLoadingRange = false;
		Source.Radius = 6000.f;
		Source.bDataLayersOnly = false;
		bReady = WP->IsStreamingCompleted(EWorldPartitionRuntimeCellState::Activated, { Source }, /*bExactState*/ false);
	}
	const bool bTimedOut = GetWorld()->GetTimeSeconds() - ArrivalStart > UDLQuestSettings::Get()->ArrivalStreamingTimeout;
	if (bReady || bTimedOut)
	{
		GetWorld()->GetTimerManager().ClearTimer(StreamingPoll);
		Server_ArrivalReady();
		OnReturnArrival.Broadcast(NAME_None, true);
		if (UDLLoadingSubsystem* LS = UDLLoadingSubsystem::Get(this)) { LS->EndSoftWait(); }   // R5 g8
	}
}
