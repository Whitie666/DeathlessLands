// localization_sk (6 Dec 2026): see DLLocSetupCommandlet.h.
#include "Localization/DLLocSetupCommandlet.h"

#include "LocalizationSettings.h"
#include "LocalizationTargetTypes.h"
#include "LocalizationConfigurationScript.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLLocSetup, Log, All);

UDLLocSetupCommandlet::UDLLocSetupCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UDLLocSetupCommandlet::Main(const FString& Params)
{
	FString CultureList = TEXT("en,sk");
	FParse::Value(*Params, TEXT("-Cultures="), CultureList, /*bShouldStopOnSeparator*/ false);   // "en,sk": do not stop at the comma
	TArray<FString> Cultures;
	CultureList.ParseIntoArray(Cultures, TEXT(","), true);
	if (Cultures.Num() == 0 || Cultures[0] != TEXT("en"))
	{
		Cultures.Remove(TEXT("en"));
		Cultures.Insert(TEXT("en"), 0);   // native culture first
	}
	if (!Cultures.Contains(TEXT("sk")))
	{
		UE_LOG(LogDLLocSetup, Warning, TEXT("-Cultures had no sk (got '%s'): adding sk."), *CultureList);
		Cultures.Add(TEXT("sk"));
	}

	ULocalizationTargetSet* Set = ULocalizationSettings::GetGameTargetSet();
	if (!Set)
	{
		UE_LOG(LogDLLocSetup, Error, TEXT("No game localization target set (Localization module not loaded?)."));
		return 1;
	}

	ULocalizationTarget* Target = nullptr;
	for (ULocalizationTarget* T : Set->TargetObjects)
	{
		if (T && T->Settings.Name == TEXT("Game")) { Target = T; break; }
	}
	const bool bNew = (Target == nullptr);
	if (bNew)
	{
		Target = NewObject<ULocalizationTarget>(Set);
		Target->Settings.Name = TEXT("Game");
		Set->TargetObjects.Add(Target);
	}
	FLocalizationTargetSettings& S = Target->Settings;

	// C++ text: LOCTEXT / NSLOCTEXT in the game module only (the editor module has no player text).
	S.GatherFromTextFiles.IsEnabled = true;
	S.GatherFromTextFiles.SearchDirectories.Reset();
	{
		FGatherTextSearchDirectory Dir;
		Dir.PathRoot = ELocalizationGatherPathRoot::Project;
		Dir.Path = TEXT("Source/DeathlessLands");
		S.GatherFromTextFiles.SearchDirectories.Add(Dir);
	}
	S.GatherFromTextFiles.FileExtensions.Reset();
	for (const TCHAR* Ext : { TEXT("*.h"), TEXT("*.cpp"), TEXT("*.inl") })
	{
		FGatherTextFileExtension E;
		E.Pattern = Ext;
		S.GatherFromTextFiles.FileExtensions.Add(E);
	}
	S.GatherFromTextFiles.ShouldGatherFromEditorOnlyData = false;

	// Assets: DataTables (FText fields), WBP layouts, everything under Content/ except the localization output.
	S.GatherFromPackages.IsEnabled = true;
	S.GatherFromPackages.IncludePathWildcards.Reset();
	{
		FGatherTextIncludePath Inc;
		Inc.PathRoot = ELocalizationGatherPathRoot::Project;
		Inc.Pattern = TEXT("Content/*");
		S.GatherFromPackages.IncludePathWildcards.Add(Inc);
	}
	S.GatherFromPackages.ExcludePathWildcards.Reset();
	for (const TCHAR* Ex : { TEXT("Content/L10N/*"), TEXT("Content/Localization/*"), TEXT("Content/Developers/*"), TEXT("Content/Collections/*") })
	{
		FGatherTextExcludePath E;
		E.PathRoot = ELocalizationGatherPathRoot::Project;
		E.Pattern = Ex;
		S.GatherFromPackages.ExcludePathWildcards.Add(E);
	}
	S.GatherFromPackages.ShouldGatherFromEditorOnlyData = false;
	S.GatherFromMetaData.IsEnabled = false;

	S.SupportedCulturesStatistics.Reset();
	for (const FString& C : Cultures)
	{
		FCultureStatistics Stat;
		Stat.CultureName = C;
		S.SupportedCulturesStatistics.Add(Stat);
	}
	S.NativeCultureIndex = 0;
	// Validation stays on: a broken {0} in a translation fails the compile step loudly instead of showing garbage.
	S.CompileSettings.SkipSourceCheck = false;
	S.CompileSettings.ValidateFormatPatterns = true;
	S.CompileSettings.ValidateSafeWhitespace = false;

	// Persist the target the way the Localization Dashboard does (DefaultEditor.ini GameTargetsSettings).
	FPropertyChangedEvent Changed(FindFProperty<FProperty>(ULocalizationTargetSet::StaticClass(), TEXT("TargetObjects")));
	Set->PostEditChangeProperty(Changed);

	LocalizationConfigurationScript::GenerateAllConfigFiles(Target);
	for (const FString& Path : LocalizationConfigurationScript::GetConfigPaths(Target))
	{
		UE_LOG(LogDLLocSetup, Display, TEXT("Config: %s%s"), *Path, FPaths::FileExists(Path) ? TEXT("") : TEXT("  (MISSING)"));
	}
	UE_LOG(LogDLLocSetup, Display, TEXT("Target 'Game' %s: cultures %s, data in %s"), bNew ? TEXT("created") : TEXT("updated"),
		*FString::Join(Cultures, TEXT(",")), *LocalizationConfigurationScript::GetDataDirectory(Target));
	UE_LOG(LogDLLocSetup, Display, TEXT("PO for sk: %s"), *LocalizationConfigurationScript::GetDefaultPOPath(Target, TEXT("sk")));
	return 0;
}
