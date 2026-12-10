// DeathlessLands - hud_round2. See header.
#include "UI/DLInterfaceScale.h"

#include "Engine/UserInterfaceSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLUIScale, Log, All);

namespace DLInterfaceScalePrivate
{
	static float GApplied = 1.f;
	static float GProjectScale = -1.f;   // ApplicationScale from the project settings, remembered before the first change

	static float Clamp(float S)
	{
		return FMath::Clamp(FMath::IsFinite(S) ? S : UDLInterfaceScale::DefaultScale, UDLInterfaceScale::MinScale, UDLInterfaceScale::MaxScale);
	}

	static FAutoConsoleCommand CmdUIScale(TEXT("DL.UIScale"),
		TEXT("DL.UIScale <0.5..1.3> - interface size for this run (hud_round2). DL.UIScale save <x> also stores it."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() == 0)
			{
				UE_LOG(LogDLUIScale, Display, TEXT("Interface size: applied %.2f, saved %.2f"), UDLInterfaceScale::GetApplied(), UDLInterfaceScale::GetSaved());
				return;
			}
			const bool bSave = Args[0].Equals(TEXT("save"), ESearchCase::IgnoreCase);
			const float V = FCString::Atof(*Args[bSave && Args.Num() > 1 ? 1 : 0]);
			if (bSave) { UDLInterfaceScale::SetAndSave(V); } else { UDLInterfaceScale::Apply(V); }
		}));
}

void UDLInterfaceScale::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	float Scale = GetSaved();
	FParse::Value(FCommandLine::Get(), TEXT("DLUIScale="), Scale);
	Apply(Scale);
}

float UDLInterfaceScale::GetSaved()
{
	return DLInterfaceScalePrivate::Clamp(GetDefault<UDLInterfaceScale>()->InterfaceScale);
}

float UDLInterfaceScale::GetApplied()
{
	return DLInterfaceScalePrivate::GApplied;
}

void UDLInterfaceScale::SetAndSave(float Scale)
{
	UDLInterfaceScale* CDO = GetMutableDefault<UDLInterfaceScale>();
	CDO->InterfaceScale = DLInterfaceScalePrivate::Clamp(Scale);
	CDO->SaveConfig();
	Apply(CDO->InterfaceScale);
}

void UDLInterfaceScale::Apply(float Scale)
{
	using namespace DLInterfaceScalePrivate;
	if (GIsEditor || IsRunningDedicatedServer())
	{
		GApplied = 1.f;   // PIE and the editor keep the project scale; a server has no UI
		return;
	}
	UUserInterfaceSettings* UI = GetMutableDefault<UUserInterfaceSettings>();
	if (GProjectScale < 0.f)
	{
		GProjectScale = UI->ApplicationScale > 0.f ? UI->ApplicationScale : 1.f;
	}
	GApplied = Clamp(Scale);
	UI->ApplicationScale = GProjectScale * GApplied;
	// The game layer reads the DPI scale every frame; invalidate so cached layouts (prepass sizes) follow at once.
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().InvalidateAllWidgets(false);
	}
	UE_LOG(LogDLUIScale, Log, TEXT("Interface size %.0f %% (ApplicationScale %.3f)"), GApplied * 100.f, UI->ApplicationScale);
}
