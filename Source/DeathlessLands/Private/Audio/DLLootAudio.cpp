#include "Audio/DLLootAudio.h"
#include "Audio/DLSoundLibrary.h"
#include "Loot/DLItemRarityLibrary.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace DLLootAudioPrivate
{
	const FName LootAudioPlayedTag(TEXT("DLLootSfxPlayed"));

	bool LootAudioCanPlay(const UObject* WorldContext)
	{
		const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
		return W && W->GetNetMode() != NM_DedicatedServer && W->IsGameWorld();
	}

	FName LootAudioSlot(const TCHAR* Kind, EDLRarity Rarity)
	{
		return FName(*FString::Printf(TEXT("Loot.%s.%s"), Kind, *UDLItemRarityLibrary::GetRaritySuffix(Rarity)));
	}
}

void DLLootAudio::OnDropShown(AActor* Drop, EDLRarity Rarity)
{
	using namespace DLLootAudioPrivate;
	if (!Drop || !LootAudioCanPlay(Drop) || Drop->Tags.Contains(LootAudioPlayedTag)) { return; }
	Drop->Tags.Add(LootAudioPlayedTag);   // OnRep_Entry also fires on stack changes and failed pickups
	UDLSoundLibrary::PlaySlot(Drop, LootAudioSlot(TEXT("Drop"), Rarity), Drop->GetActorLocation());
	if (Rarity == EDLRarity::Legendary && Drop->GetRootComponent())
	{
		UDLSoundLibrary::SpawnSlotAttached(TEXT("Loot.Beam.Legendary"), Drop->GetRootComponent(), NAME_None, 0.5f);
	}
}

void DLLootAudio::OnLooted(const UObject* WorldContext, EDLRarity Rarity)
{
	using namespace DLLootAudioPrivate;
	if (!LootAudioCanPlay(WorldContext)) { return; }
	UDLSoundLibrary::PlayUISound(WorldContext, LootAudioSlot(TEXT("Pickup"), Rarity));
}
