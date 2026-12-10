// One static GameplayCue notify for weapon swing / hit / block / parry sounds.
// Make four Blueprint children (no logic, just set GameplayCueTag + Kind):
//   GC_Audio_Swing  (GameplayCue.Audio.Swing, Kind Swing)
//   GC_Audio_Hit    (GameplayCue.Audio.Hit,   Kind Hit)
//   GC_Audio_Block  (GameplayCue.Audio.Block, Kind Block)
//   GC_Audio_Parry  (GameplayCue.Audio.Parry, Kind Parry)
// Put them in a folder listed in GameplayCueNotifyPaths (DefaultGame.ini). Static cues cost no actor spawn.
//
// What it reads from FGameplayCueParameters:
//   Location / EffectContext hit result -> where; AggregatedSourceTags Weapon.Type.<X> -> weapon (else the
//   instigator's IDLAudioActorInterface); Damage.Crit -> crit layer; target Audio.Material.<X> tag or the hit
//   physical material -> what was hit; Instigator locally controlled -> hit-confirm 2D layer.
#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "DLGameplayCue_CombatSound.generated.h"

UENUM(BlueprintType)
enum class EDLCombatSoundKind : uint8
{
	Swing, SwingHeavy, Hit, Block, Parry
};

UCLASS(Blueprintable, meta = (DisplayName = "DL Combat Sound Cue"))
class DEATHLESSLANDS_API UDLGameplayCue_CombatSound : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Audio") EDLCombatSoundKind Kind = EDLCombatSoundKind::Hit;

	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;
};
