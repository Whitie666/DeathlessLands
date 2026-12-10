// localization_sk (6 Dec 2026): sets up the "Game" localization target (native en + sk) the same way the Localization
// Dashboard does, and writes its step configs with the engine's own generator:
//   Config/Localization/Game_Gather.ini, Game_Export.ini, Game_Import.ini, Game_Compile.ini (+ word count).
//
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -run=DLLocSetup [-Cultures=en,sk] -unattended -nop4 -nosplash -NullRHI
//
// Then Tools\loc\Run_Localize.bat runs GatherText (gather, export), fills the .po from the dictionary, imports and compiles.
// Gathers C++ (Source/DeathlessLands, LOCTEXT/NSLOCTEXT) and all packages under Content/ (DataTables, WBPs, assets).
#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "DLLocSetupCommandlet.generated.h"

UCLASS()
class UDLLocSetupCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UDLLocSetupCommandlet();
	virtual int32 Main(const FString& Params) override;
};
