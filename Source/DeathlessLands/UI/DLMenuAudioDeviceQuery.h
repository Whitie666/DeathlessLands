// g3 (settings menu): receives the async audio output device list for the Slate Settings > Audio tab.
// A dynamic delegate needs a UObject target, so SDLMenu keeps one of these alive (TStrongObjectPtr) while it is open.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AudioMixerBlueprintLibrary.h"
#include "DLMenuAudioDeviceQuery.generated.h"

UCLASS(Transient)
class DEATHLESSLANDS_API UDLMenuAudioDeviceQuery : public UObject
{
	GENERATED_BODY()

public:
	/** Name / id pairs; the current device is reported through CurrentIndex (-1 = not in the list). */
	TFunction<void(const TArray<FString>& Names, const TArray<FString>& Ids, int32 CurrentIndex)> OnDevices;

	/** Starts the query (UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices). Safe to call with a null context. */
	void Start(const UObject* WorldContext);

	UFUNCTION()
	void HandleDevices(const TArray<FAudioOutputDeviceInfo>& AvailableDevices);
};
