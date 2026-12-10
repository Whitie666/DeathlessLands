// DeathlessLands - loading screen data (ui/loading/LOADING_UMG_SPEC.md §4) and the front-end settings (R5 completion, group 8).
// Tables: ui/loading/datatables/DT_LoadingScreens.csv (17 rows) and DT_LoadingTips.csv (268 rows), imported by the tables kit
// to /Game/UI/Loading/. Project Settings > Game > DeathlessLands Front End.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/DeveloperSettings.h"
#include "DLLoadingTypes.generated.h"

class UTexture2D;
class UUserWidget;

/** DT_LoadingScreens. Row name LS_<Code> (LS_HM, LS_GV ... LS_BR). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLoadingScreenRow : public FTableRowBase
{
	GENERATED_BODY()
	/** HM, GV, MW, HC, EF, FP, SH, SC, IW, BW, TR, BM, KI, SI, EV, GK, BR. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RegionCode;
	/** Row name in DT_WorldRegions (empty for BR). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName WorldRegion;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Town;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LevelMin = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LevelMax = 0;
	/** Up to two more chips, '|' separated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Tags;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Epigraph;
	/** Hex colour as written in the CSV (#E8A85A). Kept as a string because the CSV importer cannot read hex into FLinearColor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString AccentColor;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Texture;
	/** Import helper only (where the PNG is in the pack). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString SourceFile;

	FLinearColor GetAccent() const
	{
		const FString Hex = AccentColor.TrimStartAndEnd();
		return Hex.IsEmpty() ? FLinearColor(0.91f, 0.78f, 0.48f) : FLinearColor(FColor::FromHex(Hex));
	}
};

/** DT_LoadingTips. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLoadingTipRow : public FTableRowBase
{
	GENERATED_BODY()
	/** Lore or Tip: shown as the panel heading. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind;
	/** A region code (HM, GV ...), BR, or Any. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	/** Hidden until the hero reaches this level (story reveals). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MinLevel = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (MultiLine = true)) FText Text;
};

/** Project Settings > Game > DeathlessLands Front End: loading screens, tips, title card, Royal main menu. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Front End"))
class DEATHLESSLANDS_API UDLFrontEndSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLFrontEndSettings* Get() { return GetDefault<UDLFrontEndSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLoadingScreenRow"))
	TSoftObjectPtr<UDataTable> LoadingScreensTable;   // DT_LoadingScreens (FDLLoadingScreenRow)

	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLoadingTipRow"))
	TSoftObjectPtr<UDataTable> LoadingTipsTable;      // DT_LoadingTips (FDLLoadingTipRow)

	/** Fallback art while the destination is unknown (joining a server, first load). T_Splash_DeathlessLands. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	TSoftObjectPtr<UTexture2D> TitleCardTexture;

	/** Master switch for the map-load screen (MoviePlayer route). Off: the engine default (black) is used. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	bool bShowLoadingScreen = true;

	/** The loading screen stays at least this long, so textures settle (spec: hold 1.5 s). */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0", ClampMax = "10"))
	float MinimumDisplaySeconds = 1.5f;   // loading_screens: with bHoldUntilWorldReady the hold overlay does the waiting (no game-thread block)

	/** Seconds between tips (spec: 8). */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "2", ClampMax = "60"))
	float TipSeconds = 8.f;

	/** Soft wait (same-map teleport / respawn): the overlay stays at most this long. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0.5", ClampMax = "30"))
	float SoftWaitMaxSeconds = 4.f;

	// --- loading_screens pack (8 Dec 2026) ---

	/** After a map load the screen stays up (as an overlay) until the hero is in, World Partition has streamed the cells
	 *  around them and the bundled PSO cache is compiled, so the player never sees the world pop in or hitch. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	bool bHoldUntilWorldReady = true;

	/** Longest hold after a map load or teleport for the hero + streaming (s). Then the screen fades out anyway. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "2", ClampMax = "120"))
	float MaxHoldSeconds = 30.f;

	/** Longest extra hold for the first-launch shader compile (s). The bar shows "Preparing shaders NN %". */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0", ClampMax = "600"))
	float MaxShaderHoldSeconds = 180.f;

	/** Once everything is ready, wait this long more so texture mips settle (spec: 1.5 s total hold). */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0", ClampMax = "5"))
	float SettleSeconds = 0.75f;

	/** The local hero moving further than this in one frame (Return Spell, waystone, Breach portal, respawn) shows the
	 *  region's loading screen while the destination streams in. It never shows if the destination is already loaded. 0 = off. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0", ClampMax = "2000"))
	float TeleportScreenMeters = 120.f;

	/** Show the title card with "Reaching the server" while a server connection is pending (Join / Play Online). */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	bool bShowWhileConnecting = true;

	/** Gold scroll caps on both ends of the progress bar (ui/loading/textures/T_UI_Bar_Cap.png). Optional. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	TSoftObjectPtr<UTexture2D> BarCapTexture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/UI/Loading/T_UI_Bar_Cap.T_UI_Bar_Cap")));

	/** Royal main menu (ui/main-menu WBP_MainMenu). Empty, or the class cannot load: the Slate SDLMenu is used.
	 *  The WBP's buttons call UDLFrontEndLibrary (Menu Play Solo / Host / Join / Create Hero / Quit). */
	UPROPERTY(Config, EditAnywhere, Category = "Main Menu")
	TSoftClassPtr<UUserWidget> MainMenuWidgetClass;
};
