// DeathlessLands - put on a crafting NPC (Brannik Coalhand in Hearthmere is Blacksmith + Enchanter, quartermasters are Vendor).
// Heroes within StationRange (Project Settings > DeathlessLands Crafting) can use its services.
// When a town raid kills the NPC, call SetOpen(false); the town respawn (24 in-game hours) calls SetOpen(true).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Crafting/DLCraftingTypes.h"
#include "DLCraftingStationComponent.generated.h"

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLCraftingStationComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLCraftingStationComponent();

	// crafting_ui: Replicated so clients know which window F opens (town auto setup sets it on the server).
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadOnly, Category = "Crafting", meta = (Bitmask, BitmaskEnum = "/Script/DeathlessLands.EDLCraftStation"))
	int32 Services = static_cast<int32>(EDLCraftStation::Blacksmith) | static_cast<int32>(EDLCraftStation::Enchanter);

	/** Window the client opens when the hero talks to this NPC (WBP_Blacksmith, WBP_Enchanter...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crafting")
	TSoftClassPtr<class UUserWidget> WindowClass;

	UFUNCTION(BlueprintPure, Category = "Crafting")
	EDLCraftStation GetServices() const { return static_cast<EDLCraftStation>(Services); }

	UFUNCTION(BlueprintPure, Category = "Crafting")
	bool IsOpen() const { return bOpen; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Crafting")
	void SetOpen(bool bInOpen);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated, VisibleAnywhere, Category = "Crafting")
	bool bOpen = true;
};
