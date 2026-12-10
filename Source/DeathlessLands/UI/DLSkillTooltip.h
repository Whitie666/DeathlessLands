// DeathlessLands - skills_ui pack (8 Dec 2026). Whitie, packaged build 2026.12.08-1903:
//   "hovering over skills doesnt show what it does".
//
// 1. DLSkillTooltip::Build: one Slate card that says what a spell does: icon, name, cast type / element / source,
//    the summary line from DT_SkillTuning (or a sentence from its Kind when the row has none), every current number
//    (UDLSkillLibrary::GetSkillPreviewValues = the same ResolveParams combat uses, so it never lies: base value shown
//    when cards / gems / gear changed it), and the cards on the spell. Used by the hover tooltip and the Skills window.
//
// 2. UDLSkillUISubsystem (local player, client only):
//    - Hover tooltips for the skill bar, relic bar and potion slot. The HUD parts are not hit-testable outside
//      EDIT HUD (clicks must reach the game), so UMG hover never fires on them: this subsystem checks the cursor
//      against the slot geometry instead (only while the cursor is shown, slot list refreshed once a second) and
//      draws the card above the slot. Nothing is drawn or checked while the cursor is hidden.
//    Works with every way the cursor shows: windows, card draft, and the Left Alt cursor (playtest_8dec_b, DLAltCursor).
// CVar: dl.UI.SkillTooltips (1).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "UI/DLSkillTooltipCard.h"
#include "DLSkillTooltip.generated.h"

class SWidget;
class SConstraintCanvas;
class UGameViewportClient;
class SBox;
class UTexture2D;
class UDLSkillComponent;
class UDLActionSlotWidget;
struct FSlateBrush;
struct FDLActionSlotView;

UCLASS()
class DEATHLESSLANDS_API UDLSkillUISubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UDLSkillUISubsystem* GetFor(const APlayerController* PC);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual UWorld* GetTickableGameObjectWorld() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }

private:
	APlayerController* GetPC() const;
	void TickHover(APlayerController* PC, float DeltaTime);
	bool OtherWantsCursor(APlayerController* PC) const;
	bool IsSlotCovered(const UDLActionSlotWidget* SlotWidget, const FVector2D& CursorAbs, bool bWindowsOpen) const;
	void ShowTooltipFor(UDLActionSlotWidget* SlotWidget, APlayerController* PC);
	void HideTooltip();
	void EnsureLayer(APlayerController* PC);
	void RemoveLayer();

	// hover
	TArray<TWeakObjectPtr<UDLActionSlotWidget>> SlotCache;
	double SlotCacheTime = -10.0;
	TWeakObjectPtr<UDLActionSlotWidget> HoverSlot;
	FString HoverSignature;
	float HoverTime = 0.f;
	TSharedPtr<SConstraintCanvas> Layer;
	TSharedPtr<SBox> CardBox;
	TWeakObjectPtr<UGameViewportClient> LayerViewport;
	TWeakObjectPtr<UWorld> LayerWorld;
	DLSkillTooltip::FResources Res;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> TextureRefs;
	FVector2D CardAnchor = FVector2D::ZeroVector;   // layer-local point the card's bottom centre sits on
};
