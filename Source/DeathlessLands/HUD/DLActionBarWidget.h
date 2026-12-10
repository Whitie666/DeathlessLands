// DeathlessLands - the skill bar (12 slots, the 12th is the ultimate) and the relic bar (8 octagon slots), plus the
// potion slot. One slot widget class draws all of them.
//
// Combat rule (Whitie, 3 Dec): NO global cooldown. A slot is greyed only by ITS OWN cooldown, not enough mana, or a
// blocking state (stun, silence). While you are charging/channeling/anim locked every slot dims slightly (no sweep,
// no number) and key presses are ignored by the abilities (no buffering).
//
// Data: abilities are found by FGameplayAbilitySpec::InputID (skills Base+0..11, relics 101..108, potion 200) and
// identified by their Ability.Skill.X / Ability.Relic.X asset tag -> DT_HUDAbilityIcons row (name, icon, element).
//
// Refresh: event driven where GAS offers events (cooldown GE added, lock tags), plus
//   - 2 Hz binding check (abilities granted/removed, key rebinds, keyboard <-> gamepad prompts)
//   - CooldownRefreshHz (10) only while any slot is cooling down or active; stops when all are idle.
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDElementWidget.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffectTypes.h"
#include "DLActionBarWidget.generated.h"

class UImage;
class UTextBlock;
class UPanelWidget;
class UUniformGridPanel;
class UMaterialInstanceDynamic;
class UTexture2D;
class UGameplayAbility;
struct FGameplayAbilitySpec;

UENUM(BlueprintType)
enum class EDLActionBarKind : uint8
{
	Skills,   // 12, slot 12 = ultimate
	Relics,   // 8
	Potion    // 1
};

/**
 * One slot. WBP_ActionSlot (squircle, 56 px) / WBP_RelicSlot (octagon, 60 px):
 *   Overlay
 *    ├─ Glow        (Image, element colour, behind)                         optional
 *    ├─ Icon        (Image, M_HUD_SlotIcon: Texture, Sweep 0..1, Dim, Grey, Shape 0 squircle / 1 octagon)  required
 *    ├─ Rim         (Image, gold/purple rim; green when active, red tint when no mana)                      optional
 *    ├─ CooldownText(TextBlock, centre, Cinzel 18, outline)                  optional
 *    ├─ KeyText     (TextBlock, top-left key cap "1", "⇧3", "LB A")          optional
 *    ├─ KeyGlyph    (Image, controller glyph when a gamepad is in use)       optional
 *    ├─ CountText   (TextBlock, bottom-right potion stack)                   optional
 *    ├─ ActiveText  (TextBlock, "active 8s" under relics)                    optional
 *    └─ EmptyPlus   (Image "+", shown on empty slots)                        optional
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLActionSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetView(const FDLActionSlotView& View, const FDLHUDElementLayout& Layout);
	const FDLActionSlotView& GetView() const { return Current; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& MouseEvent) override;
	/** boss_ultimates: right-click on a red ultimate slot opens the Red Omen panel. */
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;

	/** Hover tooltip (skill or relic tooltip widget from the UI pass). */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnHoverChanged(bool bHovered, const FDLActionSlotView& View);
	/** Called when the cooldown ends: play the "ready" shine. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnBecameReady();

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> Icon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> Glow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> Rim;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CooldownText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> KeyText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> KeyGlyph;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CountText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ActiveText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EmptyPlus;
	/** Paired ultimate partner name above the ultimate slot (optional; hidden when no partner is eligible). */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PartnerText;
	/** boss_ultimates (optional): ultimate meter under the ultimate slot (ProgressBar, fill = red ultimate colour). */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<class UProgressBar> MeterBar;
	/** boss_ultimates (optional): red upgrade pips "◆◆◇◇◇" above the ultimate slot. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> UpgradePips;

	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimNormal = FLinearColor(0.8073f, 0.5705f, 0.1960f); // sRGB #E8C77A
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimActive = FLinearColor(0.1626f, 0.6559f, 0.1626f); // sRGB #70D470
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimNoMana = FLinearColor(0.1005f, 0.1706f, 0.8900f); // sRGB #5973F2
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimUltimate = FLinearColor(0.8900f, 0.1473f, 0.0134f); // sRGB #F26B1F
	/** Rose gold: the ultimate slot casts the paired ultimate (an eligible partner is close). */
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimPaired = FLinearColor(0.7454f, 0.3916f, 0.2789f); // sRGB #E0A890
	/** boss_ultimates: red ultimate rim (unset alpha 0 = UDLRedUltimateSettings::RedUltimateColor). */
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor RimRedUltimate = FLinearColor(0.f, 0.f, 0.f, 0.f);

public:
	/** Controller glyph (set by the bar). */
	void SetKeyGlyph(const FSlateBrush* Brush);

private:
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> IconMID;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AppliedIcon;
	FDLActionSlotView Current;
	bool bWasCooling = false;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLActionBarWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bar") EDLActionBarKind Kind = EDLActionBarKind::Skills;
	UPROPERTY(EditDefaultsOnly, Category = "Bar") TSubclassOf<UDLActionSlotWidget> SlotClass;
	/** Separate class for slot 12 (ultimate frame, bigger). Empty = SlotClass. */
	UPROPERTY(EditDefaultsOnly, Category = "Bar") TSubclassOf<UDLActionSlotWidget> UltimateSlotClass;
	/** Prefix for relic keys bound with the relic modifier (default Shift): shown as "⇧1". */
	UPROPERTY(EditDefaultsOnly, Category = "Bar") FText RelicModifierPrefix = NSLOCTEXT("DLHUD", "ShiftGlyph", "⇧");

	virtual void ApplyLayout(const FDLHUDElementLayout& Layout) override;
	virtual bool WantsContentVisible() const override;

	int32 GetSlotCount() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) override;
	virtual void NativeEditModeChanged(bool bEditing) override;

	/** Grid the slots go into (UniformGridPanel; slot padding = SlotSpacing / 2). */
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UUniformGridPanel> SlotGrid;
	/** "RELICS" tab etc. Hidden with bShowFrame off. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> TitleTab;

private:
	struct FSlotBinding
	{
		FGameplayAbilitySpecHandle Handle;
		FGameplayTag AbilityId;
		FGameplayTag ActiveTag;        // Active.<Id>: buff/relic effect running
		FDLActionSlotView View;
	};

	void BuildSlots();
	void Unbind();
	/** 2 Hz: abilities granted/removed, keybinds, device. Returns true if anything changed. */
	bool RefreshBindings();
	/** Cooldowns, mana, lock and active state for all slots; (re)starts or stops the fast timer. */
	void RefreshDynamic();
	void OnLockTagChanged(const FGameplayTag Tag, int32 Count);
	void OnEffectAdded(UAbilitySystemComponent* ASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	UFUNCTION() void HandlePotionCount(int32 Count);

	int32 InputIdForSlot(int32 Index) const;
	FName MappingNameForSlot(int32 Index, bool bGamepad) const;
	FText KeyLabelForSlot(int32 Index, bool bGamepad, const FSlateBrush*& OutGlyph) const;

	UPROPERTY() TArray<TObjectPtr<UDLActionSlotWidget>> Slots;
	TArray<FSlotBinding> Bindings;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TArray<TPair<FGameplayTag, FDelegateHandle>> TagHandles;
	FDelegateHandle EffectAddedHandle;
	FTimerHandle BindingTimer;
	FTimerHandle FastTimer;
	bool bLocked = false;
	bool bGamepadPrompts = false;
};
