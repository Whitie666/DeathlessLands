// Plays NPC voice lines on clients. Looks a line up by speaker + text (the text the dialogue window or the bark shows),
// so the quest code needs no line ids. Dedicated servers never load or play anything.
//
// Console: DL.VO.Play <LineId>   DL.VO.Stop   DL.VO.Stats
// CVars:   dl.VO.Enabled 1   dl.VO.Subtitles 1   dl.VO.AutoAdvance 1
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Voiceover/DLVoiceoverTypes.h"
#include "DLVoiceoverSubsystem.generated.h"

class UAudioComponent;
class UDLSubtitleWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnVoiceLineStarted, FName, LineId, AActor*, Speaker);

UCLASS()
class DEATHLESSLANDS_API UDLVoiceoverSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UDLVoiceoverSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Line id for this speaker and text (None = no audio for it). */
	UFUNCTION(BlueprintPure, Category = "Voiceover") FName FindLineId(FName SpeakerId, const FText& Text) const;
	const FDLVoiceLineRow* FindLine(FName LineId) const;

	/**
	 * Dialogue window line: plays 2D, stops the previous dialogue line. Speaker (may be null) gets the talk movement.
	 * Returns the line length in seconds, or 0 when there is no audio (caller times the line itself).
	 */
	UFUNCTION(BlueprintCallable, Category = "Voiceover") float PlayDialogueLine(FName SpeakerId, const FText& Text, AActor* Speaker);
	UFUNCTION(BlueprintCallable, Category = "Voiceover") float PlayDialogueLineById(FName LineId, AActor* Speaker);
	UFUNCTION(BlueprintCallable, Category = "Voiceover") void StopDialogueLine();
	/** The dialogue line is still sounding. */
	UFUNCTION(BlueprintPure, Category = "Voiceover") bool IsDialogueLinePlaying() const;

	/** Bark from an NPC's head (3D, attenuated) plus a bottom-screen subtitle when the local hero is close. */
	UFUNCTION(BlueprintCallable, Category = "Voiceover") void PlayBark(FName SpeakerId, const FText& Text, AActor* Speaker);

	/** Show a subtitle line (speaker name: text) for Seconds. */
	UFUNCTION(BlueprintCallable, Category = "Voiceover") void ShowSubtitle(const FText& SpeakerName, const FText& Text, float Seconds);

	static bool IsVoiceEnabled();
	static bool AreSubtitlesEnabled();
	static bool IsAutoAdvanceEnabled();

	UPROPERTY(BlueprintAssignable, Category = "Voiceover") FDLOnVoiceLineStarted OnVoiceLineStarted;

	int32 NumLines() const { return Lines.Num(); }

private:
	void LoadTable();
	UAudioComponent* Spawn(const FDLVoiceLineRow& Row, AActor* Speaker, bool b3D, float Volume);
	void AttachJaw(AActor* Speaker, UAudioComponent* AC);
	static FString MakeKey(FName SpeakerId, const FString& Text);

	UPROPERTY(Transient) TObjectPtr<UDataTable> Table;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> DialogueAudio;
	UPROPERTY(Transient) TObjectPtr<UDLSubtitleWidget> Subtitles;
	TMap<FName, const FDLVoiceLineRow*> Lines;
	TMap<FString, FName> ByKey;
	double DialogueEndsAt = 0.0;
};
