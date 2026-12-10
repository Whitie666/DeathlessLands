// Local storage for the character creator: the hero the player is about to play (or is playing) and saved presets.
// Looks are cosmetic, so the client is the source of truth; the server only clamps what it receives.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "DLCreatorSave.generated.h"

class AController;

USTRUCT()
struct FDLCreatorPreset
{
	GENERATED_BODY()

	UPROPERTY()
	FString Label;

	// FDLAppearance::Encode() text: old presets keep loading when sliders are added.
	UPROPERTY()
	FString Encoded;

	// What the preset carries: 0 full, 1 face, 2 eyes, 3 makeup (DLCreator::ApplyPartialPreset). Old presets are full.
	UPROPERTY()
	uint8 Kind = 0;
};

UCLASS()
class DEATHLESSLANDS_API UDLCreatorSave : public USaveGame
{
	GENERATED_BODY()

public:
	// The hero that will be sent to the server on the next Play / Connect.
	UPROPERTY()
	FString CurrentEncoded;

	// False after that hero died for good: the player must make a new one.
	UPROPERTY()
	bool bCurrentAlive = false;

	// What the creator opens with (the last look that was edited), so remaking a hero is quick.
	UPROPERTY()
	FString LastEditedEncoded;

	UPROPERTY()
	TArray<FDLCreatorPreset> Presets;

	UPROPERTY()
	int32 HeroesCreated = 0;
};

namespace DLCreator
{
	constexpr int32 MaxPresets = 24;

	// Loaded once and cached for the session (the object is rooted until shutdown).
	DEATHLESSLANDS_API UDLCreatorSave* GetSave();
	DEATHLESSLANDS_API void WriteSave();

	// The living hero waiting to be played, if any.
	DEATHLESSLANDS_API bool GetCurrentHero(FDLAppearance& Out);
	DEATHLESSLANDS_API void SetCurrentHero(const FDLAppearance& Hero);
	// Call when the local hero died for good.
	DEATHLESSLANDS_API void MarkCurrentHeroDead();
	// The town mirror changed the living hero's look: keep the local copy in step (no new hero is counted).
	DEATHLESSLANDS_API void UpdateCurrentHeroLook(const FDLAppearance& Hero);

	// What the town mirror may change on a living hero: the hair (style, length, thickness, parts and their
	// colours), eyebrows, beard and moustache, the eyes (colours, iris, pupil, sclera, glow) and the makeup.
	// Name, sex, body, face, skin and weapon always come from Current. The result is sanitized. Run on the server
	// with whatever a client sent.
	DEATHLESSLANDS_API FDLAppearance MergeMirrorLook(const FDLAppearance& Current, const FDLAppearance& Wanted);

	// Preset kinds (FDLCreatorPreset::Kind).
	constexpr uint8 PresetKindFull = 0;
	constexpr uint8 PresetKindFace = 1;
	constexpr uint8 PresetKindEyes = 2;
	constexpr uint8 PresetKindMakeup = 3;
	constexpr uint8 NumPresetKinds = 4;
	// Loads part of a preset onto Target: face = the Face array (sculpt sliders and mixers), eyes = EyeColor and every
	// other eye field, makeup = the makeup layers, full (or unknown) = everything except the name. Target is sanitized.
	DEATHLESSLANDS_API void ApplyPartialPreset(FDLAppearance& Target, const FDLAppearance& Source, uint8 Kind);

	// Server, after a permanent death: the next hero rises once the death screen had MinDelay seconds and the player
	// chose a hero in the creator (or asked for a random one), or when Timeout seconds have passed anyway.
	DEATHLESSLANDS_API bool ShouldRespawnNow(float Elapsed, bool bChoiceReady, float MinDelay, float Timeout);
	// "?DLHero=..." for travel URLs, or an empty string when no hero has been made.
	DEATHLESSLANDS_API FString GetTravelOption();

	// Server: the appearance the owner of this controller asked for (join URL, or a later request). False = none sent.
	// Each choice is handed out once: after a permanent death the next hero is not the same one again.
	DEATHLESSLANDS_API bool TakeChoiceForController(AController* Controller, FDLAppearance& Out);
}
