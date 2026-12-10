// DeathlessLands - Royal main menu bridge (R5 completion, group 8).
// When Project Settings > DeathlessLands Front End > MainMenuWidgetClass is set (WBP_MainMenu), ADLPlayerController shows
// that widget instead of the Slate SDLMenu for the main menu (the pause menu stays Slate). The WBP's buttons call the
// functions below; each removes the WBP first, then runs the same controller action the Slate menu runs.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLFrontEndLibrary.generated.h"

class APlayerController;
class UUserWidget;

UCLASS()
class DEATHLESSLANDS_API UDLFrontEndLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Called by ADLPlayerController::OpenMenu for the main menu. True when the WBP is on screen (Slate menu then skipped). */
	static bool TryShowMainMenuWidget(APlayerController* PC);

	/** Removes the WBP main menu of this player, if it is shown. */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void RemoveMainMenuWidget(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuPlaySolo(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuHostGame(const UObject* WorldContextObject);

	/** Address "ip[:port]"; empty uses 127.0.0.1. */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuJoinServer(const UObject* WorldContextObject, const FString& Address);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuCreateHero(const UObject* WorldContextObject);

	/** Opens the Slate settings / credits / everything the WBP does not have yet: the old SDLMenu. */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuOpenClassicMenu(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuQuit(const UObject* WorldContextObject);

	// royal_ui_wire: the rest of the old menu's buttons. The Royal menu stays up for Play Online (its status shows there);
	// Connect / Settings / Credits open that Slate page in the Royal look, and its BACK returns to the Royal menu.
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuPlayOnline(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuOpenConnect(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuOpenSettings(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Main Menu", meta = (WorldContext = "WorldContextObject"))
	static void MenuOpenCredits(const UObject* WorldContextObject);
};
