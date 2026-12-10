// DeathlessLands - see header. Every bridge is guarded with __has_include so a missing pack only disables that bridge.

#include "HUD/DLHUDAdapters.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "HUD/DLHUDSettings.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Styling/SlateBrush.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLEnemyCharacter.h"
#include "Core/DLTypes.h"
#include "Breach/DLBossAffixComponent.h"   // g7 R5: boss affix name/subtitle on the target frame
#include "Map/DLMapServices.h"   // map_icons_8dec: town service markers

#if __has_include("Input/DLKeybindSubsystem.h") && __has_include("Input/DLInputDeviceSubsystem.h")
	#include "Input/DLKeybindSubsystem.h"
	#include "Input/DLInputDeviceSubsystem.h"
	#define DL_HUD_WITH_SETTINGS 1
#else
	#define DL_HUD_WITH_SETTINGS 0
#endif

#if __has_include("AI/DLEnemyBrainComponent.h")
	#include "AI/DLEnemyBrainComponent.h"
	#define DL_HUD_WITH_ENEMYAI 1
#else
	#define DL_HUD_WITH_ENEMYAI 0
#endif

#if __has_include("CoreSystems/Death/DLDeathComponent.h")
	#include "CoreSystems/Death/DLDeathComponent.h"
	#define DL_HUD_WITH_DEATH 1
#else
	#define DL_HUD_WITH_DEATH 0
#endif

#if __has_include("Online/DLPartyComponent.h")
	#include "Online/DLPartyComponent.h"
	#define DL_HUD_WITH_PARTY 1
#else
	#define DL_HUD_WITH_PARTY 0
#endif

#if __has_include("Quests/DLExplorationComponent.h") && __has_include("Quests/DLQuestUILibrary.h")
	#include "Quests/DLExplorationComponent.h"
	#include "Quests/DLQuestUILibrary.h"
	#define DL_HUD_WITH_QUESTS 1
#else
	#define DL_HUD_WITH_QUESTS 0
#endif

#include "Breach/DLBossAffixComponent.h"
#include "Social/DLTitleComponent.h"

namespace
{
	/** Boss affixes (README install step 6): rolled name/colour, the affix SubTitle and the Hints tooltip lines. */
	void DLHUDAdaptersApplyBossAffix(const AActor* Target, FDLHUDTargetInfo& Info)
	{
		const UDLBossAffixComponent* Affix = Target ? Target->FindComponentByClass<UDLBossAffixComponent>() : nullptr;
		if (!Affix) { return; }
		if (!Affix->GetDisplayName().IsEmpty())
		{
			Info.Name = Affix->GetDisplayName();
			Info.NameColor = Affix->GetNameColour();
		}
		if (!Affix->GetSubTitle().IsEmpty()) { Info.Subtitle = Affix->GetSubTitle(); }
		Info.Hints = Affix->GetHints();
	}
}

namespace DLHUDAdapters
{
// ============================================================================= input

FText GetKeyLabel(const ULocalPlayer* LP, FName MappingName, const FSlateBrush** OutGlyph)
{
	if (OutGlyph) { *OutGlyph = nullptr; }
#if DL_HUD_WITH_SETTINGS
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	const UDLInputDeviceSubsystem* Dev = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr;
	if (!Keys || !Dev)
	{
		return FText::GetEmpty();
	}
	const FKey Key = Keys->GetKey(MappingName, 0);
	if (!Key.IsValid())
	{
		return FText::GetEmpty();
	}
	if (OutGlyph)
	{
		static thread_local FSlateBrush Brush; // copied out by the caller right away
		if (Dev->GetKeyBrush(Key, Brush))
		{
			*OutGlyph = &Brush;
		}
	}
	return Dev->GetKeyLabel(Key);
#else
	return FText::FromName(MappingName);
#endif
}

bool IsUsingGamepad(const ULocalPlayer* LP)
{
#if DL_HUD_WITH_SETTINGS
	const UDLInputDeviceSubsystem* Dev = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr;
	return Dev && Dev->IsUsingGamepad();
#else
	return false;
#endif
}

FText GetLayerPrefix(const ULocalPlayer* LP, FName MappingName)
{
#if DL_HUD_WITH_SETTINGS
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	return Keys ? Keys->GetLayerPrefixForMapping(MappingName) : FText::GetEmpty();
#else
	return FText::GetEmpty();
#endif
}

bool IsRelicModifierShift(const ULocalPlayer* LP)
{
#if DL_HUD_WITH_SETTINGS
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	const FKey Modifier = Keys ? Keys->GetKey(TEXT("Layer.Relic"), 0) : FKey();
	return !Modifier.IsValid() || Modifier == EKeys::LeftShift || Modifier == EKeys::RightShift;
#else
	return true;
#endif
}

// ============================================================================= targets

FDLHUDTargetInfo GetTargetInfo(const AActor* Target, const APlayerController* Viewer)
{
	FDLHUDTargetInfo Info;
	if (!IsValid(Target))
	{
		return Info;
	}
	Info.bValid = true;
	Info.Name = FText::FromString(Target->GetName());
	const ADLCharacterBase* TargetChar = Cast<ADLCharacterBase>(Target);
	if (TargetChar)
	{
		// Prototype characters: display name and replicated level (prototype heroes, enemies, NPCs).
		Info.Name = DLLoc::T(TargetChar->GetDisplayName());   // localization_sk
		Info.Level = FMath::Max(1, TargetChar->GetCharacterLevel());
	}

	// Players
	if (const APawn* Pawn = Cast<APawn>(Target))
	{
		if (const APlayerState* PS = Pawn->GetPlayerState())
		{
			Info.bIsPlayer = true;
			Info.Stars = 0;
			Info.Name = FText::FromString(PS->GetPlayerName());
			Info.bAggressive = false;
			Info.bIsAlly = AreAllies(PS, Viewer ? Viewer->PlayerState.Get() : nullptr);
			// Social pack: the equipped title under the name.
			if (const UDLTitleComponent* Titles = UDLTitleComponent::FindFor(PS)) { Info.Subtitle = Titles->GetEquippedTitleText(); }
			return Info; // level and title come from the character profile (filled by the progression pack later)
		}
	}

#if DL_HUD_WITH_ENEMYAI
	if (const UDLEnemyBrainComponent* Brain = Target->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		Info.Name = DLLoc::T(Brain->GetDisplayName());   // localization_sk
		Info.NameColor = Brain->GetNameColour();
		Info.Level = Brain->GetLevel();
		Info.Stars = FMath::Clamp(Brain->GetStars(), 0, 5);
		Info.bAggressive = Brain->GetDisposition() == EDLEnemyDisposition::Hostile;
		Info.bEnraged = Brain->IsEnraged();
		Info.TargetOfTarget = Brain->GetCurrentTarget();
		switch (Brain->GetRank())
		{
		case EDLEnemyRank::Critter: Info.Stars = 0; Info.Subtitle = NSLOCTEXT("DLHUD", "Critter", "Critter"); break;
		case EDLEnemyRank::Elite:   Info.Subtitle = NSLOCTEXT("DLHUD", "Elite", "Elite"); break;
		case EDLEnemyRank::Named:   Info.Subtitle = NSLOCTEXT("DLHUD", "Named", "Named"); break;
		case EDLEnemyRank::Boss:    Info.Subtitle = NSLOCTEXT("DLHUD", "Boss", "Boss"); break;
		default: break;
		}
		DLHUDAdaptersApplyBossAffix(Target, Info);
		return Info;
	}
#endif
	// Prototype enemies (no pack brain): same rules as the canvas HUD. Aggressive = red bar, stars from the enemy.
	if (const ADLEnemyCharacter* Enemy = Cast<ADLEnemyCharacter>(Target))
	{
		Info.bAggressive = Enemy->IsAggressive();
		Info.Stars = FMath::Clamp(Enemy->GetStarCount(), 0, 5);
		switch (Enemy->GetRank())
		{
		case EDLEnemyRank::Critter: Info.Stars = 0; Info.Subtitle = NSLOCTEXT("DLHUD", "Critter", "Critter"); break;
		case EDLEnemyRank::Elite:   Info.NameColor = DLUtil::RarityColor(EDLRarity::Rare); Info.Subtitle = NSLOCTEXT("DLHUD", "Elite", "Elite"); break;
		case EDLEnemyRank::Named:   Info.Stars = FMath::Max(Info.Stars, 2); Info.Subtitle = NSLOCTEXT("DLHUD", "Named", "Named"); break;
		case EDLEnemyRank::Boss:    Info.NameColor = DLUtil::RarityColor(EDLRarity::Legendary); Info.Subtitle = NSLOCTEXT("DLHUD", "Boss", "Boss"); break;
		default: break;
		}
		DLHUDAdaptersApplyBossAffix(Target, Info);
		return Info;
	}
	// NPCs without a brain (town folk, training dummies): yellow bar, 1 star
	Info.bAggressive = false;
	return Info;
}

// ============================================================================= death

bool GetLifeState(const AActor* Hero, int32& OutState, float& OutReviveSecondsLeft, int32& OutFreeRevives)
{
	OutState = 0; OutReviveSecondsLeft = 0.f; OutFreeRevives = 0;
#if DL_HUD_WITH_DEATH
	if (const UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero))
	{
		OutState = static_cast<int32>(Death->GetLifeState()); // Alive 0, Downed 1, Dead 2
		OutReviveSecondsLeft = Death->GetReviveSecondsLeft();
		OutFreeRevives = Death->GetFreeRevives();
		return true;
	}
#endif
	return false;
}

void RequestUseFreeRevive(AActor* Hero)
{
#if DL_HUD_WITH_DEATH
	if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero))
	{
		Death->RequestUseFreeRevive();
	}
#endif
}

// ============================================================================= party

TArray<APlayerState*> GetPartyOthers(APlayerState* Me)
{
	TArray<APlayerState*> Out;
#if DL_HUD_WITH_PARTY
	if (const UDLPartyComponent* Parties = UDLPartyComponent::Get(Me))
	{
		if (const FDLParty* Party = Parties->FindPartyOf(Me))
		{
			for (APlayerState* PS : Party->Members)
			{
				if (PS && PS != Me) { Out.Add(PS); }
			}
		}
	}
#endif
	return Out;
}

TArray<TArray<APlayerState*>> GetAllianceOtherParties(APlayerState* Me)
{
	TArray<TArray<APlayerState*>> Out;
#if DL_HUD_WITH_PARTY
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(Me);
	const FDLParty* Mine = Parties ? Parties->FindPartyOf(Me) : nullptr;
	const FDLAlliance* Alliance = (Mine && Mine->AllianceId.IsValid()) ? Parties->FindAlliance(Mine->AllianceId) : nullptr;
	if (!Alliance)
	{
		return Out;
	}
	for (const FGuid& Id : Alliance->PartyIds)
	{
		if (Id == Mine->PartyId) { continue; }
		if (const FDLParty* Other = Parties->FindParty(Id))
		{
			TArray<APlayerState*>& Group = Out.AddDefaulted_GetRef();
			for (APlayerState* PS : Other->Members) { if (PS) { Group.Add(PS); } }
		}
	}
#endif
	return Out;
}

TArray<APlayerState*> GetMeterGroup(APlayerState* Me, bool bWholeAlliance)
{
#if DL_HUD_WITH_PARTY
	if (const UDLPartyComponent* Parties = UDLPartyComponent::Get(Me))
	{
		return Parties->GetGroupMembers(Me, bWholeAlliance);
	}
#endif
	TArray<APlayerState*> Solo;
	if (Me) { Solo.Add(Me); }
	return Solo;
}

bool IsPartyLeader(const APlayerState* PS)
{
#if DL_HUD_WITH_PARTY
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(PS);
	return Parties && Parties->IsPartyLeader(PS);
#else
	return false;
#endif
}

bool AreAllies(const APlayerState* A, const APlayerState* B)
{
	if (!A || !B) { return false; }
	if (A == B) { return true; }
#if DL_HUD_WITH_PARTY
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(A);
	return Parties && Parties->AreAllies(A, B);
#else
	return false;
#endif
}

bool BindPartiesChanged(const UObject* WorldContext, UObject* Listener, FName FunctionName)
{
#if DL_HUD_WITH_PARTY
	if (UDLPartyComponent* Parties = UDLPartyComponent::Get(WorldContext))
	{
		FScriptDelegate D;
		D.BindUFunction(Listener, FunctionName);
		Parties->OnPartiesChanged.AddUnique(D);
		return true;
	}
#endif
	return false;
}

void UnbindPartiesChanged(const UObject* WorldContext, UObject* Listener)
{
#if DL_HUD_WITH_PARTY
	if (UDLPartyComponent* Parties = UDLPartyComponent::Get(WorldContext))
	{
		Parties->OnPartiesChanged.RemoveAll(Listener);
	}
#endif
}

// ============================================================================= quests

UTexture2D* GetFogTexture(const UObject* WorldContext)
{
#if DL_HUD_WITH_QUESTS
	if (UDLExplorationComponent* Exp = UDLExplorationComponent::GetLocal(WorldContext))
	{
		return Exp->GetFogTexture();
	}
#endif
	return nullptr;
}

bool BindFogUpdated(const UObject* WorldContext, UObject* Listener, FName FunctionName)
{
#if DL_HUD_WITH_QUESTS
	if (UDLExplorationComponent* Exp = UDLExplorationComponent::GetLocal(WorldContext))
	{
		FScriptDelegate D;
		D.BindUFunction(Listener, FunctionName);
		Exp->OnFogUpdated.AddUnique(D);
		return true;
	}
#endif
	return false;
}

void UnbindFogUpdated(const UObject* WorldContext, UObject* Listener)
{
#if DL_HUD_WITH_QUESTS
	if (UDLExplorationComponent* Exp = UDLExplorationComponent::GetLocal(WorldContext))
	{
		Exp->OnFogUpdated.RemoveAll(Listener);
	}
#endif
}

TArray<FDLHUDMapMarker> GetQuestMarkers(const UObject* WorldContext)
{
	TArray<FDLHUDMapMarker> Out;
#if DL_HUD_WITH_QUESTS
	for (const FDLQuestMapMarker& M : UDLQuestUILibrary::BuildMapMarkers(WorldContext, /*bIncludeGivers*/ true, /*bOnlyTracked*/ false))
	{
		FDLHUDMapMarker& H = Out.AddDefaulted_GetRef();
		H.Location = M.Location;
		H.bTracked = M.bTracked;
		H.Color = UDLQuestUILibrary::GetMarkerColour(M.Type);
		if (M.bWaystone)
		{
			H.Kind = EDLMinimapMarkerKind::Waystone;
			H.Color = M.bAttuned ? FLinearColor(0.4480f, 0.1706f, 1.0000f) /* sRGB #B273FF */ : FLinearColor(0.1706f, 0.1473f, 0.2140f) /* sRGB #736B80 */;
			continue;
		}
		switch (M.Type)
		{
		case EQuestMarker::Yellow: H.Kind = EDLMinimapMarkerKind::QuestCampaign; break;
		case EQuestMarker::Blue:   H.Kind = EDLMinimapMarkerKind::QuestBoard; break;
		case EQuestMarker::Red:    H.Kind = EDLMinimapMarkerKind::QuestUltimate; break;
		case EQuestMarker::Black:  H.Kind = EDLMinimapMarkerKind::QuestBlack; break;
		default:                   H.Kind = EDLMinimapMarkerKind::QuestSide; break;
		}
		if (M.bTracked && M.Radius_m > 0.f)
		{
			H.Kind = EDLMinimapMarkerKind::QuestObjective;
		}
		else if (M.Glyph == EDLMarkerGlyph::TurnIn)
		{
			H.Kind = EDLMinimapMarkerKind::QuestTurnIn;   // map_icons_8dec: "?" icon for quests ready to hand in
		}
	}
#endif
	// map_icons_8dec: merchants, blacksmiths, enchanters, crafters, stables, inns, ferries in uncovered towns
	UDLMapServicesSubsystem::AppendServiceMarkers(WorldContext, Out);
	return Out;
}

} // namespace DLHUDAdapters
