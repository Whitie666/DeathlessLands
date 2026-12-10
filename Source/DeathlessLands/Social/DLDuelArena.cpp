#include "Social/DLDuelArena.h"
#include "Social/DLSocialSettings.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

namespace DLSocialArenaPrivate
{
	float ArenaServerNow(const UWorld* W)
	{
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? float(GS->GetServerWorldTimeSeconds()) : (W ? W->GetTimeSeconds() : 0.f);
	}
}

ADLDuelArena::ADLDuelArena()
{
	bReplicates = true;
	bAlwaysRelevant = false;
	SetReplicateMovement(false);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetNetCullDistanceSquared(FMath::Square(8000.f)); // AnnounceRange_m default (80 m); the subsystem sets the real value
	SetNetUpdateFrequency(10.f);
}

void ADLDuelArena::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLDuelArena, DuelId);
	DOREPLIFETIME(ADLDuelArena, DuelistA);
	DOREPLIFETIME(ADLDuelArena, DuelistB);
	DOREPLIFETIME(ADLDuelArena, RadiusCm);
	DOREPLIFETIME(ADLDuelArena, CountdownEndsAt);
	DOREPLIFETIME(ADLDuelArena, FightEndsAt);
	DOREPLIFETIME(ADLDuelArena, Phase);
	DOREPLIFETIME(ADLDuelArena, Result);
}

void ADLDuelArena::InitArena(int32 InDuelId, APlayerState* InA, APlayerState* InB, float InRadiusCm, float CountdownEndsServerTime, float FightEndsServerTime)
{
	SetNetCullDistanceSquared(FMath::Square(FMath::Max(UDLSocialSettings::Get()->AnnounceRange_m * 100.f, InRadiusCm * 1.5f)));
	DuelId = InDuelId;
	DuelistA = InA;
	DuelistB = InB;
	RadiusCm = InRadiusCm;
	CountdownEndsAt = CountdownEndsServerTime;
	FightEndsAt = FightEndsServerTime;
	SetPhase(EDLDuelPhase::Countdown);
}

void ADLDuelArena::SetPhase(EDLDuelPhase NewPhase)
{
	Phase = NewPhase;
	if (NewPhase == EDLDuelPhase::Fighting)
	{
		// Recompute the end from the real start so a slow countdown never steals fight time.
		FightEndsAt = DLSocialArenaPrivate::ArenaServerNow(GetWorld()) + UDLSocialSettings::Get()->MaxDuelSeconds;
	}
	OnRep_Phase(); // server / listen host
}

void ADLDuelArena::SetResult(const FDLDuelResult& InResult)
{
	Result = InResult;
	Phase = EDLDuelPhase::Ended;
	OnRep_Phase();
	OnRep_Result();
}

void ADLDuelArena::OnRep_Phase() { BP_OnPhaseChanged(Phase); }
void ADLDuelArena::OnRep_Result() { if (Phase == EDLDuelPhase::Ended) { BP_OnResult(Result); } }

int32 ADLDuelArena::GetCountdownNumber() const
{
	if (Phase != EDLDuelPhase::Countdown) { return 0; }
	return FMath::Max(1, FMath::CeilToInt(CountdownEndsAt - DLSocialArenaPrivate::ArenaServerNow(GetWorld())));
}

float ADLDuelArena::GetSecondsLeft() const
{
	if (Phase != EDLDuelPhase::Fighting) { return 0.f; }
	return FMath::Max(0.f, FightEndsAt - DLSocialArenaPrivate::ArenaServerNow(GetWorld()));
}

void ADLDuelArena::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
#if ENABLE_DRAW_DEBUG
	if (bDebugDrawRing && GetNetMode() != NM_DedicatedServer && Phase != EDLDuelPhase::Ended)
	{
		const FColor C = Phase == EDLDuelPhase::Countdown ? FColor(232, 199, 122) : FColor(200, 40, 60);
		DrawDebugCircle(GetWorld(), GetActorLocation() + FVector(0, 0, 20), RadiusCm, 96, C, false, -1.f, 0, 6.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
	}
#endif
}
