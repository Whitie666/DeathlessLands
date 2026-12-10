// DeathlessLands - one holo upgrade card (WBP_HoloCard parent). Used in the level-up draft, the Skills & Cards tab
// and the card history strip.
//
// Look (UMG spec + main-menu style): no hard rectangles. The card is a rounded shape whose edge fades out, framed by
// a purple + gold royal brace (T_UI_Panel_Royal_Ring_9Slice), quality colour in the inner rim and title.
// The foil is a dynamic material (M_HoloCard, see README §UI) driven from C++:
//   TiltX / TiltY  (-1..1)  card leans toward the mouse, the foil sheen slides across
//   Foil, Sparkle, Rainbow  per quality (UDLSkillLibrary::GetHoloPreset)
//   QualityColour           rim + glow
//   Hover (0..1)            lift and brighter glow
//   Reveal (0..1)           flip-in when the draft opens (card back -> face)
//   Cursed (0 / 1)          cursed card (FDLCardView::bCursed): its own look next to the normal cards
// Tilt is pure render transform + material params: no layout changes, cheap to run 3 at once.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Abilities/UI/DLSkillLibrary.h"
#include "DLHoloCardWidget.generated.h"

class UImage;
class UTextBlock;
class UBorder;
class UWidget;
class UMaterialInstanceDynamic;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHoloCardClicked, int32, CardIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnHoloCardHovered, int32, CardIndex, bool, bHovered);

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLHoloCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Holo Card") void SetCard(const FDLCardView& InView, int32 InIndex);
	UFUNCTION(BlueprintCallable, Category = "Holo Card") void PlayReveal(float Delay);
	UFUNCTION(BlueprintCallable, Category = "Holo Card") void SetSelectable(bool bInSelectable) { bSelectable = bInSelectable; }
	UFUNCTION(BlueprintPure, Category = "Holo Card") const FDLCardView& GetView() const { return View; }
	/** Cursed card (optional extra pick): BP styling can branch on it. */
	UFUNCTION(BlueprintPure, Category = "Holo Card") bool IsCursed() const { return View.bCursed; }

	UPROPERTY(BlueprintAssignable) FDLOnHoloCardClicked OnClicked;
	UPROPERTY(BlueprintAssignable) FDLOnHoloCardHovered OnHovered;

	// ---- tuning
	UPROPERTY(EditAnywhere, Category = "Holo Card") float MaxTiltDegrees = 9.f;
	UPROPERTY(EditAnywhere, Category = "Holo Card") float HoverLiftPx = 14.f;
	UPROPERTY(EditAnywhere, Category = "Holo Card") float HoverScale = 1.05f;
	UPROPERTY(EditAnywhere, Category = "Holo Card") float FollowSpeed = 12.f;
	UPROPERTY(EditAnywhere, Category = "Holo Card") float RevealSeconds = 0.45f;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** BP: quality-specific extras (Legendary embers, Cursed smoke) and sounds. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Holo Card") void OnCardSet(const FDLCardView& InView);
	UFUNCTION(BlueprintImplementableEvent, Category = "Holo Card") void OnPicked();

	// Bound by name in WBP_HoloCard (all optional except CardFace).
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> CardFace;              // M_HoloCard
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> QualityText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> BodyText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SkillText;    // "-> Cleaving Arc"
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StackText;    // "x2" / "Owned x1"
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FooterText;   // "Picked Lv 3 · rerolled"
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> CursedBadge;     // shown only on cursed cards

	void ApplyMaterial();

	FDLCardView View;
	int32 Index = INDEX_NONE;
	bool bSelectable = true;
	bool bHover = false;
	FVector2D TargetTilt = FVector2D::ZeroVector;
	FVector2D Tilt = FVector2D::ZeroVector;
	float HoverAlpha = 0.f;
	float RevealAlpha = 1.f;
	float RevealDelay = 0.f;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Mid;
};
