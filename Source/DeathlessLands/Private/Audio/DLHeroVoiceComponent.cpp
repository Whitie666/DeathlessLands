#include "Audio/DLHeroVoiceComponent.h"
#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioUserSettings.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "Abilities/DLAttributeSet.h"
#include "Characters/DLCharacterBase.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

namespace DLHeroVoiceComponentPrivate
{
	static TAutoConsoleVariable<int32> CVarHeroVoiceBarks(
		TEXT("dl.Audio.HeroVoiceBarks"), 1,
		TEXT("1 = hero hurt/downed/death/fall/drown barks from UDLHeroVoiceComponent, 0 = off."));
}

UDLHeroVoiceComponent::UDLHeroVoiceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(false);
}

void UDLHeroVoiceComponent::BeginPlay()
{
	Super::BeginPlay();
	const UWorld* W = GetWorld();
	if (!W || W->GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
	}
}

FName UDLHeroVoiceComponent::ResolveVoiceSet() const
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
	{
		const FName Set = IDLAudioActorInterface::Execute_GetHeroVoiceSet(Owner);
		if (!Set.IsNone()) { return Set; }
	}
	const UDLAudioUserSettings* S = UDLAudioUserSettings::GetAudioUserSettings();
	return S ? S->DefaultHeroVoice : FName(TEXT("Female"));
}

void UDLHeroVoiceComponent::Bark(EDLHeroVoice Event)
{
	const FName Set = ResolveVoiceSet();
	if (Set.IsNone() || Set == FName(TEXT("None"))) { return; }
	UDLSoundLibrary::PlayHeroVoice(GetOwner(), Set, Event);
}

void UDLHeroVoiceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	using namespace DLHeroVoiceComponentPrivate;

	ADLCharacterBase* Char = Cast<ADLCharacterBase>(GetOwner());
	const UWorld* W = GetWorld();
	if (!Char || !W) { return; }
	const float Now = W->GetTimeSeconds();
	const bool bEnabled = CVarHeroVoiceBarks.GetValueOnGameThread() != 0;

	// Death / downed: rising edges.
	const bool bDead = Char->IsDead();
	const bool bDowned = !bDead && Char->IsDowned();
	if (bEnabled && bDead && !bWasDead) { Bark(EDLHeroVoice::Death); }
	else if (bEnabled && bDowned && !bWasDowned) { Bark(EDLHeroVoice::Downed); }

	// Hurt: health drop between polls (heals and respawns just reset the baseline).
	float Health = -1.f;
	float MaxLife = 0.f;
	if (const UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent())
	{
		bool bFound = false;
		Health = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetHealthAttribute(), bFound);
		if (!bFound) { Health = -1.f; }
		MaxLife = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetLifeAttribute(), bFound);
	}
	if (bEnabled && !bDead && !bDowned && Health >= 0.f && PrevHealth >= 0.f && MaxLife > 0.f && Health < PrevHealth)
	{
		const float Frac = (PrevHealth - Health) / MaxLife;
		if (Frac > HurtThreshold && Now - LastHurtTime >= HurtCooldown)
		{
			LastHurtTime = Now;
			Bark(Frac > HeavyHurtThreshold ? EDLHeroVoice::HurtHeavy : EDLHeroVoice::Hurt);
		}
	}
	PrevHealth = Health;

	// Fall scream, drowning, surfacing gasp.
	if (const UDLCharacterMovementComponent* Move = Char->GetDLMovement())
	{
		if (Move->IsFalling())
		{
			if (bEnabled && !bScreamedThisFall && !bDead && Move->Velocity.Z < -FallScreamSpeed)
			{
				bScreamedThisFall = true;
				Bark(EDLHeroVoice::FallScream);
			}
		}
		else
		{
			bScreamedThisFall = false;
		}

		const bool bUnder = Move->IsUnderwater();
		const float Breath = Move->GetBreathAlpha();
		if (bUnder)
		{
			MinBreathWhileUnder = FMath::Min(MinBreathWhileUnder, Breath);
			if (bEnabled && !bDead && Breath <= 0.f && Now - LastDrownTime >= DrownInterval)
			{
				LastDrownTime = Now;
				Bark(EDLHeroVoice::Drown);
			}
		}
		else if (bWasUnderwater)
		{
			if (bEnabled && !bDead && MinBreathWhileUnder < GaspBreathAlpha) { Bark(EDLHeroVoice::GaspSurface); }
			MinBreathWhileUnder = 1.f;
		}
		bWasUnderwater = bUnder;
	}

	bWasDead = bDead;
	bWasDowned = bDowned;
}
