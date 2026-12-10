// DeathlessLands - see header.

#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLHUDLayoutSettings.h"
#include "HUD/DLHUDSettings.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"

DEFINE_LOG_CATEGORY(LogDLHUD);

namespace DLHUDTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Charging, "State.Charging", "Charging a spell: other skills cannot start (no buffering).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_AnimLocked, "State.AnimLocked", "Locked in a jump, dodge or uncancellable cast/attack animation.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_InCombat, "State.InCombat", "Hit or got hit within the combat timeout.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Skill, "Ability.Skill", "Root of skill ids (Ability.Skill.DashStrike). Row name in DT_HUDAbilityIcons.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Relic, "Ability.Relic", "Root of relic spell ids.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Ultimate, "Ability.Ultimate", "Root of ultimate ids (incl. Ability.Ultimate.Paired).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Potion, "Ability.Potion", "Quick potion ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_HUD_ChargeStart, "Event.HUD.ChargeStart", "Cast bar: charge started. Magnitude = seconds.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_HUD_ChannelStart, "Event.HUD.ChannelStart", "Cast bar: channel started. Magnitude = seconds.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_HUD_CastEnd, "Event.HUD.CastEnd", "Cast bar: ended. Magnitude 1 = completed, 0 = interrupted.");
}

// ----------------------------------------------------------------------------- lifetime

void UDLHUDSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LayoutStore = NewObject<UDLHUDLayoutSettings>(this);
	LayoutStore->Load();
}

void UDLHUDSubsystem::Deinitialize()
{
	if (APlayerController* PC = BoundPC.Get())
	{
		PC->OnPossessedPawnChanged.RemoveDynamic(this, &UDLHUDSubsystem::HandlePossessedPawnChanged);
	}
	BoundPC.Reset();
	Target.Reset();
	Hero.Reset();
	HeroASC.Reset();
	IconTable = nullptr;
	Super::Deinitialize();
}

UDLHUDSubsystem* UDLHUDSubsystem::Get(const APlayerController* PC)
{
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	return LP ? LP->GetSubsystem<UDLHUDSubsystem>() : nullptr;
}

UDLHUDSubsystem* UDLHUDSubsystem::GetPrimary(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return Get(PC);
}

void UDLHUDSubsystem::BindToPlayerController(APlayerController* PC)
{
	if (!PC || BoundPC.Get() == PC)
	{
		return;
	}
	if (APlayerController* Old = BoundPC.Get())
	{
		Old->OnPossessedPawnChanged.RemoveDynamic(this, &UDLHUDSubsystem::HandlePossessedPawnChanged);
	}
	BoundPC = PC;
	PC->OnPossessedPawnChanged.AddUniqueDynamic(this, &UDLHUDSubsystem::HandlePossessedPawnChanged);
	SetHero(PC->GetPawn());
}

void UDLHUDSubsystem::HandlePossessedPawnChanged(APawn* /*OldPawn*/, APawn* NewPawn)
{
	SetHero(NewPawn);
}

void UDLHUDSubsystem::SetHero(APawn* NewPawn)
{
	UAbilitySystemComponent* NewASC = NewPawn ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(NewPawn) : nullptr;
	if (Hero.Get() == NewPawn && HeroASC.Get() == NewASC)
	{
		return;
	}
	Hero = NewPawn;
	HeroASC = NewASC;
	OnHeroChanged.Broadcast(NewPawn, NewASC);
}

// ----------------------------------------------------------------------------- layout

FDLHUDElementLayout UDLHUDSubsystem::GetLayout(EDLHUDElement Element) const
{
	return LayoutStore ? LayoutStore->GetLayout(Element) : UDLHUDLayoutSettings::GetDefaultLayout(Element);
}

void UDLHUDSubsystem::SetLayout(EDLHUDElement Element, const FDLHUDElementLayout& Layout, bool bSaveNow)
{
	if (!LayoutStore)
	{
		return;
	}
	LayoutStore->SetLayout(Element, Layout);
	OnLayoutChanged.Broadcast(Element);
	if (bSaveNow && !bEditing) // in edit mode the file is written by EndEditMode (Save writes, Cancel restores)
	{
		LayoutStore->Save();
	}
}

void UDLHUDSubsystem::SaveLayout()
{
	if (LayoutStore && !bEditing)
	{
		LayoutStore->Save();
	}
}

void UDLHUDSubsystem::ReloadLayout()
{
	if (LayoutStore)
	{
		LayoutStore->Load();
		OnLayoutReloaded.Broadcast();
	}
}

void UDLHUDSubsystem::ResetElement(EDLHUDElement Element)
{
	if (LayoutStore)
	{
		LayoutStore->ResetElement(Element);
		OnLayoutChanged.Broadcast(Element);
	}
}

void UDLHUDSubsystem::ResetAll()
{
	if (LayoutStore)
	{
		LayoutStore->ResetAll();
		OnLayoutReloaded.Broadcast();
	}
}

TArray<FString> UDLHUDSubsystem::GetProfileNames() const
{
	return LayoutStore ? LayoutStore->GetProfileNames() : TArray<FString>();
}

FString UDLHUDSubsystem::GetActiveProfile() const
{
	return LayoutStore ? LayoutStore->GetActiveProfile() : FString(UDLHUDLayoutSettings::ProfileDefault);
}

void UDLHUDSubsystem::SwitchProfile(const FString& Name)
{
	if (LayoutStore)
	{
		LayoutStore->SwitchProfile(Name);
		if (!bEditing)
		{
			LayoutStore->Save();
		}
		OnLayoutReloaded.Broadcast();
	}
}

bool UDLHUDSubsystem::DeleteProfile(const FString& Name)
{
	const bool bOk = LayoutStore && LayoutStore->DeleteProfile(Name);
	if (bOk && !bEditing)
	{
		LayoutStore->Save();
	}
	return bOk;
}

void UDLHUDSubsystem::CopyLayoutToClipboard() const
{
	if (LayoutStore)
	{
		FPlatformApplicationMisc::ClipboardCopy(*LayoutStore->ExportShareString());
	}
}

bool UDLHUDSubsystem::PasteLayoutFromClipboard()
{
	FString Text;
	FPlatformApplicationMisc::ClipboardPaste(Text);
	if (LayoutStore && LayoutStore->ImportShareString(Text))
	{
		OnLayoutReloaded.Broadcast();
		return true;
	}
	return false;
}

void UDLHUDSubsystem::OpenConfigFolder() const
{
#if PLATFORM_DESKTOP
	FPlatformProcess::ExploreFolder(*UDLHUDLayoutSettings::GetConfigFolder());
#endif
}

FString UDLHUDSubsystem::GetConfigFilePath() const
{
	return FPaths::ConvertRelativePathToFull(UDLHUDLayoutSettings::GetIniFilename());
}

FString UDLHUDSubsystem::GetLayoutPreviewText(EDLHUDElement Element) const
{
	const FDLHUDElementLayout L = GetLayout(Element);
	const FDLHUDElementLayout D = UDLHUDLayoutSettings::GetDefaultLayout(Element);
	FString Out = FString::Printf(TEXT("[HUD.%s]\n"), *UDLHUDLayoutSettings::ElementKey(Element));
	for (TFieldIterator<FProperty> It(FDLHUDElementLayout::StaticStruct()); It; ++It)
	{
		// Preview shows the main keys always, the rest only when changed.
		const FName N = It->GetFName();
		const bool bAlways = N == TEXT("Position") || N == TEXT("Anchor") || N == TEXT("Scale") || N == TEXT("Opacity");
		if (bAlways || !It->Identical_InContainer(&L, &D))
		{
			FString Value;
			It->ExportText_InContainer(0, Value, &L, &L, nullptr, PPF_None);
			Out += FString::Printf(TEXT("%s=%s\n"), *It->GetName(), *Value);
		}
	}
	return Out;
}

// ----------------------------------------------------------------------------- edit mode

void UDLHUDSubsystem::BeginEditMode()
{
	if (bEditing || !LayoutStore)
	{
		return;
	}
	EditSnapshot.Reset();
	for (int32 i = 0; i < static_cast<int32>(EDLHUDElement::MAX); ++i)
	{
		EditSnapshot.Add(LayoutStore->GetLayout(static_cast<EDLHUDElement>(i)));
	}
	EditSnapshotProfile = LayoutStore->GetActiveProfile();
	EditStoreSnapshot = NewObject<UDLHUDLayoutSettings>(this);
	EditStoreSnapshot->CopyStateFrom(*LayoutStore);
	bEditing = true;
	OnEditModeChanged.Broadcast(true);
}

void UDLHUDSubsystem::EndEditMode(bool bSave)
{
	if (!bEditing)
	{
		return;
	}
	bEditing = false;
	if (bSave)
	{
		LayoutStore->Save();
	}
	else
	{
		if (EditStoreSnapshot)
		{
			// Whole store back (profiles switched, created or deleted during edit mode included)
			LayoutStore->CopyStateFrom(*EditStoreSnapshot);
		}
		else
		{
			if (LayoutStore->GetActiveProfile() != EditSnapshotProfile)
			{
				LayoutStore->SwitchProfile(EditSnapshotProfile);
			}
			for (int32 i = 0; i < EditSnapshot.Num(); ++i)
			{
				LayoutStore->SetLayout(static_cast<EDLHUDElement>(i), EditSnapshot[i]);
			}
		}
		// Write the restored layout back: anything written to DeathlessHUD.ini during edit mode is undone too.
		LayoutStore->Save();
		OnLayoutReloaded.Broadcast();
	}
	EditSnapshot.Reset();
	EditStoreSnapshot = nullptr;
	OnEditModeChanged.Broadcast(false);
}

void UDLHUDSubsystem::SelectElement(EDLHUDElement Element)
{
	if (Selected != Element)
	{
		Selected = Element;
		OnSelectionChanged.Broadcast(Element);
	}
}

bool UDLHUDSubsystem::HandleChatCommand(const FString& Line)
{
	TArray<FString> Args;
	Line.TrimStartAndEnd().ParseIntoArrayWS(Args);
	if (Args.Num() == 0 || !Args[0].Equals(TEXT("/hud"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	const FString Verb = Args.Num() > 1 ? Args[1].ToLower() : FString();
	if (Verb.IsEmpty() || Verb == TEXT("edit")) { bEditing ? EndEditMode(true) : BeginEditMode(); }
	else if (Verb == TEXT("reload"))  { ReloadLayout(); }
	else if (Verb == TEXT("reset"))   { ResetAll(); SaveLayout(); }
	else if (Verb == TEXT("profile") && Args.Num() > 2) { SwitchProfile(Args[2]); }
	else if (Verb == TEXT("copy"))    { CopyLayoutToClipboard(); }
	else if (Verb == TEXT("paste"))   { if (PasteLayoutFromClipboard()) { SaveLayout(); } }
	else if (Verb == TEXT("folder"))  { OpenConfigFolder(); }
	else { return false; }
	return true;
}

// ----------------------------------------------------------------------------- feeds

void UDLHUDSubsystem::SetHUDTarget(AActor* NewTarget)
{
	if (Target.Get() != NewTarget)
	{
		Target = NewTarget;
		OnTargetChanged.Broadcast(NewTarget);
	}
}

void UDLHUDSubsystem::SetInCombat(bool bNewInCombat)
{
	if (bInCombat != bNewInCombat)
	{
		bInCombat = bNewInCombat;
		OnCombatChanged.Broadcast(bInCombat);
	}
}

void UDLHUDSubsystem::SetPotionCount(int32 Count)
{
	Count = FMath::Max(0, Count);
	if (PotionCount != Count)
	{
		PotionCount = Count;
		OnPotionCountChanged.Broadcast(Count);
	}
}

// ----------------------------------------------------------------------------- lookups

FGameplayTag UDLHUDSubsystem::FindAbilityIdTag(const FGameplayTagContainer& Tags)
{
	const FGameplayTag Roots[] = { DLHUDTags::Ability_Skill, DLHUDTags::Ability_Relic, DLHUDTags::Ability_Ultimate };
	for (const FGameplayTag& Tag : Tags)
	{
		if (Tag == DLHUDTags::Ability_Potion)
		{
			return Tag;
		}
		for (const FGameplayTag& Root : Roots)
		{
			if (Tag != Root && Tag.MatchesTag(Root))
			{
				return Tag; // a child such as Ability.Skill.DashStrike
			}
		}
	}
	return FGameplayTag();
}

const FDLHUDAbilityIconRow* UDLHUDSubsystem::FindAbilityIcon(const FGameplayTag& AbilityId) const
{
	if (!AbilityId.IsValid())
	{
		return nullptr;
	}
	if (!IconTable)
	{
		IconTable = UDLHUDSettings::Get()->AbilityIconTable.LoadSynchronous(); // small table, loaded once
		if (!IconTable)
		{
			return nullptr;
		}
	}
	// Row name = last tag segment: Ability.Skill.DashStrike -> DashStrike
	FString Leaf = AbilityId.ToString();
	int32 Dot = INDEX_NONE;
	if (Leaf.FindLastChar(TEXT('.'), Dot))
	{
		Leaf.RightChopInline(Dot + 1);
	}
	return IconTable->FindRow<FDLHUDAbilityIconRow>(FName(*Leaf), TEXT("DLHUD"), /*bWarnIfRowMissing*/ false);
}

FLinearColor UDLHUDSubsystem::GetElementColor(FName Element) const
{
	const FLinearColor* Found = UDLHUDSettings::Get()->ElementColors.Find(Element);
	return Found ? *Found : UDLHUDSettings::Get()->Gold;
}

// ----------------------------------------------------------------------------- console

static FAutoConsoleCommandWithWorldAndArgs GDLHUDCmd(
	TEXT("DL.HUD"),
	TEXT("HUD layout: DL.HUD [edit|reload|reset|profile <Name>|copy|paste|folder]. Same as the /hud chat command."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLHUDSubsystem* HUD = UDLHUDSubsystem::GetPrimary(World))
		{
			HUD->HandleChatCommand(TEXT("/hud ") + FString::Join(Args, TEXT(" ")));
		}
	}));
