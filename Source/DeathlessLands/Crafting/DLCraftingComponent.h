// DeathlessLands - the hero's crafting requests. Add to the PlayerController (it owns the net connection for the RPCs).
// UI calls RequestForge / RequestCraft on the owning client; the server validates (station in range, gold, materials) and
// answers with OnCraftOutcome on that client only.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Crafting/DLCraftingTypes.h"
#include "DLCraftingComponent.generated.h"

class IDLCraftingInventory;
class UDLDungeonLockoutComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnCraftOutcome, const FDLCraftOutcome&, Outcome);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnGemLevelUps, const TArray<FDLGemLevelUp>&, LevelUps);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLCraftingComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLCraftingComponent();

	/** Client or server. */
	UFUNCTION(BlueprintCallable, Category = "Crafting")
	void RequestForge(const FDLForgeRequest& Request);

	UFUNCTION(BlueprintCallable, Category = "Crafting")
	void RequestCraft(const FDLCraftRequest& Request);

	/** Opens every unopened ITEM_SupportGem in the bag. */
	UFUNCTION(BlueprintCallable, Category = "Crafting")
	void RequestOpenGems();

	/** Services offered by crafting NPCs near the hero right now (client: for greying out buttons). */
	UFUNCTION(BlueprintPure, Category = "Crafting")
	EDLCraftStation GetStationsInRange() const;

	/** Server: call from wherever the hero earns XP (kills, quests, discovery). Levels the gems in equipped gear. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Crafting|Gems")
	void GrantGemXP(int64 HeroXP);

	UPROPERTY(BlueprintAssignable, Category = "Crafting")
	FDLOnCraftOutcome OnCraftOutcome;

	UPROPERTY(BlueprintAssignable, Category = "Crafting|Gems")
	FDLOnGemLevelUps OnGemLevelUps;

	/** Seconds between requests (spam guard on the server). */
	UPROPERTY(EditDefaultsOnly, Category = "Crafting")
	float MinRequestInterval = 0.15f;

	/** Finds the hero's inventory: the pawn, then the PlayerState, then their components. */
	IDLCraftingInventory* FindInventory() const;
	UDLDungeonLockoutComponent* FindLockouts() const;

protected:
	UFUNCTION(Server, Reliable) void ServerForge(const FDLForgeRequest& Request);
	UFUNCTION(Server, Reliable) void ServerCraft(const FDLCraftRequest& Request);
	UFUNCTION(Server, Reliable) void ServerOpenGems();
	UFUNCTION(Client, Reliable) void ClientOutcome(const FDLCraftOutcome& Outcome);
	UFUNCTION(Client, Reliable) void ClientGemLevelUps(const TArray<FDLGemLevelUp>& LevelUps);

	bool PassSpamGuard();
	void Deliver(const FDLCraftOutcome& Outcome);
	class APawn* GetHeroPawn() const;

	double LastRequestTime = -1000.0;
};
