// DeathlessLands - loot_verify (8 Dec 2026): the loot feed. Common / Magic gear, gold, materials, stones and scrolls go
// straight into the bag (owner decision 3), so without this a kill looked like it dropped nothing. Every item that
// lands in the local hero's bags (UDLInventoryComponent::OnItemLooted, a client RPC) and every gold gain shows as a
// short line on the right of the screen, in rarity colour, and fades out. Rare and better also get a chat line.
// Rare+ gear in a group still drops as the pouch on the ground (Need / Greed); the feed shows it once it is won/picked.
// Self-contained Slate overlay: no HUD / WBP file is touched. Off: dl.Loot.Feed 0 or [DLLootSettings] bLootFeed=False.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLLootFeed.generated.h"

class UDLInventoryComponent;
class SDLLootFeed;
class SWidget;

struct FDLLootFeedLine
{
	FText Text;
	FLinearColor Color = FLinearColor::White;
	double ExpireAt = 0.0;     // FPlatformTime::Seconds
	bool bGold = false;
	int64 GoldAmount = 0;
};

UCLASS()
class DEATHLESSLANDS_API UDLLootFeedSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Adds a line (also for tests / other systems). Gold lines within 1.5 s add up. */
	void PushLine(const FText& Text, const FLinearColor& Color);
	void PushGold(int64 Amount);
	const TArray<FDLLootFeedLine>& GetLines() const { return Lines; }

private:
	UFUNCTION() void HandleLooted(const FDLInventoryEntry& Entry, int32 Count);
	UFUNCTION() void HandleGold(int64 NewGold);

	void BindToLocalInventory();
	void EnsureWidget();
	void RemoveWidget();
	void Rebuild();

	TWeakObjectPtr<UDLInventoryComponent> BoundInv;
	int64 LastGold = 0;
	double BoundAt = 0.0;
	TArray<FDLLootFeedLine> Lines;
	TSharedPtr<SDLLootFeed> Widget;
	TSharedPtr<SWidget> WidgetContainer;
	bool bDirty = false;
};
