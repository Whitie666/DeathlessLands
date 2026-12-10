// Anim notifies for audio. Add them in the animation sequences/montages (Notifies track):
//  - DL Footstep: one per foot contact (Kind = Walk/Run/Sprint/...). Needs UDLFootstepComponent on the actor.
//  - DL Sound Slot: any slot (weapon whoosh, cloth, creature breath), attached to a bone.
//  - DL Hero Voice: effort voice at the right frame of attacks, jumps, climbs.
//  - DL Creature Voice: enemy voice (needs UDLCreatureVoiceComponent).
// Notifies never run on the dedicated server (no audio there).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "UObject/Interface.h"
#include "Audio/DLAudioTypes.h"
#include "DLAudioAnimNotifies.generated.h"

UCLASS(meta = (DisplayName = "DL Footstep"))
class DEATHLESSLANDS_API UDLAnimNotify_Footstep : public UAnimNotify
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footstep") FName FootBone = TEXT("foot_l");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footstep") EDLFootstepKind Kind = EDLFootstepKind::Run;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footstep") float VolumeMult = 1.f;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};

UCLASS(meta = (DisplayName = "DL Sound Slot"))
class DEATHLESSLANDS_API UDLAnimNotify_SoundSlot : public UAnimNotify
{
	GENERATED_BODY()
public:
	/** Slot name. "{Weapon}" is replaced by the actor's weapon sound family (Weapon.{Weapon}.Swing). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") FName Slot;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") FName AttachBone = NAME_None;
	/** Follow the bone (true) or play at the bone's position and stay there (false, cheaper). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") bool bFollow = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") float VolumeMult = 1.f;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};

UCLASS(meta = (DisplayName = "DL Hero Voice"))
class DEATHLESSLANDS_API UDLAnimNotify_HeroVoice : public UAnimNotify
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice") EDLHeroVoice Event = EDLHeroVoice::Attack;
	/** 0..1: not every swing grunts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice") float Chance = 0.5f;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};

UCLASS(meta = (DisplayName = "DL Creature Voice"))
class DEATHLESSLANDS_API UDLAnimNotify_CreatureVoice : public UAnimNotify
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice") EDLCreatureVoice Event = EDLCreatureVoice::Attack;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice") float Chance = 0.7f;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};

/** Implemented by the hero (or its PlayerState) so the notifies know the voice set and weapon type. Optional. */
UINTERFACE(BlueprintType)
class DEATHLESSLANDS_API UDLAudioActorInterface : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLAudioActorInterface
{
	GENERATED_BODY()
public:
	/** "Female" / "Male" / "None". */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "DL Audio") FName GetHeroVoiceSet() const;
	/** Main-hand weapon type from the loot pack ("Greatsword"). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "DL Audio") FName GetMainWeaponType() const;
};
