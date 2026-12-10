// Blueprint/C++ helpers: play any slot from anywhere (widgets, abilities, actors) without touching the subsystem.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "Audio/DLAudioTypes.h"
#include "DLSoundLibrary.generated.h"

class UAudioComponent;
class USceneComponent;

UCLASS()
class DEATHLESSLANDS_API UDLSoundLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "DL Audio", meta = (WorldContext = "WorldContext"))
	static void PlaySlot(const UObject* WorldContext, FName Slot, FVector Location, float VolumeMult = 1.f);

	UFUNCTION(BlueprintCallable, Category = "DL Audio", meta = (WorldContext = "WorldContext"))
	static void PlaySlot2D(const UObject* WorldContext, FName Slot, float VolumeMult = 1.f);

	/** UI sound (Category UI rows), e.g. "UI.Click", "UI.Window.Inventory.Open". Use from widgets. */
	UFUNCTION(BlueprintCallable, Category = "DL Audio", meta = (WorldContext = "WorldContext"))
	static void PlayUISound(const UObject* WorldContext, FName Slot) { PlaySlot2D(WorldContext, Slot, 1.f); }

	UFUNCTION(BlueprintCallable, Category = "DL Audio")
	static UAudioComponent* SpawnSlotAttached(FName Slot, USceneComponent* AttachTo, FName Socket = NAME_None, float FadeIn = 0.f);

	UFUNCTION(BlueprintCallable, Category = "DL Audio", meta = (WorldContext = "WorldContext"))
	static UAudioComponent* SpawnSlot2D(const UObject* WorldContext, FName Slot, float FadeIn = 0.f);

	/** Fade out and stop (loops). */
	UFUNCTION(BlueprintCallable, Category = "DL Audio")
	static void StopWithFade(UAudioComponent* Component, float FadeOut = 0.5f);

	// ---- Skills (mirror of the VFX slots: <Category>.<element>, override per skill in DT_SoundSlots "Skill.<SkillName>.<Category>")
	/** Category = Cast, Charge, Projectile, Impact, Area, Beam, Aura, Trail. Element = "fire", "frost" ... (lower case, same as VFX). */
	UFUNCTION(BlueprintCallable, Category = "DL Audio|Skills", meta = (WorldContext = "WorldContext"))
	static void PlaySkillSound(const UObject* WorldContext, FName Skill, FName Category, FName Element, FVector Location);

	UFUNCTION(BlueprintCallable, Category = "DL Audio|Skills")
	static UAudioComponent* SpawnSkillLoop(FName Skill, FName Category, FName Element, USceneComponent* AttachTo);

	/** "Skill.Cast.fire" with per-skill override "Skill.<Skill>.Cast" when that row exists and has sounds. */
	UFUNCTION(BlueprintPure, Category = "DL Audio|Skills", meta = (WorldContext = "WorldContext"))
	static FName GetSkillSlot(const UObject* WorldContext, FName Skill, FName Category, FName Element);

	/** Status effect start sound: Status.Burn, Status.Freeze ... (same ids as the VFX Status slots). */
	UFUNCTION(BlueprintCallable, Category = "DL Audio|Skills", meta = (WorldContext = "WorldContext"))
	static void PlayStatusSound(const UObject* WorldContext, FName Status, FVector Location);

	// ---- Weapons
	/** Loot-pack WeaponType ("Greatsword") -> sound family ("BladeHeavy"). Unknown -> "Unarmed". */
	UFUNCTION(BlueprintPure, Category = "DL Audio|Combat", meta = (WorldContext = "WorldContext"))
	static FName GetWeaponFamily(const UObject* WorldContext, FName WeaponType);

	/** Kind = Swing, SwingHeavy, Equip, Sheathe, Draw, Release, Block. */
	UFUNCTION(BlueprintCallable, Category = "DL Audio|Combat", meta = (WorldContext = "WorldContext"))
	static void PlayWeaponSound(const UObject* WorldContext, FName WeaponType, FName Kind, FVector Location);

	/** HitMaterial = Flesh, Leather, Mail, Plate, Stone, Wood, Metal, Bone, Ethereal, Shield, Dirt ... bLocalInstigator adds the hit-confirm layer. */
	UFUNCTION(BlueprintCallable, Category = "DL Audio|Combat", meta = (WorldContext = "WorldContext"))
	static void PlayWeaponHit(const UObject* WorldContext, FName WeaponType, FName HitMaterial, FVector Location, bool bCrit, bool bLocalInstigator);

	/** Hit material of an actor: Audio.Material.* tag on its ASC or actor tags, else "Flesh". */
	UFUNCTION(BlueprintPure, Category = "DL Audio|Combat")
	static FName GetHitMaterial(const AActor* Target);

	/** Weapon type from Weapon.Type.<X> in a tag container. */
	static FName WeaponTypeFromTags(const FGameplayTagContainer& Tags);

	// ---- Hero voice
	/** VoiceSet = "Female" / "Male" (from the character creator). Plays Hero.<VoiceSet>.<Event>, attached to the hero. */
	UFUNCTION(BlueprintCallable, Category = "DL Audio|Voice")
	static void PlayHeroVoice(AActor* Hero, FName VoiceSet, EDLHeroVoice Event);

	// ---- Loot (g3, R5; implemented in Private/Audio/DLSoundLibraryLoot.cpp)
	/** Loot actor appeared (call from its BeginPlay on every machine): Loot.Drop.<Rarity> at its location, and the
	 *  Loot.Beam.Legendary loop attached to it for legendary items. RarityIndex = EDLRarity (Common 0 .. Legendary 5). */
	static void PlayLootDropped(AActor* LootActor, int32 RarityIndex);
	/** Item went into the local player's bags: Loot.Pickup.<Rarity> (2D). */
	static void PlayLootPickedUp(const UObject* WorldContext, int32 RarityIndex);
};
