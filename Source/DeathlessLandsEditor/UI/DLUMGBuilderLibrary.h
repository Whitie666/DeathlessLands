// DeathlessLands - Royal UI kit v2 (5 Dec 2026): builds Widget Blueprint layouts from JSON, in the editor only.
//
// Why: UE 5.8 Python cannot add widgets to a Widget Blueprint's tree, so the 79 WBP_* from backlog/umg were created
// empty and their layouts were planned as 3-5 days of hand work in the UMG designer. This library does that work from
// the JSON layouts in ui/royal-style/layouts/ (driven by scripts/build_ui_layouts.py), and the result is normal,
// editable Widget Blueprints. Re-running is safe: a tree is only replaced when the builder made it (root "DL_Root")
// or when bForce is set.
//
// Layout JSON (one file per WBP):
// {
//   "asset": "/Game/UI/HUD/WBP_Vitals",
//   "root": { "type": "Overlay", "name": "DL_Root", "children": [ <node>, ... ] }
// }
// node = {
//   "type":   "Image" | "TextBlock" | ... (short UMG name) | "/Script/Module.Class" | "WBP:/Game/UI/Common/WBP_X",
//   "name":   "HealthBar",                    (bind names must match the C++ BindWidget names)
//   "var":    true,                           (Is Variable; default true when a name is given)
//   "props":  { "Brush": "(DrawAs=Box,...)", "Font.Size": 18, "Text": "Lv 37", "Visibility": "Collapsed" },
//   "slot":   { "Padding": "(Left=4,Top=0,Right=4,Bottom=0)", "HorizontalAlignment": "HAlign_Center" },
//   "children": [ ... ],                      (panels and content widgets)
//   "named_slots": { "Content": <node> }      (a user widget's NamedSlot, e.g. WBP_RoyalFrame's Content)
// }
// Property values are Unreal text-export strings (the same text as Copy on a property in the Details panel), so any
// UPROPERTY works: brushes, fonts, colours (LINEAR), margins, enums. Dotted keys walk into structs ("Font.Size").
// FText properties take plain strings.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLUMGBuilderLibrary.generated.h"

UCLASS()
class DEATHLESSLANDSEDITOR_API UDLUMGBuilderLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Builds the widget tree of a Widget Blueprint from a layout JSON string, then compiles it (does not save).
	 * @param WidgetBlueprint  a UWidgetBlueprint (typed UObject so Python can pass any loaded asset)
	 * @param bForce           replace a tree that the builder did not make (root not named DL_Root)
	 * @return true when the tree was built and the blueprint compiled without errors. OutReport lists every problem.
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|UMG Builder")
	static bool BuildWidgetTree(UObject* WidgetBlueprint, const FString& LayoutJson, bool bForce, FString& OutReport);

	/**
	 * Sets class defaults on a Blueprint's generated class (CDO) from a JSON object of property text values, then
	 * compiles. Used for the CommonUI button/text styles (BP_ButtonStyle_Royal etc.) and WBP class defaults.
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|UMG Builder")
	static bool ApplyClassDefaults(UObject* Blueprint, const FString& DefaultsJson, FString& OutReport);

	/**
	 * Creates (or refreshes) a composite UFont asset whose default typeface holds the given font faces
	 * (e.g. Regular, Bold), Runtime cache. Python cannot fill FFontData, so this does it.
	 * @param FontAssetPath  "/Game/UI/Fonts/F_Cinzel"
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|UMG Builder")
	static UObject* CreateCompositeFont(const FString& FontAssetPath, const TArray<FString>& TypefaceNames,
		const TArray<UObject*>& FontFaces, FString& OutReport);

	/**
	 * Reparents a Blueprint (same steps as the editor's Class Settings > Parent Class), then compiles.
	 * Used for the six core windows whose C++ logic lives in UDLRoyal* classes. No-op when already that parent.
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|UMG Builder")
	static bool SetBlueprintParent(UObject* Blueprint, const FString& ParentClassPath, FString& OutReport);

	/** Returns "OK" or the compile errors of a blueprint (after compiling it). */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|UMG Builder")
	static FString CompileAndReport(UObject* Blueprint);
};
