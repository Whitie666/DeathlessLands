// State.InInstance (group 6, fix pack R5). Server: every 0.5 s, heroes inside a Breach interior (ADLBreachPortal::
// GetPlayersInside) or down in a dungeon / red dungeon / secret place (UDLWorldSubsystem::FindUndergroundPlaceAt and
// more than DungeonDepthCm under the terrain) carry the replicated loose tag State.InInstance; it is removed when they
// leave. UDLSocialSettings::DuelBlockedTags lists the tag, so no duels in instances. Kept in its own file so the Breach
// and world packs stay untouched.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "DLInstanceStateSubsystem.generated.h"

class UAbilitySystemComponent;
class APawn;

UCLASS()
class DEATHLESSLANDS_API UDLInstanceStateSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static FGameplayTag GetInInstanceTag();

	/** True when the hero (pawn, controller or PlayerState) carries State.InInstance. Server and clients. */
	UFUNCTION(BlueprintPure, Category = "DL|Social")
	static bool IsInInstance(const AActor* Hero);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Depth under the terrain that counts as "inside" a dungeon place (the entrance area on the surface does not). */
	static constexpr float DungeonDepthCm = 600.f;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
	}

private:
	void ServerTick();
	bool IsPawnInInstance(const APawn* Pawn) const;

	TSet<TWeakObjectPtr<UAbilitySystemComponent>> Tagged;
	FTimerHandle TickTimer;
};
