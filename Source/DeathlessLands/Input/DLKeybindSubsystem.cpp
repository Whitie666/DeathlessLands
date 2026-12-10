// DeathlessLands - see header.

#include "Input/DLKeybindSubsystem.h"
#include "Input/DLInputSettings.h"
#include "Input/DLInputDeviceSubsystem.h"
#include "EnhancedInputSubsystems.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLKeybinds, Log, All);

namespace DLKeybinds
{
	// Mapping names of the layer modifier rows (DT_InputActions.csv).
	static const FName RelicModifier(TEXT("Layer.Relic"));
	static const FName PadLayerL(TEXT("Layer.Pad.L"));
	static const FName PadLayerR(TEXT("Layer.Pad.R"));

	static EPlayerMappableKeySlot ToSlot(int32 Slot)
	{
		return Slot == 1 ? EPlayerMappableKeySlot::Second : EPlayerMappableKeySlot::First;
	}
	static int32 FromSlot(EPlayerMappableKeySlot Slot)
	{
		return Slot == EPlayerMappableKeySlot::Second ? 1 : 0;
	}

	static const TCHAR* PadSuffix = TEXT(".Pad");
}
using namespace DLKeybinds;

// ----------------------------------------------------------------------------------------------
// Lifecycle
// ----------------------------------------------------------------------------------------------

void UDLKeybindSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UEnhancedInputLocalPlayerSubsystem>();
	Super::Initialize(Collection);

	UDLInputSettings* Settings = UDLInputSettings::Get();
	ActionTable = Settings->ActionTable.LoadSynchronous();
	if (!ActionTable)
	{
		UE_LOG(LogDLKeybinds, Warning, TEXT("DeathlessInput ActionTable not set: keybind menu will show raw mapping names."));
	}

	if (UEnhancedInputUserSettings* UserSettings = GetUserSettings())
	{
		RegisterMappableContexts(UserSettings);
	}
	else if (ULocalPlayer* LP = GetLocalPlayer())
	{
		// Normal case: no PlayerController yet, so Enhanced Input has not made its user settings.
		// Its own OnPlayerControllerChanged handler was bound first (dependency above), so ours runs after it.
		PlayerControllerChangedHandle = LP->OnPlayerControllerChanged().AddUObject(this, &UDLKeybindSubsystem::HandlePlayerControllerChanged);
	}

	ReloadFromIni();
}

void UDLKeybindSubsystem::RegisterMappableContexts(UEnhancedInputUserSettings* UserSettings)
{
	if (!UserSettings || bContextsRegistered)
	{
		return;
	}
	for (const TSoftObjectPtr<UInputMappingContext>& Soft : UDLInputSettings::Get()->MappableContexts)
	{
		if (const UInputMappingContext* IMC = Soft.LoadSynchronous())
		{
			UserSettings->RegisterInputMappingContext(IMC);
		}
	}
	bContextsRegistered = true;
}

void UDLKeybindSubsystem::HandlePlayerControllerChanged(APlayerController* NewController)
{
	if (!NewController || bContextsRegistered)
	{
		return;
	}
	if (UEnhancedInputUserSettings* UserSettings = GetUserSettings())
	{
		RegisterMappableContexts(UserSettings);
		ReloadFromIni();
	}
	else
	{
		UE_LOG(LogDLKeybinds, Error, TEXT("Enhanced Input User Settings missing: turn on Project Settings > Enhanced Input > Enable User Settings (Config/DefaultInput.ini)."));
	}
}

void UDLKeybindSubsystem::Deinitialize()
{
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		LP->OnPlayerControllerChanged().Remove(PlayerControllerChangedHandle);
	}
	PlayerControllerChangedHandle.Reset();
	bContextsRegistered = false;
	OnKeybindsChanged.Clear();
	ActionTable = nullptr;
	ActiveGameplayContexts.Reset();
	RuntimeContext.Reset();
	Super::Deinitialize();
}

UEnhancedInputUserSettings* UDLKeybindSubsystem::GetUserSettings() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	const UEnhancedInputLocalPlayerSubsystem* EI = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	return EI ? EI->GetUserSettings() : nullptr;
}

const FDLInputActionRow* UDLKeybindSubsystem::FindMeta(FName MappingName) const
{
	return ActionTable ? ActionTable->FindRow<FDLInputActionRow>(MappingName, TEXT("DLKeybinds"), /*bWarnIfRowMissing*/ false) : nullptr;
}

// ----------------------------------------------------------------------------------------------
// Ini <-> Enhanced Input
// ----------------------------------------------------------------------------------------------

void UDLKeybindSubsystem::ReloadFromIni()
{
	UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (!Profile)
	{
		return;
	}

	UDLInputSettings* Settings = UDLInputSettings::Get();
	Settings->ReloadFromDisk();

	// Start from the IMC defaults, then lay the player's overrides on top (keyboard list, then controller list;
	// version 1 files kept controller rows in Bindings too, which still works: the mapping name says the device).
	Profile->ResetToDefault();
	for (const TArray<FDLKeybindOverride>* List : { &Settings->Bindings, &Settings->GamepadBindings })
	{
		for (const FDLKeybindOverride& O : *List)
		{
			const FDLInputActionRow* Meta = FindMeta(O.MappingName);
			if (Meta && Meta->bLocked)
			{
				continue;	// locked rows ignore hand edits
			}
			SetKeyInternal(O.MappingName, O.Slot, FKey(O.Key));
		}
	}
	UserSettings->ApplySettings();
	BroadcastChanged();
}

void UDLKeybindSubsystem::SaveToIni()
{
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (!Profile)
	{
		return;
	}

	UDLInputSettings* Settings = UDLInputSettings::Get();
	Settings->Bindings.Reset();
	Settings->GamepadBindings.Reset();

	// Store only keys that differ from the default, so new defaults in a patch still reach players.
	// Saved per device: keyboard & mouse rows in Bindings, controller rows in GamepadBindings.
	for (const TPair<FName, FKeyMappingRow>& Pair : Profile->GetPlayerMappingRows())
	{
		TArray<FDLKeybindOverride>& Target = IsGamepadRow(Pair.Key) ? Settings->GamepadBindings : Settings->Bindings;
		for (const FPlayerKeyMapping& M : Pair.Value.Mappings)
		{
			if (M.GetCurrentKey() != M.GetDefaultKey())
			{
				FDLKeybindOverride& O = Target.AddDefaulted_GetRef();
				O.MappingName = Pair.Key;
				O.Slot = FromSlot(M.GetSlot());
				O.Key = M.GetCurrentKey().IsValid() ? M.GetCurrentKey().GetFName() : FName(TEXT("None"));
			}
		}
	}
	auto SortOverrides = [](const FDLKeybindOverride& A, const FDLKeybindOverride& B)
	{
		return A.MappingName.LexicalLess(B.MappingName) || (A.MappingName == B.MappingName && A.Slot < B.Slot);
	};
	Settings->Bindings.Sort(SortOverrides);
	Settings->GamepadBindings.Sort(SortOverrides);
	Settings->FileVersion = 2;
	Settings->Save();
}

void UDLKeybindSubsystem::SetKeyInternal(FName MappingName, int32 Slot, const FKey& Key)
{
	UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	if (!UserSettings)
	{
		return;
	}

	FMapPlayerKeyArgs Args;
	Args.MappingName = MappingName;
	Args.Slot = ToSlot(Slot);
	Args.bCreateMatchingSlotIfNeeded = true;	// secondary column may not exist in the IMC
	FGameplayTagContainer Failure;

	if (Key.IsValid())
	{
		Args.NewKey = Key;
		UserSettings->MapPlayerKey(Args, Failure);
	}
	else
	{
		UserSettings->UnMapPlayerKey(Args, Failure);
	}

	if (!Failure.IsEmpty())
	{
		UE_LOG(LogDLKeybinds, Warning, TEXT("Bind %s[%d] = %s failed: %s"), *MappingName.ToString(), Slot, *Key.ToString(), *Failure.ToStringSimple());
	}
}

FKey UDLKeybindSubsystem::GetKey(FName MappingName, int32 Slot) const
{
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (const FKeyMappingRow* Row = Profile ? Profile->FindKeyMappingRow(MappingName) : nullptr)
	{
		for (const FPlayerKeyMapping& M : Row->Mappings)
		{
			if (FromSlot(M.GetSlot()) == Slot)
			{
				return M.GetCurrentKey();
			}
		}
	}
	return EKeys::Invalid;
}

// ----------------------------------------------------------------------------------------------
// Rows for the menu
// ----------------------------------------------------------------------------------------------

FText UDLKeybindSubsystem::MakeLayerPrefix(EDLInputLayer Layer) const
{
	// Device names ("L1" on PlayStation, "ZL" on Switch Pro), not the raw FKey names.
	auto KeyName = [this](FName Row) { return KeyLabel(GetKey(Row, 0)); };
	switch (Layer)
	{
	case EDLInputLayer::RelicModifier:	return FText::Format(NSLOCTEXT("DL", "LayerPrefix1", "{0} +"), KeyName(RelicModifier));
	case EDLInputLayer::PadLayerL:		return FText::Format(NSLOCTEXT("DL", "LayerPrefix1", "{0} +"), KeyName(PadLayerL));
	case EDLInputLayer::PadLayerR:		return FText::Format(NSLOCTEXT("DL", "LayerPrefix1", "{0} +"), KeyName(PadLayerR));
	case EDLInputLayer::PadLayerRelic:	return FText::Format(NSLOCTEXT("DL", "LayerPrefix2", "{0} + {1} +"), KeyName(PadLayerL), KeyName(PadLayerR));
	default:							return FText::GetEmpty();
	}
	// Note: the widget swaps gamepad key names for device glyphs (UDLInputDeviceSubsystem::GetKeyIcon).
}

TArray<FDLKeybindRowView> UDLKeybindSubsystem::GetRows(bool bGamepad) const
{
	TArray<FDLKeybindRowView> Rows;
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (!Profile)
	{
		return Rows;
	}

	TMap<FName, int32> Sort;
	for (const TPair<FName, FKeyMappingRow>& Pair : Profile->GetPlayerMappingRows())
	{
		const FDLInputActionRow* Meta = FindMeta(Pair.Key);
		const bool bRowIsPad = IsGamepadRow(Pair.Key);
		if (bRowIsPad != bGamepad)
		{
			continue;
		}

		FDLKeybindRowView& V = Rows.AddDefaulted_GetRef();
		V.MappingName = Pair.Key;
		V.bGamepad = bRowIsPad;
		if (Meta)
		{
			V.DisplayName = Meta->DisplayName;
			V.Category = Meta->Category;
			V.Tooltip = Meta->Tooltip;
			V.bLocked = Meta->bLocked;
			V.Layer = Meta->Layer;
			V.LayerPrefix = MakeLayerPrefix(Meta->Layer);
			Sort.Add(Pair.Key, Meta->SortOrder);
		}
		else
		{
			V.DisplayName = FText::FromName(Pair.Key);
			V.Category = NSLOCTEXT("DL", "Other", "Other");
			Sort.Add(Pair.Key, 100000);
		}

		for (const FPlayerKeyMapping& M : Pair.Value.Mappings)
		{
			const int32 Slot = FromSlot(M.GetSlot());
			TArray<FDLKeybindConflict> Conflicts;
			FindConflicts(Pair.Key, Slot, M.GetCurrentKey(), Conflicts);
			if (Slot == 0)
			{
				V.PrimaryKey = M.GetCurrentKey();
				V.DefaultPrimary = M.GetDefaultKey();
				V.bConflictPrimary = Conflicts.Num() > 0;
			}
			else
			{
				V.SecondaryKey = M.GetCurrentKey();
				V.DefaultSecondary = M.GetDefaultKey();
				V.bConflictSecondary = Conflicts.Num() > 0;
			}
			V.bCustomized |= M.GetCurrentKey() != M.GetDefaultKey();
		}
	}

	Rows.Sort([&Sort](const FDLKeybindRowView& A, const FDLKeybindRowView& B)
	{
		return Sort.FindRef(A.MappingName) < Sort.FindRef(B.MappingName);
	});
	return Rows;
}

int32 UDLKeybindSubsystem::CountConflicts(bool bGamepad) const
{
	int32 Count = 0;
	for (const FDLKeybindRowView& R : GetRows(bGamepad))
	{
		Count += (R.bConflictPrimary ? 1 : 0) + (R.bConflictSecondary ? 1 : 0);
	}
	return Count;
}

// ----------------------------------------------------------------------------------------------
// Conflicts
// ----------------------------------------------------------------------------------------------

bool UDLKeybindSubsystem::GroupsOverlap(EDLInputContextGroup A, EDLInputContextGroup B)
{
	if (A == EDLInputContextGroup::Always || B == EDLInputContextGroup::Always)
	{
		return true;
	}
	// Glider and swim contexts replace the ground context while active, so they may share keys
	// with Gameplay rows (e.g. Space = jump on foot, dive while swimming). They only clash with themselves.
	return A == B;
}

bool UDLKeybindSubsystem::IsReserved(const FKey& Key) const
{
	// Always-there exits: the player must never lock themselves out of the menu.
	return Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right
		|| Key.IsAxis2D() || Key == EKeys::MouseX || Key == EKeys::MouseY
		|| Key == EKeys::Gamepad_LeftX || Key == EKeys::Gamepad_LeftY || Key == EKeys::Gamepad_RightX || Key == EKeys::Gamepad_RightY;
}

void UDLKeybindSubsystem::FindConflicts(FName MappingName, int32 Slot, const FKey& Key, TArray<FDLKeybindConflict>& Out) const
{
	if (!Key.IsValid())
	{
		return;
	}
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (!Profile)
	{
		return;
	}

	const FDLInputActionRow* Meta = FindMeta(MappingName);
	const EDLInputLayer Layer = Meta ? Meta->Layer : EDLInputLayer::None;
	const EDLInputContextGroup Group = Meta ? Meta->ContextGroup : EDLInputContextGroup::Gameplay;
	const bool bIsModifier = Meta && Meta->bIsLayerModifier;

	for (const TPair<FName, FKeyMappingRow>& Pair : Profile->GetPlayerMappingRows())
	{
		const FDLInputActionRow* OtherMeta = FindMeta(Pair.Key);
		const EDLInputLayer OtherLayer = OtherMeta ? OtherMeta->Layer : EDLInputLayer::None;
		const EDLInputContextGroup OtherGroup = OtherMeta ? OtherMeta->ContextGroup : EDLInputContextGroup::Gameplay;
		const bool bOtherIsModifier = OtherMeta && OtherMeta->bIsLayerModifier;

		if (!GroupsOverlap(Group, OtherGroup))
		{
			continue;
		}

		for (const FPlayerKeyMapping& M : Pair.Value.Mappings)
		{
			const int32 OtherSlot = FromSlot(M.GetSlot());
			if ((Pair.Key == MappingName && OtherSlot == Slot) || M.GetCurrentKey() != Key)
			{
				continue;
			}
			// Same key clashes if both sit in the same layer, or if one of them is a layer modifier
			// (a held modifier can't also be a normal action: Shift as a skill key would eat every relic chord).
			const bool bClash = (Layer == OtherLayer) || bIsModifier || bOtherIsModifier;
			if (bClash)
			{
				FDLKeybindConflict& C = Out.AddDefaulted_GetRef();
				C.OtherMappingName = Pair.Key;
				C.OtherDisplayName = OtherMeta ? OtherMeta->DisplayName : FText::FromName(Pair.Key);
				C.OtherSlot = OtherSlot;
			}
		}
	}
}

// ----------------------------------------------------------------------------------------------
// Editing
// ----------------------------------------------------------------------------------------------

EDLBindResult UDLKeybindSubsystem::TryBind(FName MappingName, int32 Slot, FKey NewKey, FDLKeybindConflict& OutConflict)
{
	const FDLInputActionRow* Meta = FindMeta(MappingName);
	if (Meta && Meta->bLocked)
	{
		return EDLBindResult::Locked;
	}
	if (IsReserved(NewKey))
	{
		return EDLBindResult::Reserved;
	}
	const bool bRowIsPad = IsGamepadRow(MappingName);
	if (NewKey.IsGamepadKey() != bRowIsPad)
	{
		return EDLBindResult::WrongDevice;
	}
	if (bRowIsPad && Slot != 0)
	{
		Slot = 0;	// controller page has one column
	}

	TArray<FDLKeybindConflict> Conflicts;
	FindConflicts(MappingName, Slot, NewKey, Conflicts);
	if (Conflicts.Num() > 0)
	{
		OutConflict = Conflicts[0];
		return EDLBindResult::Conflict;
	}

	SetKeyInternal(MappingName, Slot, NewKey);
	BroadcastChanged();
	return EDLBindResult::Ok;
}

void UDLKeybindSubsystem::ForceBind(FName MappingName, int32 Slot, FKey NewKey, bool bSwap)
{
	if (IsReserved(NewKey))
	{
		return;
	}
	const FKey OldKey = GetKey(MappingName, Slot);

	TArray<FDLKeybindConflict> Conflicts;
	FindConflicts(MappingName, Slot, NewKey, Conflicts);
	for (const FDLKeybindConflict& C : Conflicts)
	{
		const FDLInputActionRow* OtherMeta = FindMeta(C.OtherMappingName);
		if (OtherMeta && OtherMeta->bLocked)
		{
			return;	// never steal from a locked row
		}
		SetKeyInternal(C.OtherMappingName, C.OtherSlot, bSwap ? OldKey : EKeys::Invalid);
	}
	SetKeyInternal(MappingName, Slot, NewKey);
	BroadcastChanged();
}

void UDLKeybindSubsystem::Unbind(FName MappingName, int32 Slot)
{
	const FDLInputActionRow* Meta = FindMeta(MappingName);
	if (Meta && (Meta->bLocked || Meta->bIsLayerModifier))
	{
		return;	// a layer modifier must always have a key, or a whole bar becomes unusable
	}
	SetKeyInternal(MappingName, Slot, EKeys::Invalid);
	BroadcastChanged();
}

void UDLKeybindSubsystem::ResetRow(FName MappingName)
{
	if (UEnhancedInputUserSettings* UserSettings = GetUserSettings())
	{
		FMapPlayerKeyArgs Args;
		Args.MappingName = MappingName;
		FGameplayTagContainer Failure;
		UserSettings->ResetAllPlayerKeysInRow(Args, Failure);
		BroadcastChanged();
	}
}

void UDLKeybindSubsystem::ResetPage(bool bGamepad)
{
	for (const FDLKeybindRowView& Row : GetRows(bGamepad))
	{
		if (Row.bCustomized)
		{
			ResetRow(Row.MappingName);
		}
	}
	BroadcastChanged();
}

void UDLKeybindSubsystem::BroadcastChanged()
{
	if (UEnhancedInputUserSettings* UserSettings = GetUserSettings())
	{
		UserSettings->ApplySettings();	// rebuilds control mappings so the new key works at once
	}
	OnKeybindsChanged.Broadcast();
}

// ----------------------------------------------------------------------------------------------
// Per device (settings UI + HUD prompts)
// ----------------------------------------------------------------------------------------------

FName UDLKeybindSubsystem::GetDeviceMappingName(FName BaseMappingName, bool bGamepad)
{
	if (BaseMappingName.IsNone())
	{
		return NAME_None;
	}
	FString Name = BaseMappingName.ToString();
	const bool bHasSuffix = Name.EndsWith(PadSuffix);
	if (bGamepad && !bHasSuffix)
	{
		Name += PadSuffix;
	}
	else if (!bGamepad && bHasSuffix)
	{
		Name.LeftChopInline(FCString::Strlen(PadSuffix));
	}
	return FName(*Name);
}

bool UDLKeybindSubsystem::IsGamepadRow(FName MappingName) const
{
	if (const FDLInputActionRow* Meta = FindMeta(MappingName))
	{
		return Meta->bGamepad;
	}
	return MappingName.ToString().EndsWith(PadSuffix);
}

FName UDLKeybindSubsystem::ResolveDeviceRow(FName BaseMappingName, bool bGamepad) const
{
	// Rows without a twin on the other device ("Layer.Pad.L", "UI.Confirm.Pad", "Layer.Relic") keep their own name.
	const FName Name = GetDeviceMappingName(BaseMappingName, bGamepad);
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	if (Profile && !Profile->FindKeyMappingRow(Name) && Profile->FindKeyMappingRow(BaseMappingName))
	{
		return BaseMappingName;
	}
	return Name;
}

FKey UDLKeybindSubsystem::GetKeyForDevice(FName BaseMappingName, bool bGamepad) const
{
	const FName Name = ResolveDeviceRow(BaseMappingName, bGamepad);
	const FKey Primary = GetKey(Name, 0);
	return Primary.IsValid() ? Primary : GetKey(Name, 1);
}

bool UDLKeybindSubsystem::IsUsingGamepad() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLInputDeviceSubsystem* Dev = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr;
	return Dev && Dev->IsUsingGamepad();
}

FKey UDLKeybindSubsystem::GetKeyForCurrentDevice(FName BaseMappingName) const
{
	return GetKeyForDevice(BaseMappingName, IsUsingGamepad());
}

FText UDLKeybindSubsystem::KeyLabel(const FKey& Key) const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	if (const UDLInputDeviceSubsystem* Dev = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr)
	{
		return Dev->GetKeyLabel(Key);	// per family: A / Cross / B ...
	}
	return Key.IsValid() ? Key.GetDisplayName(/*bLongDisplayName*/ false) : FText::GetEmpty();
}

FText UDLKeybindSubsystem::GetPromptText(FName BaseMappingName, bool bWithLayerPrefix) const
{
	const bool bGamepad = IsUsingGamepad();
	const FKey Key = GetKeyForDevice(BaseMappingName, bGamepad);
	if (!Key.IsValid())
	{
		return FText::GetEmpty();
	}
	const FText Label = KeyLabel(Key);
	if (!bWithLayerPrefix)
	{
		return Label;
	}
	const FText Prefix = GetLayerPrefixForMapping(ResolveDeviceRow(BaseMappingName, bGamepad));
	return Prefix.IsEmpty() ? Label : FText::Format(NSLOCTEXT("DL", "PromptWithLayer", "{0} {1}"), Prefix, Label);
}

FText UDLKeybindSubsystem::GetLayerPrefix(EDLInputLayer Layer) const
{
	return MakeLayerPrefix(Layer);
}

FText UDLKeybindSubsystem::GetLayerPrefixForMapping(FName MappingName) const
{
	const FDLInputActionRow* Meta = FindMeta(MappingName);
	return Meta ? MakeLayerPrefix(Meta->Layer) : FText::GetEmpty();
}

TArray<FDLKeybindConflict> UDLKeybindSubsystem::GetConflicts(FName MappingName, int32 Slot) const
{
	TArray<FDLKeybindConflict> Out;
	FindConflicts(MappingName, Slot, GetKey(MappingName, Slot), Out);
	return Out;
}

void UDLKeybindSubsystem::ResetAll()
{
	ResetPage(/*bGamepad*/ false);
	ResetPage(/*bGamepad*/ true);
}

bool UDLKeybindSubsystem::HasMappableRows() const
{
	const UEnhancedInputUserSettings* UserSettings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
	return Profile && Profile->GetPlayerMappingRows().Num() > 0;
}

// ----------------------------------------------------------------------------------------------
// Gameplay contexts (the hero's input)
// ----------------------------------------------------------------------------------------------

UEnhancedInputLocalPlayerSubsystem* UDLKeybindSubsystem::GetEnhancedInput() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
}

int32 UDLKeybindSubsystem::AddGameplayContexts()
{
	UEnhancedInputLocalPlayerSubsystem* EI = GetEnhancedInput();
	if (!EI)
	{
		return 0;
	}
	UEnhancedInputUserSettings* UserSettings = GetUserSettings();

	ActiveGameplayContexts.Reset();
	for (const FDLGameplayInputContext& Entry : UDLInputSettings::Get()->GameplayContexts)
	{
		UInputMappingContext* IMC = Entry.Context.LoadSynchronous();
		if (!IMC)
		{
			if (!Entry.Context.IsNull())
			{
				UE_LOG(LogDLKeybinds, Warning, TEXT("Gameplay input context %s did not load (run Tools/make_input_assets.py)."), *Entry.Context.ToString());
			}
			continue;
		}
		if (UserSettings)
		{
			UserSettings->RegisterInputMappingContext(IMC);	// no-op when already registered from MappableContexts
		}
		if (!EI->HasMappingContext(IMC))
		{
			EI->AddMappingContext(IMC, Entry.Priority);
		}
		ActiveGameplayContexts.Add(IMC);
	}
	return ActiveGameplayContexts.Num();
}

void UDLKeybindSubsystem::RemoveGameplayContexts()
{
	if (UEnhancedInputLocalPlayerSubsystem* EI = GetEnhancedInput())
	{
		for (const TObjectPtr<UInputMappingContext>& IMC : ActiveGameplayContexts)
		{
			if (IMC && EI->HasMappingContext(IMC))
			{
				EI->RemoveMappingContext(IMC);
			}
		}
	}
	ActiveGameplayContexts.Reset();
}

const UInputAction* UDLKeybindSubsystem::FindGameplayAction(FName ActionAssetName) const
{
	for (const TObjectPtr<UInputMappingContext>& IMC : ActiveGameplayContexts)
	{
		if (!IMC)
		{
			continue;
		}
		for (const FEnhancedActionKeyMapping& Mapping : IMC->GetMappings())
		{
			if (Mapping.Action && Mapping.Action->GetFName() == ActionAssetName)
			{
				return Mapping.Action;
			}
		}
	}
	return nullptr;
}

void UDLKeybindSubsystem::SetRuntimeContext(UInputMappingContext* Context, int32 Priority)
{
	UEnhancedInputLocalPlayerSubsystem* EI = GetEnhancedInput();
	if (!EI)
	{
		return;
	}
	UInputMappingContext* Previous = RuntimeContext.Get();
	if (Previous && Previous != Context && EI->HasMappingContext(Previous))
	{
		EI->RemoveMappingContext(Previous);
	}
	RuntimeContext = Context;
	if (Context && !EI->HasMappingContext(Context))
	{
		EI->AddMappingContext(Context, Priority);
	}
}
