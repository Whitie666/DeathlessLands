// g3 (settings menu, R5 gap pass, 6 Dec 2026): the Settings page tabs of the Slate menu.
//   Video      : the existing rows (SDLMenu.cpp) + anti-aliasing method (TSR / DLSS / DLAA / FSR Native AA), sharpening,
//                frame generation, Reflex / Anti-Lag 2, hair, HW ray tracing, HDR toggle and HDR calibration.
//   Audio      : UDLAudioUserSettings (six volumes, toggles, hero voice set, output device), ApplyAndSave.
//   Social     : UDLOnlineUserSettings toggles, Save + UDLDiscordPresenceSubsystem::RefreshFromUserSettings, Link Discord.
//   Keyboard   : mouse / gameplay input options + UDLKeybindSubsystem rows (rebind, conflicts with swap / replace,
//                unbind, reset row, reset page). Saved to DeathlessInput.ini right after each change.
//   Controller : prompt style, confirm/back swap, sticks, vibration + the controller keybind rows.
// Also the first-launch "Preparing shaders" screen driven by UDLShaderWarmupSubsystem (Perf/).
// Everything is built in C++: no WBP is needed.

#include "UI/SDLMenu.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "UI/DLRoyalSlateStyle.h"   // royal_ui_wire
#include "UI/DLMenuAudioDeviceQuery.h"
#include "Game/DLPlayerController.h"
#include "Settings/DLGameUserSettings.h"
#include "Settings/DLUpscalerLibrary.h"
#include "UI/DLInterfaceScale.h"   // hud_round2
#include "HUD/DLHUDSubsystem.h"     // hud_round2
#include "Input/DLKeybindSubsystem.h"
#include "Input/DLInputSettings.h"
#include "Input/DLInputDeviceSubsystem.h"
#include "Audio/DLAudioUserSettings.h"
#include "Audio/DLSoundLibrary.h"
#include "VFX/DLHitImpact.h"   // hit_impacts
#include "Online/DLOnlineSettings.h"
#include "Online/DLDiscordPresenceSubsystem.h"
#include "Perf/DLShaderWarmupSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Layout/SSpacer.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "DLMenuSettingsTabs"

// File-local helpers: prefixed with the file name (unity build).
namespace SDLMenuSettingsTabsLocal
{
	// royal_ui_wire: Royal palette (UI/DLRoyalSlateStyle.h); Bronze is the purple ring colour now.
	const FLinearColor Gold = DLRoyalSlate::GoldBright();
	const FLinearColor Parchment = DLRoyalSlate::Parchment();
	const FLinearColor Dim = DLRoyalSlate::Dim();
	const FLinearColor Bronze = DLRoyalSlate::Purple();
	const FLinearColor Warn(0.95f, 0.35f, 0.25f, 1.f);
	const FLinearColor Good(0.5f, 0.9f, 0.55f, 1.f);

	const FButtonStyle& SmallButtonStyle() { return DLRoyalSlate::SmallButton(); }   // royal_ui_wire

	const FSlateBrush* White()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return &Brush;
	}

	const FSlateBrush* Panel() { return DLRoyalSlate::Panel(); }   // royal_ui_wire

	FSlateFontInfo Font(int32 Size, bool bBold = true, int32 LetterSpacing = 0)
	{
		FSlateFontInfo Info = DLRoyalSlate::DefaultFontStyle(bBold ? "Bold" : "Regular", Size);
		Info.LetterSpacing = LetterSpacing;
		return Info;
	}

	/** "0%", "5%" ... "100%". */
	TArray<FString> PercentChoices(int32 Step)
	{
		TArray<FString> Out;
		for (int32 P = 0; P <= 100; P += Step)
		{
			Out.Add(FString::Printf(TEXT("%d%%"), P));
		}
		return Out;
	}

	int32 PercentIndex(float Value01, int32 Step)
	{
		return FMath::Clamp(FMath::RoundToInt(Value01 * 100.f / Step), 0, 100 / Step);
	}

	/** Index of the entry closest to Value. */
	int32 ClosestIndex(const TArray<float>& Values, float Value)
	{
		int32 Best = 0;
		for (int32 i = 1; i < Values.Num(); ++i)
		{
			if (FMath::Abs(Values[i] - Value) < FMath::Abs(Values[Best] - Value))
			{
				Best = i;
			}
		}
		return Best;
	}

	/** FString::Printf needs a literal format, so the decimals are picked here. */
	TArray<FString> FloatChoices(const TArray<float>& Values, int32 Decimals, const TCHAR* Suffix = TEXT(""))
	{
		TArray<FString> Out;
		for (float V : Values)
		{
			FString Text = Decimals <= 0 ? FString::Printf(TEXT("%.0f"), V) : (Decimals == 1 ? FString::Printf(TEXT("%.1f"), V) : FString::Printf(TEXT("%.2f"), V));
			Out.Add(Text + Suffix);
		}
		return Out;
	}

	const TArray<float>& HDRPeakValues()       { static const TArray<float> V = { 400.f, 600.f, 800.f, 1000.f, 1200.f, 1500.f, 2000.f, 3000.f, 4000.f }; return V; }
	const TArray<float>& HDRPaperWhiteValues() { static const TArray<float> V = { 80.f, 100.f, 120.f, 150.f, 180.f, 200.f, 250.f, 300.f, 400.f, 500.f }; return V; }
	const TArray<float>& HDRBlackValues()      { static const TArray<float> V = { -4.f, -3.5f, -3.f, -2.5f, -2.f, -1.5f, -1.f }; return V; }
	const TArray<float>& HDRUIValues()         { static const TArray<float> V = { 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f }; return V; }
	const TArray<float>& StickValues()         { static const TArray<float> V = { 0.05f, 0.08f, 0.10f, 0.12f, 0.15f, 0.20f, 0.25f, 0.30f, 0.40f }; return V; }
	const TArray<float>& SensitivityValues()   { static const TArray<float> V = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f }; return V; }
	const TArray<float>& PadSensValues()       { static const TArray<float> V = { 0.1f, 0.25f, 0.5f, 0.75f, 0.8f, 1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f }; return V; }
	const TArray<float>& TriggerValues()       { static const TArray<float> V = { 0.1f, 0.2f, 0.3f, 0.35f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f }; return V; }

	const TArray<FString>& OffOn() { static const TArray<FString> V = { TEXT("Off"), TEXT("On") }; return V; }

	FText KeyText(const FKey& Key, const UDLInputDeviceSubsystem* Devices)
	{
		if (!Key.IsValid())
		{
			return LOCTEXT("UnboundKey", "-");
		}
		if (Devices)
		{
			const FText Label = Devices->GetKeyLabel(Key);
			if (!Label.IsEmpty())
			{
				return Label;
			}
		}
		return Key.GetDisplayName(false);
	}
}

namespace SDLMT = SDLMenuSettingsTabsLocal;	// no "using namespace": the unity build would leak these short names

// ===================== small helpers =====================

SDLMenu::~SDLMenu()
{
	if (AudioDeviceQuery && UObjectInitialized())
	{
		AudioDeviceQuery->OnDevices = nullptr;	// a late device list must not touch this (dead) menu
		AudioDeviceQuery->RemoveFromRoot();
	}
	AudioDeviceQuery = nullptr;
	if (bWarmupScreenUp)
	{
		if (UDLShaderWarmupSubsystem* Warmup = WarmupSubsystem.Get())
		{
			Warmup->SetLoadingScreenUp(false);
		}
	}
}

void SDLMenu::PlayMenuSound(FName Slot) const
{
	if (Owner.IsValid())
	{
		UDLSoundLibrary::PlayUISound(Owner.Get(), Slot);
	}
}

UDLKeybindSubsystem* SDLMenu::GetKeybinds() const
{
	const ULocalPlayer* LP = Owner.IsValid() ? Owner->GetLocalPlayer() : nullptr;
	return LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
}

TSharedRef<SWidget> SDLMenu::SmallButton(const FText& Label, FOnClicked OnClicked, float MinWidth)
{
	return SNew(SBox)
		.MinDesiredWidth(MinWidth)
		.Padding(FMargin(3.f, 2.f))
		[
			SNew(SButton)
			.ButtonStyle(&SDLMT::SmallButtonStyle())
			.ContentPadding(FMargin(10.f, 4.f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([this, OnClicked]() { PlayMenuSound(TEXT("UI.Click")); return OnClicked.IsBound() ? OnClicked.Execute() : FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(SDLMT::Font(11, true, 60))
				.ColorAndOpacity(SDLMT::Parchment)
			]
		];
}

TSharedRef<SWidget> SDLMenu::BuildOptionList(const TArray<TSharedPtr<FDLMenuOption>>& Options)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (const TSharedPtr<FDLMenuOption>& Option : Options)
	{
		Box->AddSlot().AutoHeight()[ OptionRow(Option) ];
	}
	return Box;
}

// ===================== options =====================

void SDLMenu::BuildExtraOptions()
{
	// ---------------- Video: anti-aliasing method, sharpening, frame generation, low latency ----------------
	if (UDLGameUserSettings* DL = UDLGameUserSettings::GetDLGameUserSettings())
	{
		const FDLGraphicsCapabilities Caps = UDLUpscalerLibrary::GetCapabilities();

		// Anti-aliasing method. DLAA = DLSS with Upscaling "Native"; FSR Native AA = FSR with Upscaling "Native".
		TArray<EDLAntiAliasing> Methods = { EDLAntiAliasing::Off, EDLAntiAliasing::FXAA, EDLAntiAliasing::TAA, EDLAntiAliasing::TSR };
		TArray<FString> MethodNames = { TEXT("Off"), TEXT("FXAA"), TEXT("TAA"), TEXT("TSR (Unreal)") };
		if (Caps.bDLSS)
		{
			Methods.Add(EDLAntiAliasing::DLSS);
			MethodNames.Add(Caps.bDLAA ? TEXT("NVIDIA DLSS / DLAA") : TEXT("NVIDIA DLSS"));
		}
		if (Caps.bFSR)
		{
			Methods.Add(EDLAntiAliasing::FSR);
			MethodNames.Add(TEXT("AMD FSR 4"));
		}
		const int32 MethodIndex = Methods.IndexOfByKey(DL->GetAntiAliasing());
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Anti-aliasing method"), MethodNames, MethodIndex < 0 ? 3 : MethodIndex,
			[Methods](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetAntiAliasing(Methods.IsValidIndex(Index) ? Methods[Index] : EDLAntiAliasing::TSR); } }));

		AdvancedGraphicsOptions.Add(AddOption(TEXT("Sharpening"), SDLMT::PercentChoices(10), SDLMT::PercentIndex(DL->GetSharpening(), 10),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetSharpening(Index * 0.1f); } }));

		// Frame generation: only what this PC can run (SanitizeForCapabilities clamps again on apply).
		TArray<EDLFrameGeneration> FrameGens = { EDLFrameGeneration::Off };
		TArray<FString> FrameGenNames = { TEXT("Off") };
		if (Caps.bDLSSFrameGen || Caps.bFSRFrameGen)
		{
			FrameGens.Add(EDLFrameGeneration::X2);
			FrameGenNames.Add(TEXT("On (2x)"));
		}
		if (Caps.bDLSSFrameGen && Caps.DLSSMaxFrameGenMultiplier >= 3)
		{
			FrameGens.Add(EDLFrameGeneration::X3);
			FrameGenNames.Add(TEXT("3x (DLSS only)"));
		}
		if (Caps.bDLSSFrameGen && Caps.DLSSMaxFrameGenMultiplier >= 4)
		{
			FrameGens.Add(EDLFrameGeneration::X4);
			FrameGenNames.Add(TEXT("4x (DLSS only)"));
		}
		if (FrameGens.Num() == 1)
		{
			FrameGenNames[0] = TEXT("Off (not supported)");
		}
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Frame generation"), FrameGenNames, FMath::Max(0, FrameGens.IndexOfByKey(DL->GetFrameGeneration())),
			[FrameGens](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetFrameGeneration(FrameGens.IsValidIndex(Index) ? FrameGens[Index] : EDLFrameGeneration::Off); } }));

		// Low latency: NVIDIA Reflex or AMD Anti-Lag 2.
		TArray<EDLLowLatency> Latencies = { EDLLowLatency::Off };
		TArray<FString> LatencyNames = { TEXT("Off") };
		if (Caps.bReflex || Caps.bAntiLag2)
		{
			Latencies.Add(EDLLowLatency::On);
			LatencyNames.Add(Caps.bReflex ? TEXT("NVIDIA Reflex") : TEXT("AMD Anti-Lag 2"));
		}
		if (Caps.bReflex)
		{
			Latencies.Add(EDLLowLatency::Boost);
			LatencyNames.Add(TEXT("Reflex + Boost"));
		}
		if (Latencies.Num() == 1)
		{
			LatencyNames[0] = TEXT("Off (not supported)");
		}
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Low latency"), LatencyNames, FMath::Max(0, Latencies.IndexOfByKey(DL->GetLowLatency())),
			[Latencies](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetLowLatency(Latencies.IsValidIndex(Index) ? Latencies[Index] : EDLLowLatency::Off); } }));

		AdvancedGraphicsOptions.Add(AddOption(TEXT("Hair"), { TEXT("Cards"), TEXT("Strands: my hero"), TEXT("Strands: party") }, FMath::Clamp((int32)DL->GetHairQuality(), 0, 2),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHairQuality((EDLHairQuality)FMath::Clamp(Index, 0, 2)); } }));
		if (Caps.bHardwareRayTracing)
		{
			AdvancedGraphicsOptions.Add(AddOption(TEXT("Hardware ray tracing"), SDLMT::OffOn(), DL->GetHardwareRayTracing() ? 1 : 0,
				[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHardwareRayTracing(Index == 1); } }));
		}
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Menu background blur"), SDLMT::OffOn(), DL->GetUIBackgroundBlur() ? 1 : 0,
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetUIBackgroundBlur(Index == 1); } }));

		// hit_impacts: blood / sparks / dust on hit. Low effect quality caps Full to Low by itself.
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Hit effects"), { TEXT("Off"), TEXT("Low"), TEXT("Full") }, FDLHitImpactUser::GetLevel(),
			[](int32 Index) { FDLHitImpactUser::SetLevel(Index); }));
		AdvancedGraphicsOptions.Add(AddOption(TEXT("Blood and gore"), SDLMT::OffOn(), FDLHitImpactUser::GetGore() ? 1 : 0,
			[](int32 Index) { FDLHitImpactUser::SetGore(Index == 1); }));

		// hud_round2: one size for the whole interface (default 70 %, Whitie 8 Dec); the minimap keeps its own size.
		{
			TArray<float> Sizes;
			for (int32 P = 50; P <= 130; P += 5) { Sizes.Add(P / 100.f); }
			TArray<FString> SizeNames;
			for (float V : Sizes) { SizeNames.Add(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(V * 100.f))); }
			TWeakObjectPtr<ADLPlayerController> WeakPC = Owner;
			AdvancedGraphicsOptions.Add(AddOption(TEXT("Interface size"), SizeNames, SDLMT::ClosestIndex(Sizes, UDLInterfaceScale::GetSaved()),
				[Sizes, WeakPC](int32 Index)
				{
					const float V = Sizes.IsValidIndex(Index) ? Sizes[Index] : UDLInterfaceScale::DefaultScale;
					if (FMath::IsNearlyEqual(V, UDLInterfaceScale::GetSaved()) && FMath::IsNearlyEqual(UDLInterfaceScale::GetApplied(), V)) { return; }
					UDLInterfaceScale::SetAndSave(V);
					if (UDLHUDSubsystem* HUDSub = WeakPC.IsValid() ? UDLHUDSubsystem::Get(WeakPC.Get()) : nullptr) { HUDSub->ReloadLayout(); }   // minimap re-cancels the new size
				}));
		}

		// ---------------- HDR ----------------
		if (DL->IsHDRSupported())
		{
			HDROptions.Add(AddOption(TEXT("HDR"), SDLMT::OffOn(), DL->GetHDREnabled() ? 1 : 0,
				[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetDLHDREnabled(Index == 1); } }));
		}
		else
		{
			HDROptions.Add(AddOption(TEXT("HDR"), { TEXT("Not supported by this display") }, 0, [](int32) {}));
		}
		HDRPeakOption = AddOption(TEXT("HDR peak brightness"), SDLMT::FloatChoices(SDLMT::HDRPeakValues(), 0, TEXT(" nits")), SDLMT::ClosestIndex(SDLMT::HDRPeakValues(), (float)DL->GetHDRPeakNits()),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHDRPeakNits(FMath::RoundToInt(SDLMT::HDRPeakValues()[FMath::Clamp(Index, 0, SDLMT::HDRPeakValues().Num() - 1)])); } });
		HDRPaperWhiteOption = AddOption(TEXT("HDR paper white (scene brightness)"), SDLMT::FloatChoices(SDLMT::HDRPaperWhiteValues(), 0, TEXT(" nits")), SDLMT::ClosestIndex(SDLMT::HDRPaperWhiteValues(), (float)DL->GetHDRScenePaperWhiteNits()),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHDRScenePaperWhiteNits(FMath::RoundToInt(SDLMT::HDRPaperWhiteValues()[FMath::Clamp(Index, 0, SDLMT::HDRPaperWhiteValues().Num() - 1)])); } });
		HDRBlackOption = AddOption(TEXT("HDR black level"), SDLMT::FloatChoices(SDLMT::HDRBlackValues(), 1), SDLMT::ClosestIndex(SDLMT::HDRBlackValues(), DL->GetHDRBlackLevel()),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHDRBlackLevel(SDLMT::HDRBlackValues()[FMath::Clamp(Index, 0, SDLMT::HDRBlackValues().Num() - 1)]); } });
		HDRUIOption = AddOption(TEXT("HDR interface brightness"), SDLMT::FloatChoices(SDLMT::HDRUIValues(), 1), SDLMT::ClosestIndex(SDLMT::HDRUIValues(), DL->GetHDRUIBrightness()),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetHDRUIBrightness(SDLMT::HDRUIValues()[FMath::Clamp(Index, 0, SDLMT::HDRUIValues().Num() - 1)]); } });
		HDROptions.Add(HDRPeakOption);
		HDROptions.Add(HDRPaperWhiteOption);
		HDROptions.Add(HDRBlackOption);
		HDROptions.Add(HDRUIOption);
	}

	// ---------------- Audio ----------------
	if (UDLAudioUserSettings* A = UDLAudioUserSettings::GetAudioUserSettings())
	{
		TWeakObjectPtr<ADLPlayerController> WeakOwner = Owner;
		auto AddVolume = [this, WeakOwner](const TCHAR* Label, float UDLAudioUserSettings::* Member)
		{
			UDLAudioUserSettings* S = UDLAudioUserSettings::GetAudioUserSettings();
			TSharedPtr<FDLMenuOption> Option = AddOption(Label, SDLMT::PercentChoices(5), SDLMT::PercentIndex(S->*Member, 5),
				[Member](int32 Index) { UDLAudioUserSettings::GetAudioUserSettings()->*Member = Index * 0.05f; });
			// Live preview while stepping (saved only on Apply).
			Option->OnChanged = [Member, WeakOwner](int32 Index)
			{
				UDLAudioUserSettings* Live = UDLAudioUserSettings::GetAudioUserSettings();
				Live->*Member = Index * 0.05f;
				if (WeakOwner.IsValid())
				{
					Live->Apply(WeakOwner.Get());
				}
			};
			AudioOptions.Add(Option);
		};
		AddVolume(TEXT("Master volume"), &UDLAudioUserSettings::Master);
		AddVolume(TEXT("Music"), &UDLAudioUserSettings::Music);
		AddVolume(TEXT("Effects"), &UDLAudioUserSettings::Effects);
		AddVolume(TEXT("Voices"), &UDLAudioUserSettings::Voice);
		AddVolume(TEXT("Ambience"), &UDLAudioUserSettings::Ambience);
		AddVolume(TEXT("Interface"), &UDLAudioUserSettings::UI);

		auto AddToggle = [this](const TCHAR* Label, bool UDLAudioUserSettings::* Member)
		{
			AudioOptions.Add(AddOption(Label, SDLMT::OffOn(), (UDLAudioUserSettings::GetAudioUserSettings()->*Member) ? 1 : 0,
				[Member](int32 Index) { UDLAudioUserSettings::GetAudioUserSettings()->*Member = (Index == 1); }));
		};
		AddToggle(TEXT("Mute when the game is in the background"), &UDLAudioUserSettings::bMuteInBackground);
		AddToggle(TEXT("Combat music"), &UDLAudioUserSettings::bCombatMusic);
		AddToggle(TEXT("Hit-confirm sound"), &UDLAudioUserSettings::bHitConfirm);
		AddToggle(TEXT("Low-health heartbeat"), &UDLAudioUserSettings::bLowHealthHeartbeat);

		// Female / Male comes from the hero's body (IDLAudioActorInterface on ADLHeroCharacter, chosen in the creator);
		// this row only decides whether your own hero speaks. "None" is read by the voice watcher and the anim notifies.
		AudioOptions.Add(AddOption(TEXT("Hero voice"), { TEXT("Character default"), TEXT("None") }, A->DefaultHeroVoice == TEXT("None") ? 1 : 0,
			[](int32 Index)
			{
				UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
				if (Index == 1) { U->DefaultHeroVoice = TEXT("None"); }
				else if (U->DefaultHeroVoice == TEXT("None")) { U->DefaultHeroVoice = TEXT("Female"); }
			}));

		// Output device: "System default" first; the list arrives asynchronously from the audio mixer.
		// Seeded with the saved device so APPLY before the list arrives (or with the device unplugged) keeps it.
		AudioDeviceIds = { FString() };
		const FString SavedDevice = A->OutputDeviceId;
		TArray<FString> DeviceChoices = { TEXT("System default") };
		if (!SavedDevice.IsEmpty())
		{
			DeviceChoices.Add(TEXT("Saved device"));
			AudioDeviceIds.Add(SavedDevice);
		}
		AudioDeviceOption = AddOption(TEXT("Output device"), DeviceChoices, SavedDevice.IsEmpty() ? 0 : 1, [](int32) {});
		AudioDeviceOption->Apply = [this](int32 Index)
		{
			UDLAudioUserSettings* S = UDLAudioUserSettings::GetAudioUserSettings();
			const FString Wanted = AudioDeviceIds.IsValidIndex(Index) ? AudioDeviceIds[Index] : FString();
			if (Wanted != S->OutputDeviceId && Owner.IsValid())
			{
				S->SetOutputDevice(Owner.Get(), Wanted);
			}
		};
		AudioOptions.Add(AudioDeviceOption);
		if (Owner.IsValid())
		{
			AudioDeviceQuery = NewObject<UDLMenuAudioDeviceQuery>();
			AudioDeviceQuery->AddToRoot();
			TWeakPtr<FDLMenuOption> WeakDeviceOption = AudioDeviceOption;
			TArray<FString>* IdsPtr = &AudioDeviceIds;	// lives as long as the menu; the query object dies with it
			AudioDeviceQuery->OnDevices = [WeakDeviceOption, IdsPtr](const TArray<FString>& Names, const TArray<FString>& Ids, int32 /*CurrentIndex*/)
			{
				TSharedPtr<FDLMenuOption> Option = WeakDeviceOption.Pin();
				if (!Option.IsValid())
				{
					return;
				}
				const FString Saved = UDLAudioUserSettings::GetAudioUserSettings()->OutputDeviceId;
				Option->Choices = { TEXT("System default") };
				*IdsPtr = { FString() };
				Option->Index = 0;
				bool bSavedFound = false;
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					Option->Choices.Add(Names.IsValidIndex(i) ? Names[i] : Ids[i]);
					IdsPtr->Add(Ids[i]);
					if (!Saved.IsEmpty() && Ids[i] == Saved)
					{
						Option->Index = IdsPtr->Num() - 1;
						bSavedFound = true;
					}
				}
				if (!Saved.IsEmpty() && !bSavedFound)
				{
					Option->Choices.Add(TEXT("Saved device (not connected)"));
					IdsPtr->Add(Saved);
					Option->Index = IdsPtr->Num() - 1;
				}
			};
			AudioDeviceQuery->Start(Owner.Get());
		}
	}

	// ---------------- Social ----------------
	{
		auto AddSocial = [this](const TCHAR* Label, bool UDLOnlineUserSettings::* Member)
		{
			SocialOptions.Add(AddOption(Label, SDLMT::OffOn(), (UDLOnlineUserSettings::Get()->*Member) ? 1 : 0,
				[Member](int32 Index) { UDLOnlineUserSettings::Get()->*Member = (Index == 1); }));
		};
		AddSocial(TEXT("Show my activity on Discord"), &UDLOnlineUserSettings::bShowDiscordActivity);
		AddSocial(TEXT("Show zone and level on Discord"), &UDLOnlineUserSettings::bShowDiscordDetails);
		AddSocial(TEXT("Let Discord friends join my party"), &UDLOnlineUserSettings::bAllowDiscordJoin);
		AddSocial(TEXT("Sign in to Epic automatically"), &UDLOnlineUserSettings::bAutoLoginEpic);
	}

	// ---------------- Keyboard & mouse / Controller options (DeathlessInput.ini) ----------------
	{
		auto AddInputFloat = [this](TArray<TSharedPtr<FDLMenuOption>>& List, const TCHAR* Label, float UDLInputSettings::* Member, const TArray<float>& Values, int32 Decimals)
		{
			List.Add(AddOption(Label, SDLMT::FloatChoices(Values, Decimals), SDLMT::ClosestIndex(Values, UDLInputSettings::Get()->*Member),
				[Member, Values](int32 Index) { UDLInputSettings::Get()->*Member = Values[FMath::Clamp(Index, 0, Values.Num() - 1)]; }));
		};
		auto AddInputBool = [this](TArray<TSharedPtr<FDLMenuOption>>& List, const TCHAR* Label, bool UDLInputSettings::* Member)
		{
			List.Add(AddOption(Label, SDLMT::OffOn(), (UDLInputSettings::Get()->*Member) ? 1 : 0,
				[Member](int32 Index) { UDLInputSettings::Get()->*Member = (Index == 1); }));
		};

		AddInputFloat(KeyboardOptions, TEXT("Mouse sensitivity"), &UDLInputSettings::MouseSensitivity, SDLMT::SensitivityValues(), 2);
		AddInputBool(KeyboardOptions, TEXT("Invert mouse Y"), &UDLInputSettings::bInvertMouseY);
		AddInputBool(KeyboardOptions, TEXT("Toggle sprint (instead of hold)"), &UDLInputSettings::bToggleSprint);
		AddInputBool(KeyboardOptions, TEXT("Double-tap to dodge"), &UDLInputSettings::bDoubleTapDodge);

		ControllerOptions.Add(AddOption(TEXT("Button prompts"), { TEXT("Automatic (follow the pad)"), TEXT("Xbox"), TEXT("PlayStation"), TEXT("Nintendo Switch"), TEXT("Generic") },
			FMath::Clamp((int32)UDLInputSettings::Get()->PromptStyle, 0, 4),
			[](int32 Index) { UDLInputSettings::Get()->PromptStyle = (EDLPromptStyle)FMath::Clamp(Index, 0, 4); }));
		ControllerOptions.Add(AddOption(TEXT("Confirm / back buttons"), { TEXT("Bottom confirms (Xbox / PlayStation)"), TEXT("Right confirms (Nintendo)") },
			UDLInputSettings::Get()->bSwapConfirmBack ? 1 : 0,
			[](int32 Index) { UDLInputSettings::Get()->bSwapConfirmBack = (Index == 1); }));
		AddInputFloat(ControllerOptions, TEXT("Look sensitivity (horizontal)"), &UDLInputSettings::GamepadLookSensitivityX, SDLMT::PadSensValues(), 2);
		AddInputFloat(ControllerOptions, TEXT("Look sensitivity (vertical)"), &UDLInputSettings::GamepadLookSensitivityY, SDLMT::PadSensValues(), 2);
		AddInputBool(ControllerOptions, TEXT("Invert look Y"), &UDLInputSettings::bInvertGamepadY);
		AddInputFloat(ControllerOptions, TEXT("Left stick dead zone"), &UDLInputSettings::LeftStickDeadZone, SDLMT::StickValues(), 2);
		AddInputFloat(ControllerOptions, TEXT("Right stick dead zone"), &UDLInputSettings::RightStickDeadZone, SDLMT::StickValues(), 2);
		AddInputFloat(ControllerOptions, TEXT("Trigger threshold"), &UDLInputSettings::TriggerThreshold, SDLMT::TriggerValues(), 2);
		AddInputBool(ControllerOptions, TEXT("Vibration"), &UDLInputSettings::bVibration);
		ControllerOptions.Add(AddOption(TEXT("Vibration strength"), SDLMT::PercentChoices(10), SDLMT::PercentIndex(UDLInputSettings::Get()->VibrationStrength, 10),
			[](int32 Index) { UDLInputSettings::Get()->VibrationStrength = Index * 0.1f; }));
		AddInputBool(ControllerOptions, TEXT("Tap LB / LT to switch skill layers"), &UDLInputSettings::bToggleSkillLayers);
	}
}

void SDLMenu::ApplyExtraGraphicsOptions()
{
	SettingsStatus = FText::GetEmpty();
	for (const TSharedPtr<FDLMenuOption>& Option : AdvancedGraphicsOptions) { Option->Apply(Option->Index); }
	for (const TSharedPtr<FDLMenuOption>& Option : HDROptions)              { Option->Apply(Option->Index); }
	if (UDLGameUserSettings* DL = UDLGameUserSettings::GetDLGameUserSettings())
	{
		DL->RefreshPresetLabel();
	}
}

void SDLMenu::ApplyExtraOtherOptions()
{
	// Audio
	for (const TSharedPtr<FDLMenuOption>& Option : AudioOptions) { Option->Apply(Option->Index); }
	if (Owner.IsValid())
	{
		UDLAudioUserSettings::GetAudioUserSettings()->ApplyAndSave(Owner.Get());
	}

	// Social
	for (const TSharedPtr<FDLMenuOption>& Option : SocialOptions) { Option->Apply(Option->Index); }
	UDLOnlineUserSettings::Get()->Save();
	const ULocalPlayer* LP = Owner.IsValid() ? Owner->GetLocalPlayer() : nullptr;
	if (UDLDiscordPresenceSubsystem* Discord = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr)
	{
		Discord->RefreshFromUserSettings();
	}

	// Keyboard / controller options (keys themselves are saved as soon as they change)
	for (const TSharedPtr<FDLMenuOption>& Option : KeyboardOptions)   { Option->Apply(Option->Index); }
	for (const TSharedPtr<FDLMenuOption>& Option : ControllerOptions) { Option->Apply(Option->Index); }
	UDLInputSettings::Get()->Save();
	if (UDLInputDeviceSubsystem* Devices = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr)
	{
		Devices->ApplyControllerOptions();
		if (Owner.IsValid())
		{
			Devices->ApplyToController(Owner.Get());
		}
	}

	if (const UDLGameUserSettings* DL = UDLGameUserSettings::GetDLGameUserSettings())
	{
		if (DL->IsRestartRequired())
		{
			SettingsStatus = LOCTEXT("AppliedRestart", "Settings saved. Restart the game for frame generation / ray tracing to take full effect.");
		}
	}
}

// ===================== tabs =====================

void SDLMenu::ShowSettingsTab(EDLSettingsTab Tab)
{
	if (SettingsTabSwitcher.IsValid())
	{
		SettingsTabSwitcher->SetActiveWidgetIndex((int32)Tab);
	}
	if (Tab == EDLSettingsTab::Keyboard)   { RefreshKeybindRows(false); }
	if (Tab == EDLSettingsTab::Controller) { RefreshKeybindRows(true); }
	KeybindStatus = FText::GetEmpty();
	PlayMenuSound(TEXT("UI.Tab"));
}

TSharedRef<SWidget> SDLMenu::BuildSettingsTabs(const TSharedRef<SWidget>& VideoRows)
{
	auto Scroll = [](const TSharedRef<SWidget>& Inner) -> TSharedRef<SWidget>
	{
		return SNew(SBox).MaxDesiredHeight(520.f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 14.f, 0.f))
				[
					Inner
				]
			];
	};

	TSharedRef<SHorizontalBox> TabBar = SNew(SHorizontalBox);
	auto AddTab = [this, &TabBar](const FText& Label, EDLSettingsTab Tab)
	{
		TabBar->AddSlot().FillWidth(1.f).Padding(2.f, 0.f)
		[
			SNew(SButton)
			.ButtonStyle(&SDLMT::SmallButtonStyle())
			.ContentPadding(FMargin(8.f, 7.f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([this, Tab]() { ShowSettingsTab(Tab); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(SDLMT::Font(12, true, 120))
				.ColorAndOpacity_Lambda([this, Tab]()
				{
					const bool bActive = SettingsTabSwitcher.IsValid() && SettingsTabSwitcher->GetActiveWidgetIndex() == (int32)Tab;
					return FSlateColor(bActive ? SDLMT::Gold : SDLMT::Dim);
				})
			]
		];
	};
	AddTab(LOCTEXT("TabVideo", "VIDEO"), EDLSettingsTab::Video);
	AddTab(LOCTEXT("TabAudio", "AUDIO"), EDLSettingsTab::Audio);
	AddTab(LOCTEXT("TabSocial", "SOCIAL"), EDLSettingsTab::Social);
	AddTab(LOCTEXT("TabKeyboard", "KEYBOARD"), EDLSettingsTab::Keyboard);
	AddTab(LOCTEXT("TabController", "CONTROLLER"), EDLSettingsTab::Controller);

	TSharedRef<SWidget> Result = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			TabBar
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(SettingsTabSwitcher, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[ Scroll(VideoRows) ]
			+ SWidgetSwitcher::Slot()[ Scroll(BuildAudioTab()) ]
			+ SWidgetSwitcher::Slot()[ Scroll(BuildSocialTab()) ]
			+ SWidgetSwitcher::Slot()[ Scroll(BuildKeybindTab(false)) ]
			+ SWidgetSwitcher::Slot()[ Scroll(BuildKeybindTab(true)) ]
		];

	RefreshKeybindRows(false);
	RefreshKeybindRows(true);
	return Result;
}

TSharedRef<SWidget> SDLMenu::BuildVideoExtraRows()
{
	const FDLGraphicsCapabilities Caps = UDLUpscalerLibrary::GetCapabilities();
	const FString CapsLine = FString::Printf(TEXT("%s  |  DLSS %s  |  FSR %s  |  Frame gen %s  |  %s"),
		*Caps.GPUName,
		Caps.bDLSS ? (Caps.bDLAA ? TEXT("+ DLAA") : TEXT("yes")) : TEXT("no"),
		Caps.bFSR ? TEXT("yes") : TEXT("no"),
		Caps.bDLSSFrameGen ? *FString::Printf(TEXT("DLSS x%d"), Caps.DLSSMaxFrameGenMultiplier) : (Caps.bFSRFrameGen ? TEXT("FSR") : TEXT("no")),
		Caps.bReflex ? TEXT("Reflex") : (Caps.bAntiLag2 ? TEXT("Anti-Lag 2") : TEXT("no low latency")));

	// Calibration patches: near-black steps (black level: the first one should just vanish) and a paper-white patch.
	TSharedRef<SHorizontalBox> Patches = SNew(SHorizontalBox);
	const float Steps[] = { 0.f, 0.002f, 0.005f, 0.01f, 0.02f, 0.05f, 0.18f, 1.f };
	for (float V : Steps)
	{
		Patches->AddSlot().FillWidth(1.f).Padding(1.f)
		[
			SNew(SBox).HeightOverride(26.f)
			[
				SNew(SImage).Image(SDLMT::White()).ColorAndOpacity(FLinearColor(V, V, V, 1.f))
			]
		];
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(LOCTEXT("AAHeader", "ANTI-ALIASING, FRAME GENERATION AND LATENCY")) ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildOptionList(AdvancedGraphicsOptions) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
		[
			SNew(STextBlock)
			.Text(DLLoc::T(CapsLine + TEXT("\nUpscaling \"Native\" = DLAA with DLSS, Native AA with FSR, 100 % with TSR.")))   // localization_sk
			.Font(SDLMT::Font(10, false))
			.ColorAndOpacity(SDLMT::Dim)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(LOCTEXT("HDRHeader", "HDR AND CALIBRATION")) ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildOptionList(HDROptions) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 2.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("HDRHelp", "Black level: lower it until the second patch is barely visible. Paper white: set it so the white patch is bright but comfortable. Changes apply with APPLY."))
			.Font(SDLMT::Font(10, false))
			.ColorAndOpacity(SDLMT::Dim)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)[ Patches ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 4.f)
		[
			SmallButton(LOCTEXT("ResetHDR", "RESET HDR CALIBRATION"), FOnClicked::CreateLambda([this]()
			{
				if (UDLGameUserSettings* DL = UDLGameUserSettings::GetDLGameUserSettings())
				{
					DL->ResetHDRCalibration();
					if (HDRPeakOption.IsValid())       { HDRPeakOption->Index = SDLMT::ClosestIndex(SDLMT::HDRPeakValues(), (float)DL->GetHDRPeakNits()); }
					if (HDRPaperWhiteOption.IsValid()) { HDRPaperWhiteOption->Index = SDLMT::ClosestIndex(SDLMT::HDRPaperWhiteValues(), (float)DL->GetHDRScenePaperWhiteNits()); }
					if (HDRBlackOption.IsValid())      { HDRBlackOption->Index = SDLMT::ClosestIndex(SDLMT::HDRBlackValues(), DL->GetHDRBlackLevel()); }
					if (HDRUIOption.IsValid())         { HDRUIOption->Index = SDLMT::ClosestIndex(SDLMT::HDRUIValues(), DL->GetHDRUIBrightness()); }
				}
				return FReply::Handled();
			}))
		];
}

TSharedRef<SWidget> SDLMenu::BuildAudioTab()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(LOCTEXT("AudioHeader", "AUDIO")) ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildOptionList(AudioOptions) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("AudioHelp", "Volumes are heard right away while you change them; APPLY saves them."))
			.Font(SDLMT::Font(10, false))
			.ColorAndOpacity(SDLMT::Dim)
		];
}

TSharedRef<SWidget> SDLMenu::BuildSocialTab()
{
	TWeakObjectPtr<ADLPlayerController> WeakOwner = Owner;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(LOCTEXT("SocialHeader", "DISCORD AND EPIC")) ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildOptionList(SocialOptions) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SmallButton(LOCTEXT("LinkDiscord", "LINK DISCORD ACCOUNT"), FOnClicked::CreateLambda([WeakOwner]()
				{
					const ULocalPlayer* LP = WeakOwner.IsValid() ? WeakOwner->GetLocalPlayer() : nullptr;
					if (UDLDiscordPresenceSubsystem* Discord = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr)
					{
						Discord->LinkDiscordAccount();
					}
					return FReply::Handled();
				}), 220.f)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(12.f, 0.f)
			[
				SNew(STextBlock)
				.Font(SDLMT::Font(10, false))
				.ColorAndOpacity(SDLMT::Dim)
				.Text_Lambda([WeakOwner]()
				{
					const ULocalPlayer* LP = WeakOwner.IsValid() ? WeakOwner->GetLocalPlayer() : nullptr;
					const UDLDiscordPresenceSubsystem* Discord = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr;
					if (!Discord)
					{
						return LOCTEXT("DiscordNone", "Discord is not available in this build.");
					}
					return Discord->IsDiscordAvailable()
						? LOCTEXT("DiscordOn", "Discord is running and connected.")
						: LOCTEXT("DiscordOff", "Discord is not running (start it, then link).");
				})
			]
		];
}

// ===================== keybinds =====================

TSharedRef<SWidget> SDLMenu::BuildKeybindTab(bool bGamepad)
{
	TSharedPtr<SVerticalBox>& RowsBox = bGamepad ? GamepadRowsBox : KeyboardRowsBox;
	const TArray<TSharedPtr<FDLMenuOption>>& Options = bGamepad ? ControllerOptions : KeyboardOptions;

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(bGamepad ? LOCTEXT("PadOptions", "CONTROLLER") : LOCTEXT("KbOptions", "MOUSE AND MOVEMENT")) ]
		+ SVerticalBox::Slot().AutoHeight()[ BuildOptionList(Options) ]
		+ SVerticalBox::Slot().AutoHeight()[ SectionHeader(bGamepad ? LOCTEXT("PadKeys", "CONTROLLER BUTTONS") : LOCTEXT("KbKeys", "KEY BINDINGS")) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(SDLMT::Font(10, false))
				.AutoWrapText(true)
				.ColorAndOpacity_Lambda([this, bGamepad]()
				{
					const UDLKeybindSubsystem* KB = GetKeybinds();
					return FSlateColor(KB && KB->CountConflicts(bGamepad) > 0 ? SDLMT::Warn : SDLMT::Dim);
				})
				.Text_Lambda([this, bGamepad]()
				{
					if (!KeybindStatus.IsEmpty())
					{
						return KeybindStatus;
					}
					const UDLKeybindSubsystem* KB = GetKeybinds();
					const int32 Conflicts = KB ? KB->CountConflicts(bGamepad) : 0;
					if (Conflicts > 0)
					{
						return FText::Format(LOCTEXT("ConflictCount", "{0} binding(s) share a key (marked red)."), FText::AsNumber(Conflicts));
					}
					return LOCTEXT("KeyHelp", "Click a key to change it. Esc cancels, Backspace clears. Saved at once.");
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SmallButton(LOCTEXT("ResetPage", "RESET ALL"), FOnClicked::CreateLambda([this, bGamepad]()
				{
					if (UDLKeybindSubsystem* KB = GetKeybinds())
					{
						KB->ResetPage(bGamepad);
						KB->SaveToIni();
						KeybindStatus = LOCTEXT("ResetDone", "Defaults restored.");
						RefreshKeybindRows(bGamepad);
					}
					return FReply::Handled();
				}))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
		[
			SAssignNew(RowsBox, SVerticalBox)
		];
}

void SDLMenu::RefreshKeybindRows(bool bGamepad)
{
	TSharedPtr<SVerticalBox> Box = bGamepad ? GamepadRowsBox : KeyboardRowsBox;
	if (!Box.IsValid())
	{
		return;
	}
	Box->ClearChildren();

	UDLKeybindSubsystem* KB = GetKeybinds();
	if (!KB || !KB->HasMappableRows())
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 6.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoInputAssets", "Key binding needs the input assets (IMC_* contexts and DT_InputActions). Until they exist the game uses its built-in keys."))
			.Font(SDLMT::Font(11, false))
			.ColorAndOpacity(SDLMT::Dim)
			.AutoWrapText(true)
		];
		return;
	}

	const ULocalPlayer* LP = Owner.IsValid() ? Owner->GetLocalPlayer() : nullptr;
	const UDLInputDeviceSubsystem* Devices = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr;

	const TArray<FDLKeybindRowView> Rows = KB->GetRows(bGamepad);
	FString LastCategory;
	for (const FDLKeybindRowView& Row : Rows)
	{
		const FString Category = Row.Category.ToString();
		if (Category != LastCategory)
		{
			LastCategory = Category;
			Box->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 2.f)
			[
				SNew(STextBlock)
				.Text(DLLoc::T(Category.ToUpper()))   // localization_sk
				.Font(SDLMT::Font(10, true, 160))
				.ColorAndOpacity(SDLMT::Dim)
			];
		}

		auto KeyCell = [this, &Row, Devices, bGamepad](int32 Slot) -> TSharedRef<SWidget>
		{
			const FKey Key = Slot == 0 ? Row.PrimaryKey : Row.SecondaryKey;
			const bool bConflict = Slot == 0 ? Row.bConflictPrimary : Row.bConflictSecondary;
			FText Label = SDLMT::KeyText(Key, Devices);
			if (!Row.LayerPrefix.IsEmpty() && Key.IsValid())
			{
				Label = FText::Format(LOCTEXT("PrefixedKey", "{0} {1}"), Row.LayerPrefix, Label);
			}
			if (Row.bLocked)
			{
				return SNew(SBox).WidthOverride(170.f).HAlign(HAlign_Center).Padding(3.f, 2.f)
					[
						SNew(STextBlock).Text(Label).Font(SDLMT::Font(11, false)).ColorAndOpacity(SDLMT::Dim)
					];
			}
			const FName Mapping = Row.MappingName;
			const FText Name = Row.DisplayName;
			return SNew(SBox).WidthOverride(170.f).Padding(3.f, 2.f)
				[
					SNew(SButton)
					.ButtonStyle(&SDLMT::SmallButtonStyle())
					.ContentPadding(FMargin(8.f, 4.f))
					.HAlign(HAlign_Center)
					.OnClicked_Lambda([this, Mapping, Slot, Name, bGamepad]()
					{
						BeginKeyCapture(Mapping, Slot, Name, bGamepad);
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(Label)
						.Font(SDLMT::Font(11, true))
						.ColorAndOpacity(bConflict ? SDLMT::Warn : FLinearColor::White)
					]
				];
		};

		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Row.DisplayName)
				.ToolTipText(Row.Tooltip)
				.Font(SDLMT::Font(12, false))
				.ColorAndOpacity((Row.bConflictPrimary || Row.bConflictSecondary) ? SDLMT::Warn : SDLMT::Parchment)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ KeyCell(0) ];
		if (!bGamepad)
		{
			Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[ KeyCell(1) ];
		}
		const FName Mapping = Row.MappingName;
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(80.f)
			[
				Row.bCustomized && !Row.bLocked
				? SmallButton(LOCTEXT("ResetRow", "RESET"), FOnClicked::CreateLambda([this, Mapping, bGamepad]()
					{
						if (UDLKeybindSubsystem* Sub = GetKeybinds())
						{
							Sub->ResetRow(Mapping);
							Sub->SaveToIni();
							RefreshKeybindRows(bGamepad);
						}
						return FReply::Handled();
					}))
				: StaticCastSharedRef<SWidget>(SNew(SSpacer))
			]
		];
		Box->AddSlot().AutoHeight().Padding(0.f, 1.f)[ Line ];
	}
}

void SDLMenu::BeginKeyCapture(FName MappingName, int32 Slot, const FText& DisplayName, bool bGamepad)
{
	bCapturingKey = true;
	bConflictPending = false;
	bCaptureGamepad = bGamepad;
	CaptureMapping = MappingName;
	CaptureSlot = Slot;
	CaptureLabel = DisplayName;
	CaptureStartTime = FPlatformTime::Seconds();
	KeybindStatus = FText::GetEmpty();
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(AsShared(), EFocusCause::SetDirectly);
	}
}

void SDLMenu::EndKeyCapture()
{
	bCapturingKey = false;
	bConflictPending = false;
	PendingKey = FKey();
	PendingConflictName = FText::GetEmpty();
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(AsShared(), EFocusCause::SetDirectly);
	}
}

void SDLMenu::HandleCapturedKey(const FKey& Key)
{
	UDLKeybindSubsystem* KB = GetKeybinds();
	if (!KB || !Key.IsValid())
	{
		EndKeyCapture();
		return;
	}
	FDLKeybindConflict Conflict;
	switch (KB->TryBind(CaptureMapping, CaptureSlot, Key, Conflict))
	{
	case EDLBindResult::Ok:
		KB->SaveToIni();
		KeybindStatus = FText::Format(LOCTEXT("BoundTo", "{0}: {1}"), CaptureLabel, Key.GetDisplayName(false));
		PlayMenuSound(TEXT("UI.Confirm"));
		EndKeyCapture();
		RefreshKeybindRows(bCaptureGamepad);
		break;
	case EDLBindResult::Conflict:
		bCapturingKey = false;
		bConflictPending = true;
		PendingKey = Key;
		PendingConflictName = Conflict.OtherDisplayName;
		PlayMenuSound(TEXT("UI.Notify"));
		break;
	case EDLBindResult::WrongDevice:
		KeybindStatus = bCaptureGamepad
			? LOCTEXT("WrongDevicePad", "Press a controller button for this row.")
			: LOCTEXT("WrongDeviceKb", "Press a keyboard key or mouse button for this row.");
		PlayMenuSound(TEXT("UI.Error"));
		break;	// keep listening
	case EDLBindResult::Reserved:
		KeybindStatus = FText::Format(LOCTEXT("Reserved", "{0} is reserved and can't be bound."), Key.GetDisplayName(false));
		PlayMenuSound(TEXT("UI.Error"));
		break;	// keep listening
	case EDLBindResult::Locked:
	default:
		KeybindStatus = LOCTEXT("Locked", "This action can't be rebound.");
		EndKeyCapture();
		break;
	}
}

void SDLMenu::ResolveConflict(int32 Choice)
{
	UDLKeybindSubsystem* KB = GetKeybinds();
	if (KB && bConflictPending && Choice != 2)
	{
		KB->ForceBind(CaptureMapping, CaptureSlot, PendingKey, Choice == 0);
		KB->SaveToIni();
		KeybindStatus = Choice == 0
			? FText::Format(LOCTEXT("Swapped", "{0} swapped with {1}."), CaptureLabel, PendingConflictName)
			: FText::Format(LOCTEXT("Replaced", "{0} now uses {1}; {2} is unbound."), CaptureLabel, PendingKey.GetDisplayName(false), PendingConflictName);
	}
	const bool bGamepad = bCaptureGamepad;
	EndKeyCapture();
	RefreshKeybindRows(bGamepad);
}

FReply SDLMenu::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (bConflictPending)
	{
		if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
		{
			ResolveConflict(2);
			return FReply::Handled();
		}
		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent); // the Swap / Replace / Cancel buttons take it
	}
	if (!bCapturingKey)
	{
		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
	}
	if (InKeyEvent.IsRepeat() || FPlatformTime::Seconds() - CaptureStartTime < 0.15)
	{
		return FReply::Handled();
	}
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
	{
		KeybindStatus = LOCTEXT("CaptureCancelled", "Cancelled.");
		EndKeyCapture();
	}
	else if (Key == EKeys::BackSpace || Key == EKeys::Delete)
	{
		if (UDLKeybindSubsystem* KB = GetKeybinds())
		{
			KB->Unbind(CaptureMapping, CaptureSlot);
			KB->SaveToIni();
			KeybindStatus = FText::Format(LOCTEXT("Unbound", "{0} is now unbound."), CaptureLabel);
		}
		const bool bGamepad = bCaptureGamepad;
		EndKeyCapture();
		RefreshKeybindRows(bGamepad);
	}
	else
	{
		HandleCapturedKey(Key);
	}
	return FReply::Handled();
}

EVisibility SDLMenu::GetCaptureVisibility() const
{
	return (bCapturingKey || bConflictPending) ? EVisibility::Visible : EVisibility::Collapsed;
}

TSharedRef<SWidget> SDLMenu::BuildKeyCaptureOverlay()
{
	return SNew(SBorder)
		.Visibility(this, &SDLMenu::GetCaptureVisibility)
		.BorderImage(SDLMT::White())
		.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.55f))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		// Mouse buttons are keys too: a click on the dark area binds that button.
		.OnMouseButtonDown_Lambda([this](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			if (bCapturingKey && FPlatformTime::Seconds() - CaptureStartTime >= 0.15)
			{
				HandleCapturedKey(MouseEvent.GetEffectingButton());
			}
			return FReply::Handled();
		})
		[
			SNew(SBox).WidthOverride(560.f)
			[
				SNew(SBorder)
				.BorderImage(SDLMT::Panel())
				.Padding(FMargin(26.f, 20.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Font(SDLMT::Font(16, true, 160))
						.ColorAndOpacity(SDLMT::Gold)
						.Text_Lambda([this]() { return CaptureLabel; })
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 10.f)
					[
						SNew(STextBlock)
						.Font(SDLMT::Font(12, false))
						.ColorAndOpacity(SDLMT::Parchment)
						.AutoWrapText(true)
						.Justification(ETextJustify::Center)
						.Text_Lambda([this]()
						{
							if (bConflictPending)
							{
								return FText::Format(LOCTEXT("ConflictAsk", "{0} is already used by {1}.\nSwap the keys, take it from {1}, or cancel."),
									PendingKey.GetDisplayName(false), PendingConflictName);
							}
							if (!KeybindStatus.IsEmpty())
							{
								return KeybindStatus;
							}
							return bCaptureGamepad
								? LOCTEXT("PressButton", "Press a controller button.\nStart / Esc cancels, Backspace clears.")
								: LOCTEXT("PressKey", "Press a key, or click a mouse button here.\nEsc cancels, Backspace clears.");
						})
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(SHorizontalBox)
						.Visibility_Lambda([this]() { return bConflictPending ? EVisibility::Visible : EVisibility::Collapsed; })
						+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(LOCTEXT("Swap", "SWAP"), FOnClicked::CreateLambda([this]() { ResolveConflict(0); return FReply::Handled(); }), 120.f) ]
						+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(LOCTEXT("Replace", "REPLACE"), FOnClicked::CreateLambda([this]() { ResolveConflict(1); return FReply::Handled(); }), 120.f) ]
						+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(LOCTEXT("CancelConflict", "CANCEL"), FOnClicked::CreateLambda([this]() { ResolveConflict(2); return FReply::Handled(); }), 120.f) ]
					]
				]
			]
		];
}

// ===================== first-launch shader precompile screen =====================

void SDLMenu::TickShaderWarmup()
{
	if (bPauseMenu)
	{
		return;
	}
	UDLShaderWarmupSubsystem* Warmup = WarmupSubsystem.Get();
	if (!Warmup && Owner.IsValid())
	{
		if (UGameInstance* GI = Owner->GetGameInstance())
		{
			Warmup = GI->GetSubsystem<UDLShaderWarmupSubsystem>();
			WarmupSubsystem = Warmup;
		}
	}
	// Wait for the studio intro to finish, then hold the screen while the bundled cache compiles (Precompile mode).
	// Only the bundled-cache precompile (GetRemaining) opens it, not per-level PSO precache requests; latched once done.
	// IsWarmupDone() still guards it so "dl.PSO.HoldLoadingScreen 0" keeps it away.
	const float WarmupDelay = bShowIntro ? 3.5f : 0.3f;
	const bool bWant = Warmup && !bWarmupDismissed && IntroTime >= WarmupDelay && Warmup->GetRemaining() > 0 && !Warmup->IsWarmupDone();
	if (Warmup && Warmup->GetRemaining() == 0 && IntroTime >= WarmupDelay)
	{
		bWarmupDismissed = true;
	}
	if (bWant != bWarmupScreenUp)
	{
		bWarmupScreenUp = bWant;
		if (Warmup)
		{
			Warmup->SetLoadingScreenUp(bWant);
		}
	}
}

EVisibility SDLMenu::GetWarmupVisibility() const
{
	return bWarmupScreenUp ? EVisibility::Visible : EVisibility::Collapsed;
}

TSharedRef<SWidget> SDLMenu::BuildShaderWarmupOverlay()
{
	// SelfHitTestInvisible: the always-present full-screen root must let clicks through to the menu.
	return SNew(SOverlay)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.Visibility(this, &SDLMenu::GetWarmupVisibility)
			.BorderImage(SDLMT::White())
			.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.92f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(620.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("WarmupTitle", "PREPARING SHADERS"))
						.Font(SDLMT::Font(22, true, 260))
						.ColorAndOpacity(SDLMT::Gold)
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 10.f, 0.f, 16.f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("WarmupBody", "First launch: compiling shaders so the world does not stutter later. This happens once per driver update."))
						.Font(SDLMT::Font(12, false))
						.ColorAndOpacity(SDLMT::Parchment)
						.AutoWrapText(true)
						.Justification(ETextJustify::Center)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox).HeightOverride(14.f)
						[
							SNew(SProgressBar)
							.FillColorAndOpacity(SDLMT::Gold)
							.Percent_Lambda([this]() -> TOptional<float>
							{
								const UDLShaderWarmupSubsystem* W = WarmupSubsystem.Get();
								return W ? W->GetProgress() : 1.f;
							})
						]
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f)
					[
						SNew(STextBlock)
						.Font(SDLMT::Font(12, true))
						.ColorAndOpacity(SDLMT::Parchment)
						.Text_Lambda([this]()
						{
							const UDLShaderWarmupSubsystem* W = WarmupSubsystem.Get();
							const int32 Percent = W ? FMath::FloorToInt(W->GetProgress() * 100.f) : 100;
							const int32 Remaining = W ? W->GetRemaining() : 0;
							return FText::Format(LOCTEXT("WarmupPct", "{0} %   ({1} left)"), FText::AsNumber(Percent), FText::AsNumber(Remaining));
						})
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 0.f)
					[
						SmallButton(LOCTEXT("WarmupSkip", "CONTINUE (COMPILE IN THE BACKGROUND)"), FOnClicked::CreateLambda([this]()
						{
							bWarmupDismissed = true;
							return FReply::Handled();
						}), 320.f)
					]
				]
			]
		]
		// After "continue": a small progress line in the corner until the cache is done (menu never blocks).
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Bottom)
		.Padding(24.f)
		[
			SNew(STextBlock)
			.Font(SDLMT::Font(10, false, 120))
			.ColorAndOpacity(SDLMT::Dim)
			.Visibility_Lambda([this]()
			{
				const UDLShaderWarmupSubsystem* W = WarmupSubsystem.Get();
				return (!bPauseMenu && bWarmupDismissed && W && W->GetRemaining() > 0) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			.Text_Lambda([this]()
			{
				const UDLShaderWarmupSubsystem* W = WarmupSubsystem.Get();
				return FText::Format(LOCTEXT("WarmupCorner", "Preparing shaders {0} %"), FText::AsNumber(W ? FMath::FloorToInt(W->GetProgress() * 100.f) : 100));
			})
		];
}

#undef LOCTEXT_NAMESPACE
