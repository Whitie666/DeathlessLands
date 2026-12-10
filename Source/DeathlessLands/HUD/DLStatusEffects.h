// DeathlessLands - buffs, debuffs, DoTs and control effects for the HUD (UMG_spec.md §7c).
//
//  * UDLEffectUIData: add to every UGameplayEffect that should show an icon (GE "Components" list).
//  * UDLStatusEffectComponent: add to every character with an ASC (heroes and enemies). The server keeps a compact
//    replicated list (class, end time, stacks, who applied it), so timers are right on every client without
//    per-frame replication and without Full ASC replication (heroes Mixed, enemies Minimal).
//  * UDLStatusIconWidget / UDLStatusRowWidget: the icon (radial sweep, timer, stacks) and a row of them.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectUIData.h"
#include "GameplayEffectTypes.h"
#include "HUD/DLHUDElementWidget.h"
#include "DLStatusEffects.generated.h"

class UGameplayEffect;
class UAbilitySystemComponent;
class UImage;
class UTextBlock;
class UPanelWidget;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EDLStatusKind : uint8
{
	Buff,     // green, square corners
	Debuff,   // red, rounded bottom
	DoT,      // orange, rounded bottom, ticks float in orange
	Control   // purple: stun, root, slow, silence
};

UCLASS(DisplayName = "DL Status Icon (UI)")
class DEATHLESSLANDS_API UDLEffectUIData : public UGameplayEffectUIData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI") TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI") FText Name;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI", meta = (MultiLine = true)) FText Description;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI") EDLStatusKind Kind = EDLStatusKind::Buff;
	/** Show on nameplates and the target frame (false = only on your own HUD). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI") bool bShowOnNameplate = true;
	/** Higher first after "mine first". */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI") int32 Priority = 0;
};

/** One replicated entry. ~20 bytes on the wire. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLStatusDisplay
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TSubclassOf<UGameplayEffect> Effect;
	/** Server world time when it ends; < 0 = no duration (∞). Client: left = End - GameState->GetServerWorldTimeSeconds(). */
	UPROPERTY(BlueprintReadOnly) float EndServerTime = -1.f;
	UPROPERTY(BlueprintReadOnly) float Duration = 0.f;
	UPROPERTY(BlueprintReadOnly) uint8 Stacks = 1;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> Instigator = nullptr;
	/** Stable id for widget pooling. */
	UPROPERTY(BlueprintReadOnly) int32 Id = 0;
	/** R5: the Status.<Id> tag a generic status GE carries on its spec (DynamicGrantedTags); drives the native fallback row. */
	UPROPERTY(BlueprintReadOnly) FGameplayTag StatusTag;

	/** The GE's UDLEffectUIData component, else a native fallback row (code-defined buffs / debuffs, by class or StatusTag). */
	const UDLEffectUIData* GetUIData() const;
	/** R5: UI data for a GE that has no UDLEffectUIData component (native C++ GEs and generic status GEs). Null = not shown. */
	static const UDLEffectUIData* FindNativeFallbackUI(const UGameplayEffect* Def, const FGameplayTag& StatusTag);
	bool operator==(const FDLStatusDisplay& O) const
	{
		return Id == O.Id && EndServerTime == O.EndServerTime && Stacks == O.Stacks;
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnStatusEffectsChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLStatusEffectComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLStatusEffectComponent();

	static UDLStatusEffectComponent* FindFor(const AActor* Actor);

	UFUNCTION(BlueprintPure, Category = "Status") const TArray<FDLStatusDisplay>& GetEffects() const { return Effects; }
	/** Seconds left on this client (-1 = infinite). */
	UFUNCTION(BlueprintPure, Category = "Status") float GetTimeLeft(const FDLStatusDisplay& Entry) const;

	/** Fires on server and clients whenever the list changes. */
	UPROPERTY(BlueprintAssignable, Category = "Status") FDLOnStatusEffectsChanged OnStatusEffectsChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION() void OnRep_Effects();
	void BindASC();
	void OnEffectAdded(UAbilitySystemComponent* ASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	void OnEffectRemoved(const FActiveGameplayEffect& Effect);
	void OnStackChanged(FActiveGameplayEffectHandle Handle, int32 NewCount, int32 OldCount);
	void OnTimeChanged(FActiveGameplayEffectHandle Handle, float NewStart, float NewDuration);
	/** Server: rebuild the compact list from the ASC (coalesced to once per frame). */
	void ScheduleRebuild();
	void Rebuild();

	UPROPERTY(ReplicatedUsing = OnRep_Effects) TArray<FDLStatusDisplay> Effects;

	TWeakObjectPtr<UAbilitySystemComponent> ASC;
	FDelegateHandle AddedHandle;
	FDelegateHandle RemovedHandle;
	TMap<FActiveGameplayEffectHandle, int32> HandleIds;
	int32 NextId = 1;
	bool bRebuildQueued = false;
};

/**
 * WBP_StatusIcon (36 px, nameplates 24 px):
 *   Overlay: Icon (Image, M_HUD_StatusIcon: Texture, Sweep, KindColor, Shape 0 square / 1 rounded bottom, Blink)
 *            StackText (bottom-right), TimerText (under the icon, Roboto Condensed 12)
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLStatusIconWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetEntry(const FDLStatusDisplay& Entry, const UDLEffectUIData* UI, bool bMine, bool bShowTimer);
	/** Timer text + sweep only (10x per second while visible). */
	void UpdateTime(float TimeLeft);
	int32 GetEntryId() const { return EntryId; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& MouseEvent) override;

	/** Tooltip: name, effect, who applied it, time left (spec §7c). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Status") void OnHover(bool bHovered, const FText& InName, const FText& InDescription, const FText& InAppliedBy);

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> Icon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TimerText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StackText;

private:
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MID;
	int32 EntryId = 0;
	float Duration = 0.f;
	bool bShowTimer = true;
	FText Name, Description, AppliedBy;
};

/** Which effects a row shows. */
UENUM(BlueprintType)
enum class EDLStatusRowFilter : uint8
{
	Buffs,              // buffs only
	Harmful,            // debuffs, DoTs, control
	All
};

/**
 * A wrap row of status icons for one actor. Used by the Buffs / Debuffs HUD parts (source = your hero), inside the
 * target frame and party frames (source set from code), and on nameplates.
 * Sorting: mine first (full size, others smaller and faded on enemies), then priority, then shortest time left.
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLStatusRowWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") EDLStatusRowFilter Filter = EDLStatusRowFilter::Buffs;
	/** Nameplates and target frame only show effects flagged bShowOnNameplate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") bool bNameplateMode = false;
	/** Effects other players put on an enemy: smaller and faded. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") float OthersScale = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") float OthersOpacity = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category = "Status") TSubclassOf<UDLStatusIconWidget> IconClass;
	/** When embedded (target frame, party frame) instead of being a HUD part. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") int32 EmbeddedMaxIcons = 8;

	/** Watch another actor (target, party member). nullptr = your hero (HUD part mode). */
	UFUNCTION(BlueprintCallable, Category = "Status") void SetSource(AActor* Actor);

	virtual bool WantsContentVisible() const override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* InASC) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPanelWidget> IconPanel;   // WrapBox / HorizontalBox
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> MoreText; // "+3"

private:
	UFUNCTION() void HandleEffectsChanged();
	void Rebuild();
	void TickTimers();

	TWeakObjectPtr<UDLStatusEffectComponent> Source;
	bool bFollowHero = true;
	UPROPERTY() TArray<TObjectPtr<UDLStatusIconWidget>> Pool;
	TArray<FDLStatusDisplay> Shown;
	FTimerHandle TimerHandle;
};
