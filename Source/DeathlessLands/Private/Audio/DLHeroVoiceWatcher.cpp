#include "Audio/DLHeroVoiceWatcher.h"
#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "Audio/DLAudioUserSettings.h"
#include "Characters/DLCharacterBase.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarDLHeroVoiceWatcher(
	TEXT("dl.Audio.HeroVoiceWatcher"), 1,
	TEXT("1 = hero hurt / downed / death / fall / drown voices from the replicated hero state (g3, R5). 0 = off (anim notifies only)."));

namespace DLHeroVoiceWatcherLocal
{
	constexpr float PollInterval = 0.1f;
	constexpr float HurtChance = 0.35f;
	constexpr float HurtHeavyFraction = 0.2f;	// one drop of 20 % of max life or more = heavy
	constexpr double HurtCooldown = 1.5;
	constexpr double DrownInterval = 3.0;
	constexpr float FallScreamSpeed = 1800.f;	// cm/s downwards

	FName VoiceSetOf(const ADLCharacterBase* Hero)
	{
		FName Set = TEXT("Female");
		if (Hero && Hero->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
		{
			Set = IDLAudioActorInterface::Execute_GetHeroVoiceSet(Hero);
		}
		// The local player's own choice wins for their hero ("None" = silent).
		if (Hero && Hero->IsLocallyControlled())
		{
			const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
			if (U && U->DefaultHeroVoice == TEXT("None"))
			{
				return TEXT("None");
			}
		}
		return Set;
	}
}

bool UDLHeroVoiceWatcher::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->GetNetMode() != NM_DedicatedServer && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

bool UDLHeroVoiceWatcher::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UDLHeroVoiceWatcher::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLHeroVoiceWatcher, STATGROUP_Tickables);
}

void UDLHeroVoiceWatcher::Tick(float DeltaTime)
{
	using namespace DLHeroVoiceWatcherLocal;
	Accumulator += DeltaTime;
	if (Accumulator < PollInterval || CVarDLHeroVoiceWatcher.GetValueOnGameThread() == 0)
	{
		return;
	}
	Accumulator = 0.f;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (TActorIterator<ADLCharacterBase> It(World); It; ++It)
	{
		ADLCharacterBase* Hero = *It;
		if (Hero && Hero->IsHero())
		{
			TickHero(Hero, States.FindOrAdd(Hero), Now);
		}
	}
	for (auto It = States.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UDLHeroVoiceWatcher::TickHero(ADLCharacterBase* Hero, FHeroVoiceState& State, double Now)
{
	using namespace DLHeroVoiceWatcherLocal;
	const float Health = Hero->GetHealth();
	const float MaxHealth = FMath::Max(1.f, Hero->GetMaxHealth());
	const bool bDead = Hero->IsDead();
	const bool bDowned = !bDead && Hero->IsDowned();

	if (State.LastHealth < 0.f)
	{
		// First sight (spawn, relevancy): remember, say nothing.
		State.LastHealth = Health;
		State.bDead = bDead;
		State.bDowned = bDowned;
		return;
	}

	// Death / downed / revived.
	if (bDead && !State.bDead)
	{
		Play(Hero, EDLHeroVoice::Death);
	}
	else if (bDowned && !State.bDowned)
	{
		Play(Hero, EDLHeroVoice::Downed);
	}
	else if (!bDowned && State.bDowned && !bDead)
	{
		Play(Hero, EDLHeroVoice::Revived);
	}
	// Hurt: a health drop while still standing.
	else if (!bDead && !bDowned && Health < State.LastHealth - 0.5f && Now - State.LastHurtTime >= HurtCooldown)
	{
		const float Drop = State.LastHealth - Health;
		const bool bHeavy = Drop >= MaxHealth * HurtHeavyFraction;
		if (bHeavy || FMath::FRand() < HurtChance)
		{
			State.LastHurtTime = Now;
			Play(Hero, bHeavy ? EDLHeroVoice::HurtHeavy : EDLHeroVoice::Hurt);
		}
	}
	State.LastHealth = Health;
	State.bDead = bDead;
	State.bDowned = bDowned;
	if (bDead)
	{
		return;
	}

	// Long fall: one scream per fall.
	if (const UDLCharacterMovementComponent* Move = Hero->GetDLMovement())
	{
		if (Move->IsFalling() && Move->Velocity.Z < -FallScreamSpeed)
		{
			if (!State.bScreamed)
			{
				State.bScreamed = true;
				Play(Hero, EDLHeroVoice::FallScream);
			}
		}
		else if (!Move->IsFalling())
		{
			State.bScreamed = false;
		}

		// Under water: drowning when out of breath, a gasp when surfacing after a long dive.
		const bool bUnder = Move->IsSwimmingDL() && Move->IsUnderwater();
		if (bUnder)
		{
			State.MinBreathUnderwater = FMath::Min(State.MinBreathUnderwater, Move->GetBreathAlpha());
			if (Move->GetBreathAlpha() <= 0.f && Now - State.LastDrownTime >= DrownInterval)
			{
				State.LastDrownTime = Now;
				Play(Hero, EDLHeroVoice::Drown);
			}
		}
		else if (State.bWasUnderwater)
		{
			if (State.MinBreathUnderwater < 0.35f)
			{
				Play(Hero, EDLHeroVoice::GaspSurface);
			}
			State.MinBreathUnderwater = 1.f;
		}
		State.bWasUnderwater = bUnder;
	}
}

void UDLHeroVoiceWatcher::Play(ADLCharacterBase* Hero, EDLHeroVoice Event) const
{
	const FName Set = DLHeroVoiceWatcherLocal::VoiceSetOf(Hero);
	if (Set != TEXT("None"))
	{
		UDLSoundLibrary::PlayHeroVoice(Hero, Set, Event);
	}
}
