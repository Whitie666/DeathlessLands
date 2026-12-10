// DeathlessLands audio: shared enums, DataTable rows and gameplay tags.
//
// Every sound in the game is played through a SLOT (a row name in DT_SoundSlots), never a hard asset path:
//   Foot.Grass.Run, Weapon.BladeHeavy.Swing, Impact.Blunt.Plate, Skill.Cast.fire, UI.Loot.Legendary, Creature.Beast.Aggro ...
// A slot holds 1..N variations plus volume/pitch randomisation, attenuation, concurrency and sound class.
// ue_python/scan_sound_assets.py fills the slots from the sound packs already in the project, by name.
// Missing slot -> its Fallback row (up to 4 hops) -> silence (never a crash).
//
// Audio is client-only: nothing here runs on the dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NativeGameplayTags.h"
#include "DLAudioTypes.generated.h"

class USoundBase;

DECLARE_LOG_CATEGORY_EXTERN(LogDLAudio, Log, All);

namespace DLAudioTags
{
	// Gameplay cues handled by UDLGameplayCue_CombatSound (one static notify for all combat sounds)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Audio_Swing);  // GameplayCue.Audio.Swing
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Audio_Hit);    // GameplayCue.Audio.Hit
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Audio_Block);  // GameplayCue.Audio.Block
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Audio_Parry);  // GameplayCue.Audio.Parry

	// What a target is made of, for hit sounds (loose tag on the target's ASC or an actor tag "Audio.Material.Plate").
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Audio_Material);           // Audio.Material (parent)

	// Weapon type on the source (Weapon.Type.Greatsword ...). The loot pack's WeaponType names are used as-is.
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Weapon_Type);              // Weapon.Type (parent)
}

/** Which bus a slot plays on. Must match the Sound Classes made by ue_python/create_audio_assets.py. */
UENUM(BlueprintType)
enum class EDLAudioBus : uint8
{
	SFX,        // SC_SFX (weapons, skills, impacts, world)
	Foley,      // SC_Foley (footsteps, armour, cloth) - child of SFX
	Creature,   // SC_Creature - child of SFX
	Voice,      // SC_Voice (hero efforts, NPC barks, dialogue)
	Ambience,   // SC_Ambience
	Music,      // SC_Music
	UI          // SC_UI
};

/** Music states, highest wins. Picked every 0.5 s by UDLMusicComponent on the local player. */
UENUM(BlueprintType)
enum class EDLMusicState : uint8
{
	Silence,
	Explore,      // open world; plays with gaps of silence so it never gets tiring
	Town,         // inside a town zone (ADLAmbienceZone bIsTown)
	Dungeon,      // static dungeon / Breach interior
	Combat,       // normal fight
	CombatElite,  // an Elite or Named enemy is in the fight
	Breach,       // Breach raid on a town you are in / defending
	Boss,         // a Boss-rank enemy is fighting you or your party
	Downed,       // your hero is Downed (60 s window): music drops to a heartbeat bed
	Dead,         // permadeath
	Menu
};

/** Footstep kinds sent by UDLAnimNotify_Footstep. */
UENUM(BlueprintType)
enum class EDLFootstepKind : uint8
{
	Walk,
	Run,
	Sprint,
	Jump,
	Land,
	LandHeavy,   // fall above the soft-landing band
	Slide,
	Scuff,       // turn in place / stop
	Climb,       // hand or foot on a climb surface
	Swim,        // stroke at the surface
	Dive         // stroke underwater
};

/** Hero effort voices (MetaHuman heroes, female/male voice sets). */
UENUM(BlueprintType)
enum class EDLHeroVoice : uint8
{
	Attack, AttackHeavy, Ultimate, Hurt, HurtHeavy, Dodge, Jump, Land, Climb, Exhausted,
	Downed, Revived, Death, FallScream, Drown, GaspSurface, Cold, Hot
};

/** Enemy voice events. */
UENUM(BlueprintType)
enum class EDLCreatureVoice : uint8
{
	Idle, Alert, Aggro, Attack, AttackHeavy, Hurt, Death, Enrage, Flee
};

// ---------------------------------------------------------------------------
// DT_SoundSlots: every one-shot and loop slot in the game (~900 rows, made by _generator/make_audio_tables.py)
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSoundSlotRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Foot, Foley, Weapon, Impact, Skill, Status, Creature, Hero, UI, Loot, World, Weather, Stinger ... (used by the scanner and the preloader). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Category;

	/** Variations. One is picked at random, never the same one twice in a row. Sound Wave, Sound Cue or MetaSound Source. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TSoftObjectPtr<USoundBase>> Sounds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float VolumeMin = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float VolumeMax = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PitchMin = 0.95f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PitchMax = 1.05f;

	/** ATT_<name> asset in the Mix folder (Footstep, Weapon, SkillSmall, SkillLarge, Creature, Boss, Voice, Bark, Spot, Bell, Thunder). None = 2D. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Attenuation;
	/** CON_<name> asset in the Mix folder (Footsteps, Hits, SkillImpacts, CreatureVoice, UI, Loot, Spots, Stinger). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Concurrency;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLAudioBus Bus = EDLAudioBus::SFX;

	/** Loaded at game start and kept (footsteps, UI, weapons, hero voice). Others load with the region or on first use. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPreload = false;
	/** True = sound loops; play it with SpawnSlot... and keep the component. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLoop = false;
	/** Minimum seconds between two plays of this slot by the same listener (anti-spam, e.g. Loot pickups). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Cooldown = 0.f;

	/** Row used when this one has no sounds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Fallback;

	/** Scanner hints: "word|word+word" (+ = all groups must match). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Keywords;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// DT_FootstepSurfaces: physical surface NAME (Project Settings > Physics) -> slot surface word.
// Works by name, so it does not matter which SurfaceTypeN number a surface got.
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLFootstepSurfaceRow : public FTableRowBase
{
	GENERATED_BODY()
	/** Word used in slot names: Foot.<SlotSurface>.Run, Impact.<Family>.<HitMaterial>. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SlotSurface;
	/** Outdoor ground that gets snow on top when the region has snow cover. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bTakesSnow = true;
	/** Gets a wet splash layer when the region's Wetness is high. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bTakesWet = true;
	/** Hit material for weapon impacts on world geometry (Stone, Wood, Metal, Dirt ...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName HitMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// DT_WeaponAudio: loot-pack WeaponType -> sound family (13 families cover all 37 types).
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWeaponAudioRow : public FTableRowBase
{
	GENERATED_BODY()
	/** BladeLight, BladeHeavy, BluntLight, BluntHeavy, Pierce, Polearm, Chain, Claws, Bow, Crossbow, Magic, Shield, Thrown, Torch, Unarmed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Family;
	/** Optional per-type swing slot (e.g. Weapon.Whip.Swing crack). Empty = Weapon.<Family>.Swing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SwingOverride;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName HitOverride;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// DT_AmbienceZones: one row per region (the region-wide bed, Zone = Region) + one per sound zone in the region packs.
// ADLAmbienceZone actors in the level point at a row; outside any zone the region row plays.
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAmbienceZoneRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;     // R_Greenvale
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Zone;     // "Market Green" / "Region"
	/** Looping bed slots (DT_SoundSlots, bLoop). Night falls back to Day when empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BedDay;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BedNight;
	/** Optional second loop on top (water, wheel, forge roar), plays day and night. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Layer;
	/** One-shot slots played at random spots around the listener. Suffix ":Night", ":Day", ":Spring|Summer" limits when. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FString> Spots;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpotIntervalMin = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpotIntervalMax = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpotDistanceMin = 15.f;   // metres
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpotDistanceMax = 60.f;
	/** Region-level music key override (e.g. a town has its own Town track set). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName MusicRegion;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsTown = false;
	/** Static dungeon / Breach interior: Dungeon music state. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsDungeon = false;
	/** Mutes everything incl. UI (Silent Abbey). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bMuteAll = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// DT_WeatherAudio: one row per weather id (W_Rain ...), loops scaled by FDLWeatherVisual.
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWeatherAudioRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName PrecipLoop;      // Weather.Rain.Light ...
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName WindLoop;        // Weather.Wind.Medium ...
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ExtraLoop;       // Weather.Sand.Hiss, Weather.Heat.Drone ...
	/** Thunder one-shot slot; plays when the visual's Thunder > 0, delayed by distance (sound travels 343 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Thunder;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ThunderIntervalMin = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ThunderIntervalMax = 45.f;
	/** Bed volume multiplier while this weather is on (rain covers birds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BedDuck = 1.f;
	/** Ambience spots are skipped while this weather is on (no birdsong in a blizzard). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bSilenceSpots = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// DT_RegionMusic: Region x State (x Day/Night, x Season) -> track list.
// Lookup: exact -> TimeOfDay Any -> Season Any -> region "R_Any" -> state fallback chain in UDLMusicComponent.
// ---------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLMusicRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;          // R_Greenvale, a town key (Town_Millbrook) or R_Any
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLMusicState State = EDLMusicState::Explore;
	/** Day, Night or Any. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TimeOfDay = TEXT("Any");
	/** Spring, Summer, Fall, Winter or Any. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Season = TEXT("Any");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TSoftObjectPtr<USoundBase>> Tracks;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Volume = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FadeIn = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FadeOut = 4.f;
	/** Silence between tracks (Explore/Town). 0/0 = back to back. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GapMin = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GapMax = 0.f;
	/** Start the track at a random point (long ambient pieces). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bRandomStart = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Keywords;
	/** Mood, tempo, instruments (the music plan). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};
