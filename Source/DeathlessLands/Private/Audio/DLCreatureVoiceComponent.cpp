#include "Audio/DLCreatureVoiceComponent.h"
#include "Audio/DLAudioSubsystem.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyAITypes.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLEnemyCharacter.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

UDLCreatureVoiceComponent::UDLCreatureVoiceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UDLCreatureVoiceComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) { return; }
	Brain = GetOwner()->FindComponentByClass<UDLEnemyBrainComponent>();
	if (Brain) { Brain->OnAIStateChanged.AddDynamic(this, &UDLCreatureVoiceComponent::OnBrainStateChanged); }
	GetWorld()->GetTimerManager().SetTimer(IdleTimer, this, &UDLCreatureVoiceComponent::IdleTick,
		FMath::FRandRange(IdleIntervalMin, IdleIntervalMax), /*bLoop*/ false);
}

void UDLCreatureVoiceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(IdleTimer); }
	if (Brain) { Brain->OnAIStateChanged.RemoveDynamic(this, &UDLCreatureVoiceComponent::OnBrainStateChanged); }
	Super::EndPlay(Reason);
}

FName UDLCreatureVoiceComponent::ResolveVoiceSet() const
{
	if (!VoiceSet.IsNone()) { return VoiceSet; }
	// Archetype is filled on the server; on clients fall back to the replicated family tag (Enemy.Beast ...).
	if (Brain && !Brain->GetArchetype().Family.IsEmpty()) { return FName(*Brain->GetArchetype().Family); }
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
	{
		FGameplayTagContainer Owned;
		ASC->GetOwnedGameplayTags(Owned);
		for (const FGameplayTag& T : Owned)
		{
			FString S = T.ToString();
			if (S.RemoveFromStart(TEXT("Enemy.")) && !S.Contains(TEXT(".")) && S != TEXT("Boss") && S != TEXT("Prefix")) { return FName(*S); }
		}
	}
	return TEXT("Generic");
}

void UDLCreatureVoiceComponent::PlayVoice(EDLCreatureVoice Event)
{
	UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(this);
	if (!Audio) { return; }
	// One voice at a time per creature (except death, which always plays).
	const double Now = GetWorld()->GetTimeSeconds();
	if (Event != EDLCreatureVoice::Death && Now - LastVoiceTime < 0.6) { return; }
	LastVoiceTime = Now;

	const FString EventName = StaticEnum<EDLCreatureVoice>()->GetNameStringByValue(static_cast<int64>(Event));
	FName Slot(*FString::Printf(TEXT("Creature.%s.%s"), *ResolveVoiceSet().ToString(), *EventName));
	if (!Audio->HasSlot(Slot)) { Slot = FName(*FString::Printf(TEXT("Creature.Generic.%s"), *EventName)); }

	float Vol = 1.f, Pitch = 1.f;
	const FDLSoundSlotRow* Row = nullptr;
	if (USoundBase* Sound = Audio->PickSound(Slot, Vol, Pitch, &Row))
	{
		// Attached so the voice moves with the monster; pitch scaled for big named monsters.
		UAudioComponent* AC = UGameplayStatics::SpawnSoundAttached(Sound, GetOwner()->GetRootComponent(), NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, Vol, Pitch * PitchScale, 0.f, Audio->GetAttenuation(Row->Attenuation),
			Audio->GetConcurrency(Row->Concurrency), true);
		if (AC) { AC->SoundClassOverride = Audio->GetBusClass(EDLAudioBus::Creature); }
	}
}

void UDLCreatureVoiceComponent::OnBrainStateChanged(UDLEnemyBrainComponent* InBrain, EDLEnemyAIState OldState, EDLEnemyAIState NewState)
{
	switch (NewState)
	{
	case EDLEnemyAIState::Alert:  PlayVoice(EDLCreatureVoice::Alert); break;
	case EDLEnemyAIState::Combat: if (OldState != EDLEnemyAIState::Alert) { PlayVoice(EDLCreatureVoice::Aggro); } break;
	case EDLEnemyAIState::Evading: PlayVoice(EDLCreatureVoice::Flee); break;
	case EDLEnemyAIState::Dead:   PlayVoice(EDLCreatureVoice::Death); break;
	default: break;
	}
}

void UDLCreatureVoiceComponent::IdleTick()
{
	// Dead creatures stay quiet and stop rescheduling (prototype enemies have no brain to report Dead).
	if (const ADLCharacterBase* OwnerChar = Cast<ADLCharacterBase>(GetOwner()); OwnerChar && OwnerChar->IsDead())
	{
		return;
	}
	// No brain (prototype enemy): idle while it is not chasing anyone.
	const ADLEnemyCharacter* ProtoEnemy = Cast<ADLEnemyCharacter>(GetOwner());
	const bool bIdle = Brain ? Brain->GetAIState() == EDLEnemyAIState::Idle : !(ProtoEnemy && ProtoEnemy->IsAggroed());
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (bIdle && PC && PC->PlayerCameraManager &&
		FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetOwner()->GetActorLocation()) < IdleRange * IdleRange)
	{
		PlayVoice(EDLCreatureVoice::Idle);
	}
	if (!Brain || Brain->GetAIState() != EDLEnemyAIState::Dead)
	{
		GetWorld()->GetTimerManager().SetTimer(IdleTimer, this, &UDLCreatureVoiceComponent::IdleTick,
			FMath::FRandRange(IdleIntervalMin, IdleIntervalMax), false);
	}
}
