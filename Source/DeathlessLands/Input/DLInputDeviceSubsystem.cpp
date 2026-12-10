// DeathlessLands - see header.

#include "Input/DLInputDeviceSubsystem.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Input/DLInputSettings.h"
#include "Input/DLKeybindSubsystem.h"
#include "CommonInputSubsystem.h"
#include "CommonInputSettings.h"
#include "CommonInputBaseTypes.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"

const FName UDLInputDeviceSubsystem::GamepadName_Xbox(TEXT("XboxSeries"));
const FName UDLInputDeviceSubsystem::GamepadName_PS5(TEXT("PS5"));
const FName UDLInputDeviceSubsystem::GamepadName_PS4(TEXT("PS4"));
const FName UDLInputDeviceSubsystem::GamepadName_Switch(TEXT("SwitchPro"));
const FName UDLInputDeviceSubsystem::GamepadName_Generic(TEXT("Generic"));

namespace DLDevice
{
	static const FName UIConfirmPad(TEXT("UI.Confirm.Pad"));
	static const FName UIBackPad(TEXT("UI.Back.Pad"));
}

void UDLInputDeviceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UCommonInputSubsystem>();
	Collection.InitializeDependency<UDLKeybindSubsystem>();
	Super::Initialize(Collection);

	if (UCommonInputSubsystem* CI = UCommonInputSubsystem::Get(GetLocalPlayer()))
	{
		InputMethodHandle = CI->OnInputMethodChangedNative.AddUObject(this, &UDLInputDeviceSubsystem::HandleInputMethodChanged);
	}
	ApplyControllerOptions();
	SetFamily(ResolveFamily());
}

void UDLInputDeviceSubsystem::Deinitialize()
{
	// Standing rule: unbind every delegate (no leaks across menu <-> game travel).
	if (UCommonInputSubsystem* CI = UCommonInputSubsystem::Get(GetLocalPlayer()))
	{
		CI->OnInputMethodChangedNative.Remove(InputMethodHandle);
	}
	InputMethodHandle.Reset();
	OnDeviceFamilyChanged.Clear();
	Super::Deinitialize();
}

void UDLInputDeviceSubsystem::HandleInputMethodChanged(ECommonInputType NewType)
{
	SetFamily(ResolveFamily());
}

EDLDeviceFamily UDLInputDeviceSubsystem::ResolveFamily() const
{
	const UCommonInputSubsystem* CI = UCommonInputSubsystem::Get(GetLocalPlayer());
	if (!CI || CI->GetCurrentInputType() != ECommonInputType::Gamepad)
	{
		return EDLDeviceFamily::KeyboardMouse;
	}

	// Forced style wins over detection (players with pads that report as XInput, e.g. via DS4Windows).
	switch (UDLInputSettings::Get()->PromptStyle)
	{
	case EDLPromptStyle::Xbox:			return EDLDeviceFamily::Xbox;
	case EDLPromptStyle::PlayStation:	return EDLDeviceFamily::PlayStation5;
	case EDLPromptStyle::Nintendo:		return EDLDeviceFamily::Nintendo;
	case EDLPromptStyle::Generic:		return EDLDeviceFamily::Generic;
	default: break;
	}

	const FName Name = CI->GetCurrentGamepadName();
	if (Name == GamepadName_PS5)	{ return EDLDeviceFamily::PlayStation5; }
	if (Name == GamepadName_PS4)	{ return EDLDeviceFamily::PlayStation4; }
	if (Name == GamepadName_Switch)	{ return EDLDeviceFamily::Nintendo; }
	if (Name == GamepadName_Generic){ return EDLDeviceFamily::Generic; }
	return EDLDeviceFamily::Xbox;	// XInput default
}

void UDLInputDeviceSubsystem::SetFamily(EDLDeviceFamily NewFamily)
{
	if (NewFamily != Family)
	{
		Family = NewFamily;
		OnDeviceFamilyChanged.Broadcast(Family);
	}
}

void UDLInputDeviceSubsystem::ApplyControllerOptions()
{
	const UDLInputSettings* S = UDLInputSettings::Get();

	// 1. Forced glyph style: tell CommonInput which controller data to use.
	if (UCommonInputSubsystem* CI = UCommonInputSubsystem::Get(GetLocalPlayer()))
	{
		FName Forced = NAME_None;
		switch (S->PromptStyle)
		{
		case EDLPromptStyle::Xbox:			Forced = GamepadName_Xbox; break;
		case EDLPromptStyle::PlayStation:	Forced = GamepadName_PS5; break;
		case EDLPromptStyle::Nintendo:		Forced = GamepadName_Switch; break;
		case EDLPromptStyle::Generic:		Forced = GamepadName_Generic; break;
		default: break;
		}
		if (!Forced.IsNone())
		{
			CI->SetGamepadInputType(Forced);
		}
	}

	// 2. Confirm/Back swap = rebinding the two CommonUI Enhanced Input actions (IA_UI_Confirm, IA_UI_Back).
	if (UDLKeybindSubsystem* Keys = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
	{
		const FKey WantConfirm = S->bSwapConfirmBack ? EKeys::Gamepad_FaceButton_Right : EKeys::Gamepad_FaceButton_Bottom;
		const FKey WantBack = S->bSwapConfirmBack ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Gamepad_FaceButton_Right;
		if (Keys->GetKey(DLDevice::UIConfirmPad) != WantConfirm)
		{
			Keys->ForceBind(DLDevice::UIConfirmPad, 0, WantConfirm, /*bSwap*/ true);	// swap moves Back too
		}
		if (Keys->GetKey(DLDevice::UIBackPad) != WantBack)
		{
			Keys->ForceBind(DLDevice::UIBackPad, 0, WantBack, true);
		}
	}

	SetFamily(ResolveFamily());
}

void UDLInputDeviceSubsystem::ApplyToController(APlayerController* PC) const
{
	if (!PC)
	{
		return;
	}
	const UDLInputSettings* S = UDLInputSettings::Get();
	PC->bForceFeedbackEnabled = S->bVibration;
	PC->ForceFeedbackScale = S->VibrationStrength;
}

bool UDLInputDeviceSubsystem::GetKeyBrush(const FKey& Key, FSlateBrush& OutBrush) const
{
	const UCommonInputSubsystem* CI = UCommonInputSubsystem::Get(GetLocalPlayer());
	if (!CI)
	{
		return false;
	}
	const ECommonInputType Type = Key.IsGamepadKey() ? ECommonInputType::Gamepad : ECommonInputType::MouseAndKeyboard;
	// Controller data assets (one per family) hold the brushes; CommonInput picks the active one.
	return UCommonInputPlatformSettings::Get()->TryGetInputBrush(OutBrush, Key, Type, CI->GetCurrentGamepadName());
}

FText UDLInputDeviceSubsystem::GetKeyLabel(const FKey& Key) const
{
	if (!Key.IsValid())
	{
		return NSLOCTEXT("DL", "Unbound", "-");
	}
	if (!Key.IsGamepadKey())
	{
		if (Key == EKeys::LeftMouseButton)	{ return NSLOCTEXT("DL", "LMB", "LMB"); }
		if (Key == EKeys::RightMouseButton)	{ return NSLOCTEXT("DL", "RMB", "RMB"); }
		if (Key == EKeys::MiddleMouseButton){ return NSLOCTEXT("DL", "MMB", "MMB"); }
		if (Key == EKeys::ThumbMouseButton)	{ return NSLOCTEXT("DL", "M4", "M4"); }
		if (Key == EKeys::ThumbMouseButton2){ return NSLOCTEXT("DL", "M5", "M5"); }
		return Key.GetDisplayName(false);
	}

	// Labels per family. Positions are physical: Bottom is A (Xbox), Cross (PS), B (Nintendo).
	struct FLabels { const TCHAR* Bottom; const TCHAR* Right; const TCHAR* Left; const TCHAR* Top; const TCHAR* LB; const TCHAR* RB; const TCHAR* LT; const TCHAR* RT; const TCHAR* Sel; const TCHAR* Start; const TCHAR* L3; const TCHAR* R3; };
	static const FLabels Xbox	{ TEXT("A"), TEXT("B"), TEXT("X"), TEXT("Y"), TEXT("LB"), TEXT("RB"), TEXT("LT"), TEXT("RT"), TEXT("View"), TEXT("Menu"), TEXT("LS"), TEXT("RS") };
	static const FLabels PS5	{ TEXT("Cross"), TEXT("Circle"), TEXT("Square"), TEXT("Triangle"), TEXT("L1"), TEXT("R1"), TEXT("L2"), TEXT("R2"), TEXT("Create"), TEXT("Options"), TEXT("L3"), TEXT("R3") };
	static const FLabels PS4	{ TEXT("Cross"), TEXT("Circle"), TEXT("Square"), TEXT("Triangle"), TEXT("L1"), TEXT("R1"), TEXT("L2"), TEXT("R2"), TEXT("Share"), TEXT("Options"), TEXT("L3"), TEXT("R3") };
	static const FLabels Nin	{ TEXT("B"), TEXT("A"), TEXT("Y"), TEXT("X"), TEXT("L"), TEXT("R"), TEXT("ZL"), TEXT("ZR"), TEXT("-"), TEXT("+"), TEXT("L-Stick"), TEXT("R-Stick") };
	static const FLabels Gen	{ TEXT("Button 1"), TEXT("Button 2"), TEXT("Button 3"), TEXT("Button 4"), TEXT("L1"), TEXT("R1"), TEXT("L2"), TEXT("R2"), TEXT("Select"), TEXT("Start"), TEXT("L3"), TEXT("R3") };

	const FLabels* L = &Xbox;
	switch (Family)
	{
	case EDLDeviceFamily::PlayStation5:	L = &PS5; break;
	case EDLDeviceFamily::PlayStation4:	L = &PS4; break;
	case EDLDeviceFamily::Nintendo:		L = &Nin; break;
	case EDLDeviceFamily::Generic:		L = &Gen; break;
	default: break;
	}

	const TCHAR* S = nullptr;
	if (Key == EKeys::Gamepad_FaceButton_Bottom)		S = L->Bottom;
	else if (Key == EKeys::Gamepad_FaceButton_Right)	S = L->Right;
	else if (Key == EKeys::Gamepad_FaceButton_Left)		S = L->Left;
	else if (Key == EKeys::Gamepad_FaceButton_Top)		S = L->Top;
	else if (Key == EKeys::Gamepad_LeftShoulder)		S = L->LB;
	else if (Key == EKeys::Gamepad_RightShoulder)		S = L->RB;
	else if (Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_LeftTriggerAxis)	S = L->LT;
	else if (Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Gamepad_RightTriggerAxis)	S = L->RT;
	else if (Key == EKeys::Gamepad_Special_Left)		S = L->Sel;
	else if (Key == EKeys::Gamepad_Special_Right)		S = L->Start;
	else if (Key == EKeys::Gamepad_LeftThumbstick)		S = L->L3;
	else if (Key == EKeys::Gamepad_RightThumbstick)		S = L->R3;
	else if (Key == EKeys::Gamepad_DPad_Up)				S = TEXT("D-pad Up");
	else if (Key == EKeys::Gamepad_DPad_Down)			S = TEXT("D-pad Down");
	else if (Key == EKeys::Gamepad_DPad_Left)			S = TEXT("D-pad Left");
	else if (Key == EKeys::Gamepad_DPad_Right)			S = TEXT("D-pad Right");

	return S ? DLLoc::T(S) : Key.GetDisplayName(false);   // localization_sk
}
