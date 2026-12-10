// g3 (R5 audio gaps): rarity-split loot drop / pickup sounds and the legendary ground loop (DT_SoundSlots Loot.* rows).
#include "Audio/DLSoundLibrary.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace DLSoundLibraryLootLocal
{
	const TCHAR* RarityName(int32 RarityIndex)
	{
		static const TCHAR* Names[] = { TEXT("Common"), TEXT("Magic"), TEXT("Rare"), TEXT("Epic"), TEXT("Heroic"), TEXT("Legendary") };
		return Names[FMath::Clamp(RarityIndex, 0, (int32)UE_ARRAY_COUNT(Names) - 1)];
	}
}

void UDLSoundLibrary::PlayLootDropped(AActor* LootActor, int32 RarityIndex)
{
	if (!LootActor || !LootActor->GetWorld() || LootActor->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Once per actor (entry OnReps can fire again, e.g. after a failed pickup). Actor tags are local, not replicated.
	static const FName SoundedTag(TEXT("DLDropSounded"));
	if (LootActor->Tags.Contains(SoundedTag))
	{
		return;
	}
	LootActor->Tags.Add(SoundedTag);
	PlaySlot(LootActor, FName(*FString::Printf(TEXT("Loot.Drop.%s"), DLSoundLibraryLootLocal::RarityName(RarityIndex))), LootActor->GetActorLocation(), 1.f);
	if (RarityIndex >= 5 && LootActor->GetRootComponent())
	{
		// Looping row; the component is attached to the loot actor and goes away with it.
		SpawnSlotAttached(TEXT("Loot.Beam.Legendary"), LootActor->GetRootComponent(), NAME_None, 0.5f);
	}
}

void UDLSoundLibrary::PlayLootPickedUp(const UObject* WorldContext, int32 RarityIndex)
{
	if (!WorldContext)
	{
		return;
	}
	const UWorld* World = WorldContext->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	PlayUISound(WorldContext, FName(*FString::Printf(TEXT("Loot.Pickup.%s"), DLSoundLibraryLootLocal::RarityName(RarityIndex))));
}
