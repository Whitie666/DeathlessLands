// DeathlessLands - per-hero dungeon and raid lockouts (Whitie: static dungeon 24 real hours after looting, raid 7 real days,
// a locked-out hero cannot enter at all unless they use a Reset Scroll). Real UTC time, so it keeps counting while the server is off.
// Put it on the PlayerState (or whatever holds the hero's save). It belongs to the hero: a new hero starts with no lockouts.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLDungeonLockoutComponent.generated.h"

USTRUCT(BlueprintType) struct FDLLockoutEntry
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame) FName DungeonId;       // DT_Locations / world dungeon id
	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame) int64 ExpiresUtcTicks = 0; // FDateTime ticks (UTC)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame) bool bRaid = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnLockoutsChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLDungeonLockoutComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLDungeonLockoutComponent();

	/** Server: call when the hero loots the dungeon's final chest / raid boss. Hours/days come from DT_CraftingGlobals. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Lockouts")
	void StartLockout(FName DungeonId, bool bRaid);

	/** Server: Reset Scroll (through UDLCraftingSubsystem) or GM command. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Lockouts")
	void ClearLockout(FName DungeonId);

	/** Check this at the dungeon entrance (server) and to grey out the map pin (client). */
	UFUNCTION(BlueprintPure, Category = "Lockouts")
	bool IsLockedOut(FName DungeonId) const;

	UFUNCTION(BlueprintPure, Category = "Lockouts")
	bool IsRaid(FName DungeonId) const;

	/** 0 when not locked out. */
	UFUNCTION(BlueprintPure, Category = "Lockouts")
	FTimespan GetRemaining(FName DungeonId) const;

	UFUNCTION(BlueprintPure, Category = "Lockouts")
	const TArray<FDLLockoutEntry>& GetEntries() const { return Entries; }

	/** Save / load with the hero. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Lockouts")
	void SetEntries(const TArray<FDLLockoutEntry>& InEntries);

	UPROPERTY(BlueprintAssignable, Category = "Lockouts")
	FDLOnLockoutsChanged OnLockoutsChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	UFUNCTION() void OnRep_Entries();
	void Prune();

	UPROPERTY(ReplicatedUsing = OnRep_Entries, SaveGame)
	TArray<FDLLockoutEntry> Entries;
};
