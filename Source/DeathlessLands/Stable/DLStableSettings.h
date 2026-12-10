// DeathlessLands - mounts_pets pack (6 Dec 2026): settings for the stable window, the pet frame, mount portraits and
// the rider pose. DefaultGame.ini [/Script/DeathlessLands.DLStableSettings]. Everything can be changed without a build.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "DLStableSettings.generated.h"

class UUserWidget;
class UAnimSequenceBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Stable (mounts and pets)"))
class DEATHLESSLANDS_API UDLStableSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLStableSettings* Get() { return GetDefault<UDLStableSettings>(); }

	// ---------------- Keys ----------------
	/** Opens / closes the stable window. */
	/** Keybind row (DT_InputActions + IMC_Default, Tools/stable/add_stable_keybind_row.py): Settings > Keybinds > Interface
	 *  can move it. While that row does not exist (or is unbound), StableKey below is used. */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FName StableMappingName = TEXT("UI.Stable");
	/** Fallback key: F9 (F1-F8, F10, F12 are taken; Left Shift is sprint, so no Shift+H). */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey StableKey = EKeys::F9;
	/** Fallback key only: needs Shift held. Off by default (Shift = sprint). */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") bool bStableKeyNeedsShift = false;

	// ---------------- Widgets ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") TSoftClassPtr<UUserWidget> StableWindowClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Windows/WBP_StableWindow.WBP_StableWindow_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") TSoftClassPtr<UUserWidget> StableCardClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Common/WBP_StableCard.WBP_StableCard_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") TSoftClassPtr<UUserWidget> PetFrameClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/HUD/WBP_PetFrame.WBP_PetFrame_C")));
	/** Pet frame position (pixels from the top-left of the viewport at 1080p). Alt + drag moves it; saved per player. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") FVector2D PetFrameDefaultPos = FVector2D(24.f, 196.f);
	/** Hide the pet frame when no mount is equipped (it shows "No companion" otherwise). */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") bool bHidePetFrameWithoutMount = true;
	/** Longest custom name (letters, digits, space, ' and -). */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets") int32 MaxNameLength = 24;

	// ---------------- Portraits (3D preview and slot icons, made in game, no icon assets needed) ----------------
	/** Square size (px) of slot portraits; the window preview uses PreviewSize. */
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") int32 PortraitSize = 256;
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") int32 PreviewSize = 768;
	/** The capture stage sits this far below the world origin (cm), out of every map. */
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") FVector StageLocation = FVector(0.f, 0.f, -250000.f);
	/** Most cached portraits (mount type + colour). Oldest go first. */
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") int32 MaxCachedPortraits = 48;
	/** Key light intensity (candela-ish, lumens for point lights) and the plum rim colour behind the creature. */
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") float KeyLightIntensity = 9000.f;
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") FLinearColor RimColor = FLinearColor(0.55f, 0.25f, 0.85f, 1.f);
	/** Off = slots use T_Icon_Mount_<Id> textures only (made by DL.Stable.BakeIcons + import_mount_icons.py). */
	UPROPERTY(Config, EditAnywhere, Category = "Portraits") bool bLivePortraits = true;

	// ---------------- Rider pose ----------------
	/** Clip the rider plays per pose (first that loads). Empty Saddle / Kneel = the idle clip bent into a seat below. */
	UPROPERTY(Config, EditAnywhere, Category = "Rider") TArray<FSoftObjectPath> SaddleClips;
	UPROPERTY(Config, EditAnywhere, Category = "Rider") TArray<FSoftObjectPath> SeatClips = { FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_ChillDriving.AS_ChillDriving")) };
	UPROPERTY(Config, EditAnywhere, Category = "Rider") TArray<FSoftObjectPath> StandClips;
	UPROPERTY(Config, EditAnywhere, Category = "Rider") TArray<FSoftObjectPath> KneelClips;
	/**
	 * Procedural straddle on top of the rider clip (local bone space, degrees, Pitch/Yaw/Roll). Used for Saddle (and
	 * Kneel with the Kneel values) when no clip is set, and always for Saddle when bAlwaysBendSaddle is on.
	 * Defaults are a first guess for the UE5 mannequin axes: tune live with dl.Stable.Rider.* and DL.Stable.RiderShots.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator SaddleThighL = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator SaddleThighR = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator SaddleCalfL = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator SaddleCalfR = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator KneelThighL = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator KneelThighR = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator KneelCalfL = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") FRotator KneelCalfR = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(Config, EditAnywhere, Category = "Rider") bool bAlwaysBendSaddle = false;
	/** Rider bob with the mount's gait (cm at full run) so the seat does not look glued on. */
	UPROPERTY(Config, EditAnywhere, Category = "Rider") float RiderBobCm = 2.5f;

	UDLStableSettings();
};

namespace DLStableNames
{
	/** Mount names: letters, digits, spaces, ' and -; trimmed, single spaces, MaxNameLength. Empty = back to the type name. */
	DEATHLESSLANDS_API FString CleanName(const FString& In);
}
