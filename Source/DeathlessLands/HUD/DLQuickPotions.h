// DeathlessLands - hud_round2 (8 Dec 2026): two quick potion squares on the HUD (Whitie 8 Dec "add 2 squares for health
// potions also on hud"). Replaces the old single PotionSlot part (it only showed a count; its key did nothing because
// no potion ability exists): same HUD part, so it moves / sizes / hides in Esc > EDIT HUD like before.
//   Slot 1: Healing Draught (drinks the largest you carry: L, then M, then S). Key Z.
//   Slot 2: Mana Tonic (drinks the largest you carry). Key X. (Whitie 8 Dec: "the other one should be for mana potion")
//   Right-click a square cycles what it holds: Healing Draught / Rejuvenation Elixir / Mana Tonic (saved per PC).
//   Left-click or the key drinks it through the inventory (UDLInventoryComponent::Server_Use: cooldown group "Potion",
//   Red Mist curse, title bonus all apply as before). Count = all sizes you carry; the shared cooldown darkens both.
// Keys: keybind rows "Potion1" / "Potion2" win if the input table gets them, else Z / X (keyboard only for now).
// dl.HUD.QuickPotions 0 = keep the old WBP_PotionSlot.
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDElementWidget.h"
#include "DLQuickPotions.generated.h"

class UBorder;
class UImage;
class UTextBlock;
class APlayerController;

UENUM()
enum class EDLQuickPotionKind : uint8
{
	Heal,
	Rejuvenation,
	Mana,
	MAX UMETA(Hidden)
};

/** Which potion each square holds (GameUserSettings.ini). */
UCLASS(Config = GameUserSettings, ConfigDoNotCheckDefaults)
class DEATHLESSLANDS_API UDLQuickPotionSettings : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(Config) TArray<uint8> SlotKinds = { 0, 2 };   // EDLQuickPotionKind per square
	static EDLQuickPotionKind GetKind(int32 Slot);
	static void CycleKind(int32 Slot);
};

UCLASS()
class DEATHLESSLANDS_API UDLQuickPotionsWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	static constexpr int32 NumSlots = 2;

	/** Drink the potion of square Slot (0/1) for this player. Returns false when none is carried or it is cooling down. */
	static bool UseSlot(APlayerController* PC, int32 SlotIndex);
	/** Use keys (Potion1/Potion2 rows, else Z/X). Called by the panels subsystem, which skips it while typing or busy. */
	static void PollKeys(APlayerController* PC);

	/** Whether the root should use this native class for the PotionSlot part (dl.HUD.QuickPotions). */
	static bool IsEnabled();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeEditModeChanged(bool bEditing) override;

private:
	struct FSquare
	{
		TObjectPtr<UBorder> Box = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UImage> Veil = nullptr;
		TObjectPtr<UTextBlock> Count = nullptr;
		TObjectPtr<UTextBlock> Key = nullptr;
		TObjectPtr<UTextBlock> Cooldown = nullptr;
		EDLQuickPotionKind ShownKind = EDLQuickPotionKind::MAX;
		int32 ShownCount = -1;
	};

	void Build();
	void Refresh();
	int32 SquareAt(const FVector2D& ScreenPos) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UWidget>> Keep;   // keeps the built widgets referenced for GC
	FSquare Squares[NumSlots];
	FTimerHandle RefreshTimer;
};
