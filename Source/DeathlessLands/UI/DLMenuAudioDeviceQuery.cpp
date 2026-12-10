#include "UI/DLMenuAudioDeviceQuery.h"

void UDLMenuAudioDeviceQuery::Start(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return;
	}
	FOnAudioOutputDevicesObtained Callback;
	Callback.BindDynamic(this, &UDLMenuAudioDeviceQuery::HandleDevices);
	UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(WorldContext, Callback);
}

void UDLMenuAudioDeviceQuery::HandleDevices(const TArray<FAudioOutputDeviceInfo>& AvailableDevices)
{
	TArray<FString> Names;
	TArray<FString> Ids;
	int32 CurrentIndex = INDEX_NONE;
	for (const FAudioOutputDeviceInfo& Info : AvailableDevices)
	{
		if (Info.DeviceId.IsEmpty())
		{
			continue;
		}
		if (Info.bIsCurrentDevice)
		{
			CurrentIndex = Ids.Num();
		}
		Names.Add(Info.Name.IsEmpty() ? Info.DeviceId : Info.Name);
		Ids.Add(Info.DeviceId);
	}
	if (OnDevices)
	{
		OnDevices(Names, Ids, CurrentIndex);
	}
}
