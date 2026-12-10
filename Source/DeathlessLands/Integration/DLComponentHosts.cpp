// DeathlessLands - see header.
#include "Integration/DLComponentHosts.h"

#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"

#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Environment/DLEnvironmentHazardComponent.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "Crafting/DLSkillSupportComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Crafting/DLCraftingComponent.h"
#include "Traversal/DLGliderComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "Traversal/DLMountComponent.h"
#include "HUD/DLMinimapWidget.h"
#include "HUD/DLStatusEffects.h"
#include "HUD/DLCombatMeter.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLRelicBarComponent.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLDialogueComponent.h"
#include "Quests/DLQuestControlsComponent.h"
#include "Panels/DLChat.h"   // ui_panels: chat
#include "AI/DLThreatCueComponent.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Breach/DLWorldEventsPlayerComponent.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Breach/DLDefensePlacementComponent.h"   // g7 R5
#include "Breach/DLWorldEventsHUDComponent.h"     // g7 R5
#include "Audio/DLHeroVoiceComponent.h"           // g7 R5
#include "Online/DLSocialComponent.h"
#include "Online/DLPartyComponent.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Audio/DLAmbienceComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLTradeComponent.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLTitleComponent.h"
#include "Social/DLLeaderboardComponent.h"
#include "Social/DLDuelComponent.h"
#include "Audio/DLMusicComponent.h"
#include "Audio/DLFootstepComponent.h"
#include "Audio/DLCreatureVoiceComponent.h"
#include "Gear/DLGearVisualComponent.h"
#include "Codex/DLCodexComponent.h"
#include "RedUltimates/DLRedUltimateComponent.h"   // boss_ultimates

namespace DLHostsPrivate
{
	template <typename T>
	T* AddOnce(UObject* Self, const TCHAR* Name)
	{
		// Must run inside the owner's constructor (CreateDefaultSubobject rule).
		return Self->CreateDefaultSubobject<T>(FName(Name));
	}
}

void DLHosts::AddHeroComponents(ACharacter* Self)
{
	using namespace DLHostsPrivate;
	if (!Self) { return; }
	AddOnce<UDLDeathComponent>(Self, TEXT("DLDeath"));
	AddOnce<UDLEnvironmentHazardComponent>(Self, TEXT("DLEnvironmentHazard"));
	AddOnce<UDLSkillSupportComponent>(Self, TEXT("DLSkillSupport"));
	AddOnce<UDLGliderComponent>(Self, TEXT("DLGlider"));
	AddOnce<UDLFallDamageComponent>(Self, TEXT("DLFallDamage"));
	AddOnce<UDLMountComponent>(Self, TEXT("DLMount"));
	if (UDLMinimapMarkerComponent* Marker = AddOnce<UDLMinimapMarkerComponent>(Self, TEXT("DLMinimapMarker")))
	{
		// Hero marker: party arrow that sticks to the map edge. The minimap shows it only for your party
		// (alliance members as AllianceMember, strangers not at all).
		Marker->Kind = EDLMinimapMarkerKind::PartyMember;
		Marker->bClampToEdge = true;
		Marker->bRotateWithActor = true;
		Marker->Priority = 40;
	}
	AddOnce<UDLStatusEffectComponent>(Self, TEXT("DLStatusEffects"));
	AddOnce<UDLFootstepComponent>(Self, TEXT("DLFootsteps"));
	AddOnce<UDLGearVisualComponent>(Self, TEXT("DLGearVisual"));   // worn armor, fed by DLGear::SyncFromInventory
	AddOnce<UDLHeroVoiceComponent>(Self, TEXT("DLHeroVoice"));     // g7 R5: hurt / downed / death / fall / drown barks (local only)
}

void DLHosts::AddPlayerStateComponents(APlayerState* Self)
{
	using namespace DLHostsPrivate;
	if (!Self) { return; }
	AddOnce<UDLSkillComponent>(Self, TEXT("DLSkills"));
	AddOnce<UDLRelicBarComponent>(Self, TEXT("DLRelicBar"));
	AddOnce<UDLQuestComponent>(Self, TEXT("DLQuests"));
	AddOnce<UDLExplorationComponent>(Self, TEXT("DLExploration"));
	AddOnce<UDLCombatMeterComponent>(Self, TEXT("DLCombatMeter"));
	AddOnce<UDLDungeonLockoutComponent>(Self, TEXT("DLDungeonLockout"));
	AddOnce<UDLPairedUltimateComponent>(Self, TEXT("DLPairedUltimate"));
	AddOnce<UDLInventoryComponent>(Self, TEXT("DLInventory"));
	AddOnce<UDLTradeComponent>(Self, TEXT("DLTrade"));
	AddOnce<UDLHeroStatsComponent>(Self, TEXT("DLHeroStats"));
	AddOnce<UDLTitleComponent>(Self, TEXT("DLTitles"));
	AddOnce<UDLCodexComponent>(Self, TEXT("DLCodex"));
	AddOnce<UDLRedUltimateComponent>(Self, TEXT("DLRedUltimate"));   // boss_ultimates
}

void DLHosts::AddPlayerControllerComponents(APlayerController* Self)
{
	using namespace DLHostsPrivate;
	if (!Self) { return; }
	AddOnce<UDLDialogueComponent>(Self, TEXT("DLDialogue"));
	AddOnce<UDLQuestControlsComponent>(Self, TEXT("DLQuestControls"));   // R5: J journal, T emote, B Return picker, quest overlay
	AddOnce<UDLThreatCueComponent>(Self, TEXT("DLThreatCue"));
	AddOnce<UDLCraftingComponent>(Self, TEXT("DLCrafting"));
	AddOnce<UDLWorldEventsPlayerComponent>(Self, TEXT("DLWorldEventsPlayer"));
	AddOnce<UDLDefensePlacementComponent>(Self, TEXT("DLDefensePlacement"));   // g7 R5: defence ghost (T) + paid repair
	AddOnce<UDLWorldEventsHUDComponent>(Self, TEXT("DLWorldEventsHUD"));       // g7 R5: event banners + markers on the HUD
	AddOnce<UDLSocialComponent>(Self, TEXT("DLSocial"));
	AddOnce<UDLAmbienceComponent>(Self, TEXT("DLAmbience"));
	AddOnce<UDLMusicComponent>(Self, TEXT("DLMusic"));
	AddOnce<UDLLeaderboardComponent>(Self, TEXT("DLLeaderboards"));
	AddOnce<UDLDuelComponent>(Self, TEXT("DLDuels"));
	AddOnce<UDLChatComponent>(Self, TEXT("DLChat"));   // ui_panels: Enter / chat box, /p /a /w /r
}

void DLHosts::AddGameStateComponents(AGameStateBase* Self)
{
	using namespace DLHostsPrivate;
	if (!Self) { return; }
	AddOnce<UDLWorldEnvironmentComponent>(Self, TEXT("DLWorldEnvironment"));
	AddOnce<UDLStoryStateComponent>(Self, TEXT("DLStoryState"));
	AddOnce<UDLWorldEventsComponent>(Self, TEXT("DLWorldEvents"));
	AddOnce<UDLPartyComponent>(Self, TEXT("DLParty"));
}

void DLHosts::AddEnemyComponents(APawn* Self)
{
	using namespace DLHostsPrivate;
	if (!Self) { return; }
	AddOnce<UDLEnemyBrainComponent>(Self, TEXT("DLEnemyBrain"));
	AddOnce<UDLFallDamageComponent>(Self, TEXT("DLFallDamage"));
	AddOnce<UDLStatusEffectComponent>(Self, TEXT("DLStatusEffects"));
	AddOnce<UDLMinimapMarkerComponent>(Self, TEXT("DLMinimapMarker"));
	AddOnce<UDLFootstepComponent>(Self, TEXT("DLFootsteps"));
	AddOnce<UDLCreatureVoiceComponent>(Self, TEXT("DLCreatureVoice"));
}
