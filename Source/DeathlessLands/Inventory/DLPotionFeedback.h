// DeathlessLands - fix pack "potion_feedback" (8 Dec 2026).
// Whitie 8 Dec: "potion drinking has no sound effect or animation or number of health provided".
// What a drink shows, on every machine that sees the hero (listen host and clients, never a dedicated server):
//  - a short drink clip on the upper body (legs keep running), cut off when an attack/skill montage starts,
//    the hero dies, or the hero starts gliding / climbing / falling;
//  - a drink sound at the hero, then a restore sound (healing chime for health, bright tonal one for mana);
//  - a small heal (green) or mana (blue) sparkle on the hero;
//  - the number: "+123" in green for health and in blue for mana over the hero, through the same floating combat
//    text the damage numbers use (sent by the server from UDLInventoryComponent::UseConsumable).
// Everything is a soft path in [/Script/DeathlessLands.DLPotionFeedbackSettings] (DefaultGame.ini) so the clip,
// sounds and effects can be swapped without a compile. A path that does not load is skipped (no crash, no T-pose).
// Console: dl.Potion.Feedback 0 turns the clip/sound/VFX off (numbers stay), DL.Potion.TestDrink [heal|mana|both]
// plays the look on the local hero without using a potion.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLPotionFeedback.generated.h"

class APawn;
class UAnimSequenceBase;
class USoundBase;
class UNiagaraSystem;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Potion Feedback"))
class DEATHLESSLANDS_API UDLPotionFeedbackSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLPotionFeedbackSettings();
	static const UDLPotionFeedbackSettings* Get() { return GetDefault<UDLPotionFeedbackSettings>(); }

	/** Drink clip on the hero skeleton, first that loads wins. Made by Tools/anims/potion/Run_DrinkAnim.bat from the
	 *  free Mixamo "Drinking" clip. While none loads, the drink has sound, sparkle and numbers but no clip. */
	UPROPERTY(Config, EditAnywhere, Category = "Animation") TArray<FSoftObjectPath> DrinkClips;
	/** Play rate of the clip, and the longest it may play (s) before it blends out. */
	UPROPERTY(Config, EditAnywhere, Category = "Animation") float DrinkRate = 1.75f;
	UPROPERTY(Config, EditAnywhere, Category = "Animation") float DrinkMaxSec = 1.6f;

	/** Gulp at the start, then the restore sound after RestoreSoundDelay. Each: first path that loads. */
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FSoftObjectPath> DrinkSounds;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FSoftObjectPath> HealSounds;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FSoftObjectPath> ManaSounds;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") float RestoreSoundDelay = 0.35f;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") float DrinkVolume = 0.8f;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") float RestoreVolume = 0.7f;
	/** Audio pack attenuation (ATT_<name>) used for the sounds; others hear a drink only nearby. */
	UPROPERTY(Config, EditAnywhere, Category = "Sound") FName Attenuation = TEXT("SkillSmall");

	/** Sparkle on the hero (looping buff systems are switched off after VFXSeconds). */
	UPROPERTY(Config, EditAnywhere, Category = "VFX") TArray<FSoftObjectPath> HealVFX;
	UPROPERTY(Config, EditAnywhere, Category = "VFX") TArray<FSoftObjectPath> ManaVFX;
	UPROPERTY(Config, EditAnywhere, Category = "VFX") float VFXScale = 0.7f;
	UPROPERTY(Config, EditAnywhere, Category = "VFX") float VFXSeconds = 1.4f;

	/** Floating numbers. */
	UPROPERTY(Config, EditAnywhere, Category = "Numbers") FLinearColor HealColor = FLinearColor(0.35f, 1.f, 0.4f);
	UPROPERTY(Config, EditAnywhere, Category = "Numbers") FLinearColor ManaColor = FLinearColor(0.35f, 0.62f, 1.f);
};

namespace DLPotionFeedback
{
	/** Kind of restore from the consumable's effect name: HealPct, ManaPct, HealManaPct. */
	DEATHLESSLANDS_API bool IsPotionEffect(FName Effect);

	/** Server: the "+N" numbers over the hero (multicast through ADLCharacterBase::ShowFloatingText). */
	DEATHLESSLANDS_API void ShowNumbers(APawn* Hero, float HealthRestored, float ManaRestored);

	/** This machine: clip + sounds + sparkle. bHeal / bMana pick the restore sound and colour of the sparkle. */
	DEATHLESSLANDS_API void PlayLocal(APawn* Hero, bool bHeal, bool bMana);
}
