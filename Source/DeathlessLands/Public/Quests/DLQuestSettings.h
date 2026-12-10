// Project Settings > Game > DeathlessLands Quests. Stored in DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLQuestSettings.generated.h"

class UDataTable;
class UGameplayEffect;
class UUserWidget;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Quests"))
class DEATHLESSLANDS_API UDLQuestSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLQuestSettings() { CategoryName = TEXT("Game"); }
	static const UDLQuestSettings* Get() { return GetDefault<UDLQuestSettings>(); }

	// ---------------- Tables (import from code/quests/Data) ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.QuestRow"))
	TSoftObjectPtr<UDataTable> Quests;              // DT_AllQuests.json (FQuestRow)
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLDialogueRow"))
	TSoftObjectPtr<UDataTable> Dialogue;            // DT_AllDialogue
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestNPCRow"))
	TSoftObjectPtr<UDataTable> NPCs;                // DT_AllNPCs
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestPOIRow"))
	TSoftObjectPtr<UDataTable> POIs;                // DT_QuestPOIs
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.WorldLocationsRow"))
	TSoftObjectPtr<UDataTable> Locations;           // world/datatables/DT_WorldLocations (FWorldLocationsRow): discovery points
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLWaystoneRow"))
	TSoftObjectPtr<UDataTable> Waystones;           // DT_Waystones
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLAchievementRow"))
	TSoftObjectPtr<UDataTable> Achievements;        // DT_AllAchievements
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestChoiceRow"))
	TSoftObjectPtr<UDataTable> Choices;             // DT_QuestChoices
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestLootTableRow"))
	TSoftObjectPtr<UDataTable> QuestLootTables;     // quests/datatables/DT_QuestLootTables
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLFogCellRow"))
	TSoftObjectPtr<UDataTable> FogCells;            // DT_FogCells
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLFogRegionLegendRow"))
	TSoftObjectPtr<UDataTable> FogRegionLegend;     // DT_FogRegionLegend
	/** HF1: where quest items come from (kill, rank kill, pickup point, NPC). quests/datatables/DT_QuestItemSources. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestItemSourceRow"))
	TSoftObjectPtr<UDataTable> QuestItemSources;    // DT_QuestItemSources (FDLQuestItemSourceRow)
	/** HF1: world spawn rows a quest step spawns and watches (waves for Survive). quests/datatables/DT_QuestStepSpawns. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLQuestStepSpawnRow"))
	TSoftObjectPtr<UDataTable> QuestStepSpawns;     // DT_QuestStepSpawns (FDLQuestStepSpawnRow)

	// ---------------- XP ----------------
	/** XP needed for the next level: Base + PerLevel*(L-1). 1000 + 470*(L-1) gives the 10 + 4.7*(L-1) minute pacing (L50 ~ 4 h). */
	UPROPERTY(Config, EditAnywhere, Category = "XP") float XPToNextBase = 1000.f;
	UPROPERTY(Config, EditAnywhere, Category = "XP") float XPToNextPerLevel = 470.f;
	/** A quest pays at most this share of the hero's current level (balance 4 Dec: never a full level). */
	UPROPERTY(Config, EditAnywhere, Category = "XP", meta = (ClampMin = 0, ClampMax = 0.99)) float QuestXPCapOfLevel = 0.75f;
	/** Flat XP unit: discovery XP = DiscoverXPFrac x this. */
	UPROPERTY(Config, EditAnywhere, Category = "XP") float XPUnit = 1000.f;
	/** Static quests far below the hero give less XP (guess). Hero level - quest level >= this -> GreyQuestXPMult. 0 = off. */
	UPROPERTY(Config, EditAnywhere, Category = "XP") int32 GreyQuestLevelGap = 10;
	UPROPERTY(Config, EditAnywhere, Category = "XP", meta = (ClampMin = 0, ClampMax = 1)) float GreyQuestXPMult = 0.25f;

	// ---------------- Quests ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Quests") int32 MaxActiveQuests = 30;
	/** Accept / turn-in range to the NPC (or board). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") float TalkRange_m = 6.f;
	/** Party members inside this range of the event get group credit (kills, bosses, dungeon clears, Breaches, events). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") float PartyCreditRange_m = 120.f;
	/** Alliance quests (PartySize > 4) credit the whole alliance inside this range. */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") float AllianceCreditRange_m = 250.f;
	/** Objective types credited to the whole group. Everything else (Talk, Reach, Collect, Climb...) is personal. */
	/** Glide objectives need this tag on the hero (traversal pack). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") FName GlidingTag = TEXT("State.Gliding");
	UPROPERTY(Config, EditAnywhere, Category = "Quests") TArray<FName> GroupObjectiveTypes = {
		TEXT("Kill"), TEXT("KillTag"), TEXT("DefeatBoss"), TEXT("ClearDungeon"), TEXT("ClearRaid"), TEXT("CloseBreach"),
		TEXT("Survive"), TEXT("Defend"), TEXT("Break"), TEXT("Escort"), TEXT("WaitForNight"), TEXT("WaitForWeather") };
	/** Objective types the server checks by distance every exploration tick (target resolved through DT_QuestPOIs or a DLQuestPOI). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") TArray<FName> ProximityObjectiveTypes = {
		TEXT("Reach"), TEXT("Discover"), TEXT("Climb"), TEXT("Glide"), TEXT("Dive"), TEXT("Land"), TEXT("Pass"), TEXT("Follow"), TEXT("Track"),
		TEXT("Observe"), TEXT("Listen") };   // be there (Location) to watch / listen: server-checked, no longer client-trusted
	/** Daily reset of blue board quests, in UTC hours (guess: 06:00 UTC). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests", meta = (ClampMin = 0, ClampMax = 23)) int32 DailyResetHourUTC = 6;
	/** If the quest's giver has no DLQuestNPC in the loaded world, finish quests without the turn-in talk. */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") bool bAutoTurnInWhenGiverMissing = true;
	/** quest_markers_autostart (Whitie 7 Dec): a new hero gets these quests on spawn, no NPC visit (the prologue's first
	 *  campaign quest). Once per hero: a completed or active quest is never given again, and a loaded hero only gets
	 *  them when it has no quest history at all (heroes saved before this change). A first "Talk to <giver>" step is
	 *  kept (not skipped as at the giver), so the giver's marker and the tracker lead the hero to the first NPC. */
	UPROPERTY(Config, EditAnywhere, Category = "Quests") TArray<FName> StarterQuests = { TEXT("Q_Y00_01") };
	UPROPERTY(Config, EditAnywhere, Category = "Quests") bool bAutoStartStarterQuests = true;
	/** Seconds after spawn before the "New campaign quest" banner shows (the HUD and the loading fade come first). */
	UPROPERTY(Config, EditAnywhere, Category = "Quests", meta = (ClampMin = 0)) float StarterQuestToastDelay = 2.5f;
	/** Banner in the middle top of the screen whenever the hero takes a quest ("Quest accepted" + objective). */
	UPROPERTY(Config, EditAnywhere, Category = "UI") bool bQuestStartedBanner = true;
	/** NPC quest markers (UMG spec §7a): hidden beyond this distance; faded when a wall is between camera and NPC. */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (ClampMin = 5)) float NPCMarkerRange_m = 60.f;
	/** Campaign (yellow) givers and turn-ins are shown farther away, so the next step is easy to find. */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (ClampMin = 5)) float CampaignMarkerRange_m = 120.f;
	/** Name of the NPC under its quest marker within this distance (town NPCs have no nameplate). 0 = never. */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (ClampMin = 0)) float NPCMarkerNameRange_m = 25.f;
	/** Marker icon height in pixels at 1080p, close up (shrinks to 60% with distance). */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (ClampMin = 16)) float NPCMarkerSizePx = 46.f;
	/** "Reduce UI motion": no bobbing, turning ring, flicker or smoke; the glow stays. */
	UPROPERTY(Config, EditAnywhere, Category = "UI") bool bReduceMarkerMotion = false;

	// ---------------- UI (created on the local player by UDLDialogueComponent; empty or missing = not created) ----------------
	/** WBP_Dialogue (parent UDLDialogueWidgetBase). Without it the talk goes to the hero log (text fallback). */
	UPROPERTY(Config, EditAnywhere, Category = "UI") TSoftClassPtr<UUserWidget> DialogueWidgetClass;
	/** WBP_QuestJournal (parent UDLQuestJournalWidgetBase), created collapsed; UDLDialogueComponent::ToggleQuestJournal shows it. */
	UPROPERTY(Config, EditAnywhere, Category = "UI") TSoftClassPtr<UUserWidget> JournalWidgetClass;
	/** WBP_DiscoveryToast (parent UDLDiscoveryToastWidgetBase). */
	UPROPERTY(Config, EditAnywhere, Category = "UI") TSoftClassPtr<UUserWidget> ToastWidgetClass;

	// ---------------- Fog of war + discovery ----------------
	/** World square covered by the fog grid, in metres from the centre (16 x 16 km world = 8000). */
	UPROPERTY(Config, EditAnywhere, Category = "Fog") float WorldHalfSize_m = 8000.f;
	/** Cells per side. Must match DT_FogCells (512 -> 31.25 m cells, 32 KB per hero). */
	UPROPERTY(Config, EditAnywhere, Category = "Fog") int32 FogGridSize = 512;
	UPROPERTY(Config, EditAnywhere, Category = "Fog") float RevealRadius_m = 120.f;
	/** Standing on a vista / climb top reveals this radius (spec: vistas and signal fires reveal big chunks). */
	UPROPERTY(Config, EditAnywhere, Category = "Fog") float VistaRevealRadius_m = 600.f;
	UPROPERTY(Config, EditAnywhere, Category = "Fog") float ExplorationTickSeconds = 0.5f;
	/** Region counts as 100% uncovered at this fraction (cliffs and lakes nobody walks). */
	UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = 0.5, ClampMax = 1)) float RegionCompleteFraction = 0.95f;
	/** Hearthmere is revealed at the start. */
	UPROPERTY(Config, EditAnywhere, Category = "Fog") TArray<FName> StartRevealedLocations = { TEXT("T_Hearthmere") };
	UPROPERTY(Config, EditAnywhere, Category = "Fog") FName FirstStepsAchievement = TEXT("ACH_FirstSteps");
	UPROPERTY(Config, EditAnywhere, Category = "Fog") FName CartographerAchievement = TEXT("ACH_Cartographer");
	UPROPERTY(Config, EditAnywhere, Category = "Fog") FName AllTownsAchievement = TEXT("ACH_AllTowns");

	// ---------------- Return Spell ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") float ReturnChannelSeconds = 10.f;
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") float ReturnCooldownSeconds = 900.f;
	/** ACH_AllTowns halves the cooldown for that life. */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") float AllTownsCooldownMult = 0.5f;
	/** Gameplay events that cancel the channel (sent to the hero's ASC by the damage exec). Traversal pack name by default. */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") TArray<FName> ReturnCancelEvents = { TEXT("Event.Traversal.DamageTaken") };
	/** Tags that block starting the Return Spell (HUD pack's combat tag). */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") TArray<FName> ReturnBlockedTags = { TEXT("State.InCombat") };
	/** Moving more than this during the channel cancels it (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") float ReturnMaxMove_m = 1.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") TSoftClassPtr<UGameplayEffect> ReturnCooldownEffect;
	/** Waystones attuned by discovering their town (Whitie: "Return Spell teleports to any bigger town visited"). */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") bool bAttuneOnDiscover = true;
	/** Client waits for World Partition to stream the destination before the hero can move (seconds). */
	UPROPERTY(Config, EditAnywhere, Category = "Return Spell") float ArrivalStreamingTimeout = 12.f;
};
