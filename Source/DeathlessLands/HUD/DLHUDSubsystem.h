// DeathlessLands - one per local player. The HUD's hub: layout (DeathlessHUD.ini), edit mode, the current tab target,
// the hero pawn and its ASC, combat state, potion count, ability icon lookup and the /hud commands.
// Gameplay code talks to the HUD only through this class, so widgets never reach into game classes directly.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "GameplayTagContainer.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDSubsystem.generated.h"

class UDLHUDLayoutSettings;
class UAbilitySystemComponent;
class APlayerController;
class APawn;
class UDataTable;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDEditModeChanged, bool, bEditing);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDLayoutChanged, EDLHUDElement, Element);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnHUDLayoutReloaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDTargetChanged, AActor*, NewTarget);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnHUDHeroChanged, APawn*, Hero, UAbilitySystemComponent*, ASC);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDCombatChanged, bool, bInCombat);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDCountChanged, int32, Count);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnHUDSelectionChanged, EDLHUDElement, Selected);

UCLASS()
class DEATHLESSLANDS_API UDLHUDSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UDLHUDSubsystem* Get(const APlayerController* PC);
	/** First local player's subsystem (console commands, single-player tools). */
	static UDLHUDSubsystem* GetPrimary(const UObject* WorldContext);

	/** Called by UDLHUDRootWidget on construct: follows possession so bars rebind when the hero (re)spawns. */
	void BindToPlayerController(APlayerController* PC);

	// ------------------------------------------------------------------ layout
	UFUNCTION(BlueprintPure, Category = "DL|HUD") FDLHUDElementLayout GetLayout(EDLHUDElement Element) const;
	/** Changes are live; they reach the file on SaveLayout (edit mode Save) or immediately if bSaveNow. */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SetLayout(EDLHUDElement Element, const FDLHUDElementLayout& Layout, bool bSaveNow = false);
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SaveLayout();
	/** Re-read DeathlessHUD.ini (after hand edits). */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void ReloadLayout();
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void ResetElement(EDLHUDElement Element);
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void ResetAll();
	UFUNCTION(BlueprintPure, Category = "DL|HUD") TArray<FString> GetProfileNames() const;
	UFUNCTION(BlueprintPure, Category = "DL|HUD") FString GetActiveProfile() const;
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SwitchProfile(const FString& Name);
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") bool DeleteProfile(const FString& Name);
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void CopyLayoutToClipboard() const;
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") bool PasteLayoutFromClipboard();
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void OpenConfigFolder() const;
	UFUNCTION(BlueprintPure, Category = "DL|HUD") FString GetConfigFilePath() const;
	/** The ini text of one element as it would be saved (edit panel "Saved file" preview). */
	UFUNCTION(BlueprintPure, Category = "DL|HUD") FString GetLayoutPreviewText(EDLHUDElement Element) const;

	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDLayoutChanged OnLayoutChanged;
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDLayoutReloaded OnLayoutReloaded;

	// ------------------------------------------------------------------ edit mode
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void BeginEditMode();
	/** bSave false = Cancel: restores the layout from when edit mode opened. */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void EndEditMode(bool bSave);
	UFUNCTION(BlueprintPure, Category = "DL|HUD") bool IsEditing() const { return bEditing; }
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SelectElement(EDLHUDElement Element);
	UFUNCTION(BlueprintPure, Category = "DL|HUD") EDLHUDElement GetSelectedElement() const { return Selected; }

	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDEditModeChanged OnEditModeChanged;
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDSelectionChanged OnSelectionChanged;

	/** Chat commands: "/hud", "/hud reload", "/hud reset", "/hud profile Raid", "/hud copy", "/hud paste". True if handled. */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") bool HandleChatCommand(const FString& Line);

	// ------------------------------------------------------------------ gameplay feeds
	/** Tab targeting calls this (and with nullptr when the target is cleared or dies). */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SetHUDTarget(AActor* NewTarget);
	UFUNCTION(BlueprintPure, Category = "DL|HUD") AActor* GetHUDTarget() const { return Target.Get(); }
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDTargetChanged OnTargetChanged;

	UFUNCTION(BlueprintPure, Category = "DL|HUD") APawn* GetHeroPawn() const { return Hero.Get(); }
	UFUNCTION(BlueprintPure, Category = "DL|HUD") UAbilitySystemComponent* GetHeroASC() const { return HeroASC.Get(); }
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDHeroChanged OnHeroChanged;

	/** Fed by UDLCombatMeterComponent (replicated) so "hide out of combat" works on every part. */
	void SetInCombat(bool bNewInCombat);
	UFUNCTION(BlueprintPure, Category = "DL|HUD") bool IsInCombat() const { return bInCombat; }
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDCombatChanged OnCombatChanged;

	/** The inventory pushes the number of quick potions here whenever it changes. */
	UFUNCTION(BlueprintCallable, Category = "DL|HUD") void SetPotionCount(int32 Count);
	UFUNCTION(BlueprintPure, Category = "DL|HUD") int32 GetPotionCount() const { return PotionCount; }
	UPROPERTY(BlueprintAssignable, Category = "DL|HUD") FDLOnHUDCountChanged OnPotionCountChanged;

	// ------------------------------------------------------------------ lookups
	/** Row for Ability.Skill.X / Ability.Relic.X (row name X). Null if unknown. */
	const FDLHUDAbilityIconRow* FindAbilityIcon(const FGameplayTag& AbilityId) const;
	/** The single Ability.Skill/Relic/Ultimate/Potion child tag in a container. */
	static FGameplayTag FindAbilityIdTag(const FGameplayTagContainer& Tags);
	FLinearColor GetElementColor(FName Element) const;

private:
	UFUNCTION() void HandlePossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);
	void SetHero(APawn* NewPawn);

	UPROPERTY() TObjectPtr<UDLHUDLayoutSettings> LayoutStore;
	UPROPERTY() mutable TObjectPtr<UDataTable> IconTable;

	TWeakObjectPtr<APlayerController> BoundPC;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<APawn> Hero;
	TWeakObjectPtr<UAbilitySystemComponent> HeroASC;

	bool bEditing = false;
	EDLHUDElement Selected = EDLHUDElement::SkillBar;
	TArray<FDLHUDElementLayout> EditSnapshot;
	FString EditSnapshotProfile;
	/** Whole layout store at BeginEditMode (stored profiles included), restored and written back on Cancel. */
	UPROPERTY() TObjectPtr<UDLHUDLayoutSettings> EditStoreSnapshot;

	bool bInCombat = false;
	int32 PotionCount = 0;
};
