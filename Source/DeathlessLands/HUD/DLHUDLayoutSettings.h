// DeathlessLands - the player's HUD layout, saved as readable text in DeathlessHUD.ini next to GameUserSettings.ini.
//   packaged: %LOCALAPPDATA%\DeathlessLands\Saved\Config\Windows\DeathlessHUD.ini
//   editor:   D:\Data\DeathlessLands\Saved\Config\WindowsEditor\DeathlessHUD.ini
//
// File format (spec UMG_spec.md §7d). Only values that differ from the default are written:
//   [HUD]
//   Version=1
//   Profile=Default
//   Profiles=Default,Raid
//   ReferenceResolution=1920x1080
//   [HUD.RelicBar]                  <- the active profile
//   Position=(X=0.000000,Y=-150.000000)
//   Anchor=BottomCenter
//   Columns=4
//   [HUDProfile.Raid.RelicBar]      <- stored profiles
//
// One file for all of a player's characters (guess to confirm with Whitie). Which relic sits in which slot is
// character data on the server, never in this file.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDLayoutSettings.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLHUDLayoutSettings : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 FileVersion = 2;   // hud_round2: v2 moves Vitals (hero frame) and DPS meter to their new defaults once
	static const TCHAR* ProfileDefault;

	/** Full path of DeathlessHUD.ini (created from Config/DefaultDeathlessHUD.ini if missing). */
	static FString GetIniFilename();
	/** Folder that holds the file (for "Open config folder"). */
	static FString GetConfigFolder();

	/** Read the file (hand edits included). Broken or missing values fall back to defaults; a broken file is rewritten. */
	void Load();
	/** Write the active profile and all stored profiles. */
	void Save();

	const FDLHUDElementLayout& GetLayout(EDLHUDElement Element) const;
	void SetLayout(EDLHUDElement Element, const FDLHUDElementLayout& Layout);
	static FDLHUDElementLayout GetDefaultLayout(EDLHUDElement Element);
	void ResetElement(EDLHUDElement Element);
	void ResetAll();

	// ---- profiles ----
	const FString& GetActiveProfile() const { return ActiveProfile; }
	TArray<FString> GetProfileNames() const;
	/** Stores the current layout under the active name, then loads Name (or copies the current one if Name is new). */
	void SwitchProfile(const FString& Name);
	bool DeleteProfile(const FString& Name);
	/** Copies the whole store (active layout, active name and stored profiles); edit-mode Cancel restores with it. */
	void CopyStateFrom(const UDLHUDLayoutSettings& Other) { Active = Other.Active; StoredProfiles = Other.StoredProfiles; ActiveProfile = Other.ActiveProfile; }

	// ---- sharing ----
	/** "DLHUD1:" + base64 of the active layout in ini text. Paste on another PC with ImportShareString. */
	FString ExportShareString() const;
	bool ImportShareString(const FString& Text);

	/** Ini section name for an element: "RelicBar". */
	static FString ElementKey(EDLHUDElement Element);

private:
	using FLayoutArray = TArray<FDLHUDElementLayout>;

	static void WriteLayoutSection(FConfigCacheIni& Config, const FString& Filename, const FString& Section, EDLHUDElement Element, const FDLHUDElementLayout& Layout);
	static bool ReadLayoutSection(FConfigCacheIni& Config, const FString& Filename, const FString& Section, EDLHUDElement Element, FDLHUDElementLayout& OutLayout);
	static FString LayoutToText(EDLHUDElement Element, const FDLHUDElementLayout& Layout);
	static bool TextToLayout(EDLHUDElement Element, const FString& Text, FDLHUDElementLayout& OutLayout);
	static FString SanitizeProfileName(const FString& In);

	FLayoutArray Active;                       // indexed by EDLHUDElement
	TMap<FString, FLayoutArray> StoredProfiles; // other profiles
	FString ActiveProfile = ProfileDefault;
};
