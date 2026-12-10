// NPC voiceover (fix pack "voiceover", 6 Dec 2026). Lines are generated offline by Tools/voiceover/generate_vo.py
// (Kokoro, local and free) and imported as SoundWaves under /Game/Audio/VO/<Region>/<LineId>.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/DeveloperSettings.h"
#include "DLVoiceoverTypes.generated.h"

class USoundBase;

/** DT_VoiceLines. Row name = line id: the DT_AllDialogue row name, plus _a/_b/_c for " | " variants. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLVoiceLineRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName DialogueRow;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Variant = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Speaker;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Stage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USoundBase> Sound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Duration = 0.f;
	/** The text the audio was made from. Lines are matched by speaker + this text, so an edited line goes silent
	 *  (text still shows) until generate_vo.py is run again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Subtitle;
};

/** Project Settings > Game > DL Voiceover ([/Script/DeathlessLands.DLVoiceoverSettings] in DefaultGame.ini). */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DL Voiceover"))
class DEATHLESSLANDS_API UDLVoiceoverSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UDLVoiceoverSettings();
	static const UDLVoiceoverSettings* Get() { return GetDefault<UDLVoiceoverSettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> VoiceLinesTable;

	/** Attenuation names from the audio pack's Mix folder (UDLAudioSubsystem::GetAttenuation). */
	UPROPERTY(Config, EditAnywhere, Category = "Playback") FName BarkAttenuation = TEXT("Bark");
	/** Dialogue window lines play 2D (always clear), barks play from the NPC's head. */
	UPROPERTY(Config, EditAnywhere, Category = "Playback") float DialogueVolume = 1.f;
	UPROPERTY(Config, EditAnywhere, Category = "Playback") float BarkVolume = 0.85f;
	UPROPERTY(Config, EditAnywhere, Category = "Playback") FName HeadSocket = TEXT("head");

	/** Native dialogue window (used while WBP_Dialogue has no BP_OnOpened graph). */
	UPROPERTY(Config, EditAnywhere, Category = "Dialogue Window") float TypewriterCharsPerSecond = 55.f;
	/** Next line starts this long after the voice ends (auto-advance on). */
	UPROPERTY(Config, EditAnywhere, Category = "Dialogue Window") float AutoAdvanceDelay = 0.7f;
	/** Lines without audio stay this long per character (min 2.5 s) before auto-advance. */
	UPROPERTY(Config, EditAnywhere, Category = "Dialogue Window") float SilentSecondsPerChar = 0.055f;

	/** Bark subtitles at the bottom of the screen. */
	UPROPERTY(Config, EditAnywhere, Category = "Subtitles") float BarkSubtitleSeconds = 4.f;
	UPROPERTY(Config, EditAnywhere, Category = "Subtitles") float BarkSubtitleRange_m = 12.f;

	/** Talk movement: morph targets set to the voice loudness on every skeletal mesh of the speaker (first hit per mesh). */
	UPROPERTY(Config, EditAnywhere, Category = "Talk Animation") TArray<FName> JawMorphTargets;
	UPROPERTY(Config, EditAnywhere, Category = "Talk Animation") float JawGain = 2.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Talk Animation") float JawMax = 0.65f;
	/** No envelope from the audio mixer: open and close the jaw at this rate while the line plays. */
	UPROPERTY(Config, EditAnywhere, Category = "Talk Animation") float FallbackFlapHz = 5.5f;
};
