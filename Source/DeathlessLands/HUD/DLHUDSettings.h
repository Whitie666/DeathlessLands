// DeathlessLands - project settings for the HUD (Project Settings > Game > DeathlessLands HUD, saved in DefaultGame.ini).
// Which widget class draws each part, the GAS attributes the bars read, input ids, colours and textures.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AttributeSet.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDSettings.generated.h"

class UDLHUDElementWidget;
class UDLHUDEditPanelWidget;
class UDLHUDRootWidget;
class UDataTable;
class UTexture2D;
class UMaterialInterface;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "DeathlessLands HUD"))
class DEATHLESSLANDS_API UDLHUDSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLHUDSettings* Get() { return GetDefault<UDLHUDSettings>(); }

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ------------------------------------------------------------------ widgets
	/** The WBP_ that draws each HUD part (children of the C++ classes in this folder). Missing = part not created. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TMap<EDLHUDElement, TSoftClassPtr<UDLHUDElementWidget>> ElementClasses;

	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UDLHUDEditPanelWidget> EditPanelClass;

	/** WBP_HUDRoot (child of UDLHUDRootWidget), created once per local player by ADLPlayerController.
	 *  Empty = the prototype canvas HUD (ADLHUD) draws vitals, skill bar and target frame instead. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UDLHUDRootWidget> RootWidgetClass;

	/** Defaults for every part (also what Reset uses). Filled in DefaultGame.ini, see Config/DefaultGame_HUD.ini. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	TMap<EDLHUDElement, FDLHUDElementLayout> DefaultLayouts;

	/** Edit-mode grid in reference px. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	float GridSize = 20.f;

	// ------------------------------------------------------------------ GAS attributes
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute HealthAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute MaxHealthAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute ManaAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute MaxManaAttribute;
	/** Optional absorb shield shown as a white overlay on the health bar. */
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute ShieldAttribute;
	/** Optional: XP into this level and XP needed (no max level). Empty = XP bar hidden until progression lands. */
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute XPAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute XPToNextAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute LevelAttribute;

	// ------------------------------------------------------------------ action bars
	/** FGameplayAbilitySpec::InputID of skill slot 1 (slots 1..12 use Base+0 .. Base+11; slot 12 is the ultimate). */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") int32 SkillInputIdBase = 1;
	/** Relic slot 1 (spec §7d: InputID = 101..108). */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") int32 RelicInputIdBase = 101;
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") int32 PotionInputId = 200;
	/** Enhanced Input player-mappable names (settings pack DT_InputActions). {0} = 01..12 or 1..8. */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FString SkillMappingFormat = TEXT("Skill.{0}");
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FString RelicMappingFormat = TEXT("Relic.{0}");
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FName PotionMappingName = TEXT("Potion");
	/** Gamepad cross-hotbar layer prefix shown before the face button: skills 1-8, 9-12, relics. */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FText PadLayerSkillsLow = NSLOCTEXT("DLHUD", "PadL", "LB");
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FText PadLayerSkillsHigh = NSLOCTEXT("DLHUD", "PadR", "LT");
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") FText PadLayerRelics = NSLOCTEXT("DLHUD", "PadRelic", "LB+LT");
	/** Ability id -> name, icon, element (generated: Data/DT_HUDAbilityIcons.csv). */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") TSoftObjectPtr<UDataTable> AbilityIconTable;
	/** Element -> slot glow colour (phys, fire, frost ...). */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") TMap<FName, FLinearColor> ElementColors;
	/** Refresh rate of cooldown numbers and sweeps while anything is cooling down (stops at 0 when idle). */
	UPROPERTY(Config, EditAnywhere, Category = "Action bars") float CooldownRefreshHz = 10.f;

	// ------------------------------------------------------------------ target frame
	/** Star badge textures: index 0 = 1 star (normal), 1 = 2 stars (elite, named), 2 = 3 stars (boss), 3 = 4 stars (champion, gold stars),
	 *  4 = 5 stars (legend, gold stars with a purple ring). A missing texture falls back to the highest one set. */
	UPROPERTY(Config, EditAnywhere, Category = "Target") TArray<TSoftObjectPtr<UTexture2D>> StarBadges;
	UPROPERTY(Config, EditAnywhere, Category = "Target") FLinearColor AggressiveBarColor = FLinearColor(0.6038f, 0.0134f, 0.0100f); // sRGB #CC1F1A
	UPROPERTY(Config, EditAnywhere, Category = "Target") FLinearColor NeutralBarColor = FLinearColor(0.8481f, 0.5071f, 0.0220f); // sRGB #EDBD29
	UPROPERTY(Config, EditAnywhere, Category = "Target") FLinearColor FriendlyBarColor = FLinearColor(0.0732f, 0.5225f, 0.0732f); // sRGB #4CBF4C
	UPROPERTY(Config, EditAnywhere, Category = "Target") FLinearColor EnragedTint = FLinearColor(0.2633f, 0.0331f, 0.6921f); // sRGB #8C33D9

	// ------------------------------------------------------------------ minimap
	UPROPERTY(Config, EditAnywhere, Category = "Minimap") TSoftObjectPtr<class UDLMapTileSet> MapTiles;
	/** Radius shown at zoom 1, in metres. */
	UPROPERTY(Config, EditAnywhere, Category = "Minimap") float MinimapRadiusMeters = 120.f;
	/** Retainer refresh phase: the map redraws every Nth frame (2 = 30 Hz at 60 fps). */
	UPROPERTY(Config, EditAnywhere, Category = "Minimap") int32 MinimapRedrawEveryNFrames = 2;
	/** Marker refresh rate (positions of party, quest givers, enemies). */
	UPROPERTY(Config, EditAnywhere, Category = "Minimap") float MarkerRefreshHz = 10.f;

	// ------------------------------------------------------------------ DPS meter
	/** Group leaves combat when nobody hit or got hit for this long; the fight segment closes. */
	UPROPERTY(Config, EditAnywhere, Category = "DPS meter") float CombatTimeoutSeconds = 5.f;
	/** Server pushes meter numbers this often while in combat. */
	UPROPERTY(Config, EditAnywhere, Category = "DPS meter") float MeterReplicationHz = 2.f;
	/** Top skills replicated per player for the breakdown. */
	UPROPERTY(Config, EditAnywhere, Category = "DPS meter") int32 MeterTopSkills = 10;
	/** Colours by weapon archetype (row bar colour). Missing = player gold / others purple. */
	UPROPERTY(Config, EditAnywhere, Category = "DPS meter") TMap<FName, FLinearColor> WeaponColors;

	// ------------------------------------------------------------------ colours (UMG_spec §1, all <= 1.0 for HDR)
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(0xE8, 0xC7, 0x7A));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor TextColor = FLinearColor::FromSRGBColor(FColor(0xD9, 0xCF, 0xBF));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor DimColor = FLinearColor::FromSRGBColor(FColor(0x8F, 0x84, 0x74));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor BuffColor = FLinearColor::FromSRGBColor(FColor(0x6F, 0xD3, 0x6F));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor DebuffColor = FLinearColor::FromSRGBColor(FColor(0xE0, 0x5A, 0x4F));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor DoTColor = FLinearColor::FromSRGBColor(FColor(0xFF, 0x9A, 0x3C));
	UPROPERTY(Config, EditAnywhere, Category = "Style") FLinearColor ControlColor = FLinearColor::FromSRGBColor(FColor(0xB2, 0x6B, 0xFF));
};
