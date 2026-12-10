#include "Audio/DLAudioAnimNotifies.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLFootstepComponent.h"
#include "Audio/DLCreatureVoiceComponent.h"
#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioUserSettings.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"

namespace DLAudioPrivate
{
	bool AudioNotifyShouldRun(const USkeletalMeshComponent* Mesh)
	{
		return Mesh && Mesh->GetWorld() && Mesh->GetWorld()->GetNetMode() != NM_DedicatedServer && Mesh->GetOwner();
	}

	FName AudioVoiceSetOf(const AActor* Actor)
	{
		// Settings > Audio > Hero voice "None" silences your own hero's notify voices too.
		if (const APawn* VoicePawn = Cast<APawn>(Actor))
		{
			if (VoicePawn->IsLocallyControlled())
			{
				const UDLAudioUserSettings* VoiceUser = UDLAudioUserSettings::GetAudioUserSettings();
				if (VoiceUser && VoiceUser->DefaultHeroVoice == TEXT("None"))
				{
					return VoiceUser->DefaultHeroVoice;
				}
			}
		}
		if (Actor && Actor->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
		{
			return IDLAudioActorInterface::Execute_GetHeroVoiceSet(Actor);
		}
		const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
		return U ? U->DefaultHeroVoice : FName(TEXT("Female"));
	}

	FName AudioWeaponTypeOf(const AActor* Actor)
	{
		if (Actor && Actor->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
		{
			return IDLAudioActorInterface::Execute_GetMainWeaponType(Actor);
		}
		return NAME_None;
	}
}
using namespace DLAudioPrivate;

// ---- Footstep
void UDLAnimNotify_Footstep::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (!AudioNotifyShouldRun(MeshComp)) { return; }
	if (UDLFootstepComponent* F = MeshComp->GetOwner()->FindComponentByClass<UDLFootstepComponent>())
	{
		F->OnFootContact(FootBone, Kind, VolumeMult);
	}
}

FString UDLAnimNotify_Footstep::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Step %s %s"), *FootBone.ToString(), *StaticEnum<EDLFootstepKind>()->GetNameStringByValue(static_cast<int64>(Kind)));
}

// ---- Sound slot
void UDLAnimNotify_SoundSlot::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (!AudioNotifyShouldRun(MeshComp) || Slot.IsNone()) { return; }
	UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(MeshComp);
	if (!Audio) { return; }

	FString SlotStr = Slot.ToString();
	if (SlotStr.Contains(TEXT("{Weapon}")))
	{
		SlotStr.ReplaceInline(TEXT("{Weapon}"), *UDLSoundLibrary::GetWeaponFamily(MeshComp, AudioWeaponTypeOf(MeshComp->GetOwner())).ToString());
	}
	const FName Final(*SlotStr);
	if (bFollow)
	{
		Audio->SpawnSlotAttached(Final, MeshComp, AttachBone, VolumeMult);
	}
	else
	{
		const FVector Loc = AttachBone.IsNone() ? MeshComp->GetComponentLocation() : MeshComp->GetSocketLocation(AttachBone);
		Audio->PlaySlotAtLocation(MeshComp, Final, Loc, VolumeMult, MeshComp->GetOwner());
	}
}

FString UDLAnimNotify_SoundSlot::GetNotifyName_Implementation() const
{
	return Slot.IsNone() ? TEXT("DL Sound") : Slot.ToString();
}

// ---- Hero voice
void UDLAnimNotify_HeroVoice::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (!AudioNotifyShouldRun(MeshComp) || FMath::FRand() > Chance) { return; }
	AActor* Owner = MeshComp->GetOwner();
	UDLSoundLibrary::PlayHeroVoice(Owner, AudioVoiceSetOf(Owner), Event);
}

// ---- Creature voice
void UDLAnimNotify_CreatureVoice::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (!AudioNotifyShouldRun(MeshComp) || FMath::FRand() > Chance) { return; }
	if (UDLCreatureVoiceComponent* V = MeshComp->GetOwner()->FindComponentByClass<UDLCreatureVoiceComponent>())
	{
		V->PlayVoice(Event);
	}
}
