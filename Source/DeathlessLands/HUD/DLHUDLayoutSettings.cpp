// DeathlessLands - see header.

#include "HUD/DLHUDLayoutSettings.h"
#include "HUD/DLHUDSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Base64.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"

const TCHAR* UDLHUDLayoutSettings::ProfileDefault = TEXT("Default");

namespace DLHUDLayoutPrivate
{
	static const TCHAR* RootSection = TEXT("HUD");
	static const TCHAR* ShareMagic = TEXT("DLHUD1:");

	/** Built-in fallback if DefaultGame.ini has no entry for an element (keeps the HUD usable on a fresh project). */
	static FDLHUDElementLayout BuiltInDefault(EDLHUDElement E)
	{
		FDLHUDElementLayout L;
		switch (E)
		{
		// hud_round2: the hero frame (portrait, name, level, HP, MP, XP) sits left of the skill bar, bottom aligned with it.
		case EDLHUDElement::Vitals:          L.Anchor = EDLHUDAnchor::BottomCenter; L.Position = FVector2D(-660, -24); break;
		case EDLHUDElement::SkillBar:        L.Anchor = EDLHUDAnchor::BottomCenter; L.Position = FVector2D(0, -24);  L.Columns = 12; break;
		case EDLHUDElement::RelicBar:        L.Anchor = EDLHUDAnchor::BottomCenter; L.Position = FVector2D(0, -236); L.Columns = 8; L.Scale = 0.85f; break;
		case EDLHUDElement::CastBar:         L.Anchor = EDLHUDAnchor::BottomCenter; L.Position = FVector2D(0, -322); break;
		case EDLHUDElement::TargetFrame:     L.Anchor = EDLHUDAnchor::TopCenter;    L.Position = FVector2D(0, 28); break;
		case EDLHUDElement::PartyFrames:     L.Anchor = EDLHUDAnchor::CenterLeft;   L.Position = FVector2D(24, -60); L.Columns = 1; break;
		case EDLHUDElement::AllianceFrames:  L.Anchor = EDLHUDAnchor::TopLeft;      L.Position = FVector2D(24, 140); L.Columns = 3; L.Scale = 0.9f; break;
		case EDLHUDElement::Buffs:           L.Anchor = EDLHUDAnchor::TopRight;     L.Position = FVector2D(-310, 28);  L.MaxIcons = 10; break;
		case EDLHUDElement::Debuffs:         L.Anchor = EDLHUDAnchor::TopRight;     L.Position = FVector2D(-310, 100);  L.MaxIcons = 10; break;
		case EDLHUDElement::Minimap:         L.Anchor = EDLHUDAnchor::TopRight;     L.Position = FVector2D(-28, 28); break;
		case EDLHUDElement::PotionSlot:      L.Anchor = EDLHUDAnchor::BottomCenter; L.Position = FVector2D(478, -24); break;   // hud_round2: 2 potion squares right of the skill bar
		case EDLHUDElement::ReviveCountdown: L.Anchor = EDLHUDAnchor::Center;       L.Position = FVector2D(0, -20); L.bLocked = true; break;
		case EDLHUDElement::DPSMeter:        L.Anchor = EDLHUDAnchor::BottomRight;  L.Position = FVector2D(-28, -220); L.MaxRows = 5; break;   // dps_compact: 8 -> 5 rows
		case EDLHUDElement::QuestTracker:    L.Anchor = EDLHUDAnchor::CenterRight;  L.Position = FVector2D(-28, -100); break;
		case EDLHUDElement::Chat:            L.Anchor = EDLHUDAnchor::BottomLeft;   L.Position = FVector2D(24, -24); break;
		default: break;
		}
		return L;
	}

	static constexpr int32 NumElements() { return static_cast<int32>(EDLHUDElement::MAX); }
}

void FDLHUDElementLayout::Sanitize()
{
	Scale = FMath::Clamp(FMath::IsFinite(Scale) ? Scale : 1.f, 0.4f, 2.5f);   // hud_menus_help: was 0.6-1.6
	Opacity = FMath::Clamp(FMath::IsFinite(Opacity) ? Opacity : 1.f, 0.2f, 1.f);
	// Never further than one reference screen away from the anchor; the root widget clamps precisely on screen.
	Position.X = FMath::Clamp(FMath::IsFinite(Position.X) ? Position.X : 0.0, -1920.0, 1920.0);
	Position.Y = FMath::Clamp(FMath::IsFinite(Position.Y) ? Position.Y : 0.0, -1080.0, 1080.0);
	Columns = FMath::Clamp(Columns, 0, 16);
	SlotSpacing = FMath::Clamp(SlotSpacing, 0.f, 40.f);
	Zoom = FMath::Clamp(Zoom, 0.5f, 4.f);
	MaxRows = FMath::Clamp(MaxRows, 3, 16);
	MaxIcons = FMath::Clamp(MaxIcons, 4, 24);
}

FString UDLHUDLayoutSettings::GetIniFilename()
{
	static FString Filename;
	if (Filename.IsEmpty())
	{
		// Custom config branch: layers Config/DefaultDeathlessHUD.ini under Saved/Config/<Platform>/DeathlessHUD.ini.
		FConfigCacheIni::LoadGlobalIniFile(Filename, TEXT("DeathlessHUD"));
	}
	return Filename;
}

FString UDLHUDLayoutSettings::GetConfigFolder()
{
	return FPaths::ConvertRelativePathToFull(FPaths::GetPath(GetIniFilename()));
}

FString UDLHUDLayoutSettings::ElementKey(EDLHUDElement Element)
{
	const UEnum* Enum = StaticEnum<EDLHUDElement>();
	return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Element)) : FString::FromInt(static_cast<int32>(Element));
}

FDLHUDElementLayout UDLHUDLayoutSettings::GetDefaultLayout(EDLHUDElement Element)
{
	if (const FDLHUDElementLayout* Found = UDLHUDSettings::Get()->DefaultLayouts.Find(Element))
	{
		FDLHUDElementLayout L = *Found;
		L.Sanitize();
		return L;
	}
	return DLHUDLayoutPrivate::BuiltInDefault(Element);
}

const FDLHUDElementLayout& UDLHUDLayoutSettings::GetLayout(EDLHUDElement Element) const
{
	const int32 Index = static_cast<int32>(Element);
	if (Active.IsValidIndex(Index))
	{
		return Active[Index];
	}
	static FDLHUDElementLayout Fallback;
	Fallback = GetDefaultLayout(Element);
	return Fallback;
}

void UDLHUDLayoutSettings::SetLayout(EDLHUDElement Element, const FDLHUDElementLayout& Layout)
{
	const int32 Index = static_cast<int32>(Element);
	if (Active.IsValidIndex(Index))
	{
		Active[Index] = Layout;
		Active[Index].Sanitize();
	}
}

void UDLHUDLayoutSettings::ResetElement(EDLHUDElement Element)
{
	SetLayout(Element, GetDefaultLayout(Element));
}

void UDLHUDLayoutSettings::ResetAll()
{
	Active.SetNum(DLHUDLayoutPrivate::NumElements());
	for (int32 i = 0; i < Active.Num(); ++i)
	{
		Active[i] = GetDefaultLayout(static_cast<EDLHUDElement>(i));
	}
}

// ----------------------------------------------------------------------------- (de)serialisation

static bool DLIsDefaultValue(const FProperty* Prop, const FDLHUDElementLayout& Value, const FDLHUDElementLayout& Default)
{
	return Prop->Identical_InContainer(&Value, &Default);
}

void UDLHUDLayoutSettings::WriteLayoutSection(FConfigCacheIni& Config, const FString& Filename, const FString& Section, EDLHUDElement Element, const FDLHUDElementLayout& Layout)
{
	Config.EmptySection(*Section, Filename);
	const FDLHUDElementLayout Default = GetDefaultLayout(Element);
	for (TFieldIterator<FProperty> It(FDLHUDElementLayout::StaticStruct()); It; ++It)
	{
		const FProperty* Prop = *It;
		if (DLIsDefaultValue(Prop, Layout, Default))
		{
			continue;
		}
		FString Value;
		Prop->ExportText_InContainer(0, Value, &Layout, &Layout, nullptr, PPF_None);
		Config.SetString(*Section, *Prop->GetName(), *Value, Filename);
	}
	// A part with only default values gets no section at all; add one by hand to override (keys as in the README).
}

bool UDLHUDLayoutSettings::ReadLayoutSection(FConfigCacheIni& Config, const FString& Filename, const FString& Section, EDLHUDElement Element, FDLHUDElementLayout& OutLayout)
{
	OutLayout = GetDefaultLayout(Element);
	if (!Config.DoesSectionExist(*Section, *Filename))
	{
		return true;   // S4 #24/#46/#63: an all-default part has no section; the defaults are valid (no rewrite on every load)
	}
	bool bAllGood = true;
	for (TFieldIterator<FProperty> It(FDLHUDElementLayout::StaticStruct()); It; ++It)
	{
		FProperty* Prop = *It;
		FString Value;
		if (!Config.GetString(*Section, *Prop->GetName(), Value, Filename))
		{
			continue;
		}
		FDLHUDElementLayout Temp = OutLayout;
		if (Prop->ImportText_InContainer(*Value, &Temp, nullptr, PPF_None) != nullptr)
		{
			OutLayout = Temp;
		}
		else
		{
			UE_LOG(LogDLHUD, Warning, TEXT("DeathlessHUD.ini [%s] %s=%s is not valid, using the default."), *Section, *Prop->GetName(), *Value);
			bAllGood = false;
		}
	}
	OutLayout.Sanitize();
	return bAllGood;
}

void UDLHUDLayoutSettings::Load()
{
	using namespace DLHUDLayoutPrivate;

	FString Filename;
	FConfigCacheIni::LoadGlobalIniFile(Filename, TEXT("DeathlessHUD"), nullptr, /*bForceReload*/ true);

	ResetAll();
	StoredProfiles.Reset();
	bool bNeedsRewrite = false;

	int32 Version = 0;
	GConfig->GetInt(RootSection, TEXT("Version"), Version, Filename);
	if (Version > FileVersion)
	{
		UE_LOG(LogDLHUD, Warning, TEXT("DeathlessHUD.ini is from a newer build (v%d); reading what we understand."), Version);
	}

	FString Profile;
	ActiveProfile = GConfig->GetString(RootSection, TEXT("Profile"), Profile, Filename) ? SanitizeProfileName(Profile) : FString(ProfileDefault);

	for (int32 i = 0; i < NumElements(); ++i)
	{
		const EDLHUDElement E = static_cast<EDLHUDElement>(i);
		bNeedsRewrite |= !ReadLayoutSection(*GConfig, Filename, FString::Printf(TEXT("HUD.%s"), *ElementKey(E)), E, Active[i]);
	}

	FString ProfileList;
	if (GConfig->GetString(RootSection, TEXT("Profiles"), ProfileList, Filename))
	{
		TArray<FString> Names;
		ProfileList.ParseIntoArray(Names, TEXT(","), true);
		for (FString& RawName : Names)
		{
			const FString Name = SanitizeProfileName(RawName);
			if (Name.IsEmpty() || Name == ActiveProfile)
			{
				continue;
			}
			FLayoutArray& Arr = StoredProfiles.Add(Name);
			Arr.SetNum(NumElements());
			for (int32 i = 0; i < NumElements(); ++i)
			{
				const EDLHUDElement E = static_cast<EDLHUDElement>(i);
				ReadLayoutSection(*GConfig, Filename, FString::Printf(TEXT("HUDProfile.%s.%s"), *Name, *ElementKey(E)), E, Arr[i]);
			}
		}
	}

	UE_LOG(LogDLHUD, Log, TEXT("HUD layout '%s' loaded from %s (%d stored profiles)."), *ActiveProfile, *Filename, StoredProfiles.Num());
	// hud_round2 (v2): the vitals became the hero frame next to the skill bar and the DPS meter got compact, so a
	// v1 file gets the new default place / rows for these two parts (everything else the player moved is kept).
	if (Version < 2)
	{
		ResetElement(EDLHUDElement::Vitals);
		ResetElement(EDLHUDElement::DPSMeter);
		ResetElement(EDLHUDElement::PotionSlot);
		for (TPair<FString, FLayoutArray>& Pair : StoredProfiles)
		{
			for (const EDLHUDElement E : { EDLHUDElement::Vitals, EDLHUDElement::DPSMeter, EDLHUDElement::PotionSlot })
			{
				const int32 Index = static_cast<int32>(E);
				if (Pair.Value.IsValidIndex(Index)) Pair.Value[Index] = GetDefaultLayout(E);
			}
		}
	}
	if (Version != FileVersion || bNeedsRewrite)
	{
		Save(); // missing, old or partly broken file: write a clean one
	}
}

void UDLHUDLayoutSettings::Save()
{
	using namespace DLHUDLayoutPrivate;
	const FString Filename = GetIniFilename();

	GConfig->EmptySection(RootSection, Filename);
	GConfig->SetInt(RootSection, TEXT("Version"), FileVersion, Filename);
	GConfig->SetString(RootSection, TEXT("Profile"), *ActiveProfile, Filename);
	GConfig->SetString(RootSection, TEXT("Profiles"), *FString::Join(GetProfileNames(), TEXT(",")), Filename);
	GConfig->SetString(RootSection, TEXT("ReferenceResolution"), TEXT("1920x1080"), Filename);

	for (int32 i = 0; i < NumElements(); ++i)
	{
		const EDLHUDElement E = static_cast<EDLHUDElement>(i);
		WriteLayoutSection(*GConfig, Filename, FString::Printf(TEXT("HUD.%s"), *ElementKey(E)), E, GetLayout(E));
	}
	for (const TPair<FString, FLayoutArray>& Pair : StoredProfiles)
	{
		for (int32 i = 0; i < NumElements() && i < Pair.Value.Num(); ++i)
		{
			const EDLHUDElement E = static_cast<EDLHUDElement>(i);
			WriteLayoutSection(*GConfig, Filename, FString::Printf(TEXT("HUDProfile.%s.%s"), *Pair.Key, *ElementKey(E)), E, Pair.Value[i]);
		}
	}
	GConfig->Flush(false, Filename);
}

// ----------------------------------------------------------------------------- profiles

FString UDLHUDLayoutSettings::SanitizeProfileName(const FString& In)
{
	FString Out;
	for (const TCHAR C : In.TrimStartAndEnd())
	{
		if (FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-'))
		{
			Out.AppendChar(C);
		}
	}
	return Out.Left(24);
}

TArray<FString> UDLHUDLayoutSettings::GetProfileNames() const
{
	TArray<FString> Names;
	Names.Add(ActiveProfile);
	for (const TPair<FString, FLayoutArray>& Pair : StoredProfiles)
	{
		Names.AddUnique(Pair.Key);
	}
	Names.Sort();
	return Names;
}

void UDLHUDLayoutSettings::SwitchProfile(const FString& InName)
{
	const FString Name = SanitizeProfileName(InName);
	if (Name.IsEmpty() || Name == ActiveProfile)
	{
		return;
	}
	StoredProfiles.Add(ActiveProfile, Active);
	if (FLayoutArray* Existing = StoredProfiles.Find(Name))
	{
		Active = *Existing;
		Active.SetNum(DLHUDLayoutPrivate::NumElements()); // a newer build may have added parts
		for (int32 i = 0; i < Active.Num(); ++i)
		{
			Active[i].Sanitize();
		}
		StoredProfiles.Remove(Name);
	}
	// else: a new profile starts as a copy of the current layout
	ActiveProfile = Name;
}

bool UDLHUDLayoutSettings::DeleteProfile(const FString& InName)
{
	const FString Name = SanitizeProfileName(InName);
	if (Name == ActiveProfile)
	{
		return false; // switch away first
	}
	const bool bRemoved = StoredProfiles.Remove(Name) > 0;
	if (bRemoved)
	{
		// remove its sections from the file too
		const FString Filename = GetIniFilename();
		for (int32 i = 0; i < DLHUDLayoutPrivate::NumElements(); ++i)
		{
			GConfig->EmptySection(*FString::Printf(TEXT("HUDProfile.%s.%s"), *Name, *ElementKey(static_cast<EDLHUDElement>(i))), Filename);
		}
	}
	return bRemoved;
}

// ----------------------------------------------------------------------------- sharing

FString UDLHUDLayoutSettings::LayoutToText(EDLHUDElement Element, const FDLHUDElementLayout& Layout)
{
	const FDLHUDElementLayout Default = GetDefaultLayout(Element);
	FString Out = FString::Printf(TEXT("[%s]\n"), *ElementKey(Element));
	for (TFieldIterator<FProperty> It(FDLHUDElementLayout::StaticStruct()); It; ++It)
	{
		if (!DLIsDefaultValue(*It, Layout, Default))
		{
			FString Value;
			It->ExportText_InContainer(0, Value, &Layout, &Layout, nullptr, PPF_None);
			Out += FString::Printf(TEXT("%s=%s\n"), *It->GetName(), *Value);
		}
	}
	return Out;
}

FString UDLHUDLayoutSettings::ExportShareString() const
{
	FString Text;
	for (int32 i = 0; i < DLHUDLayoutPrivate::NumElements(); ++i)
	{
		const EDLHUDElement E = static_cast<EDLHUDElement>(i);
		Text += LayoutToText(E, GetLayout(E));
	}
	const FTCHARToUTF8 Utf8(*Text);
	return FString(DLHUDLayoutPrivate::ShareMagic) + FBase64::Encode(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

bool UDLHUDLayoutSettings::ImportShareString(const FString& InText)
{
	FString Text = InText.TrimStartAndEnd();
	if (!Text.RemoveFromStart(DLHUDLayoutPrivate::ShareMagic))
	{
		return false;
	}
	TArray<uint8> Bytes;
	if (!FBase64::Decode(Text, Bytes) || Bytes.Num() > 64 * 1024)
	{
		return false;
	}
	const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
	const FString Decoded(Conv.Length(), Conv.Get());

	TArray<FString> Lines;
	Decoded.ParseIntoArrayLines(Lines);
	FLayoutArray NewLayout = Active;
	int32 Current = INDEX_NONE;
	const UEnum* Enum = StaticEnum<EDLHUDElement>();
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")))
		{
			const int64 Value = Enum->GetValueByNameString(Line.Mid(1, Line.Len() - 2));
			Current = (Value >= 0 && Value < DLHUDLayoutPrivate::NumElements()) ? static_cast<int32>(Value) : INDEX_NONE;
			if (Current != INDEX_NONE)
			{
				NewLayout[Current] = GetDefaultLayout(static_cast<EDLHUDElement>(Current));
			}
			continue;
		}
		FString Key, Value;
		if (Current == INDEX_NONE || !Line.Split(TEXT("="), &Key, &Value))
		{
			continue;
		}
		if (FProperty* Prop = FDLHUDElementLayout::StaticStruct()->FindPropertyByName(*Key))
		{
			Prop->ImportText_InContainer(*Value, &NewLayout[Current], nullptr, PPF_None);
		}
	}
	for (FDLHUDElementLayout& L : NewLayout)
	{
		L.Sanitize();
	}
	Active = MoveTemp(NewLayout);
	return true;
}
