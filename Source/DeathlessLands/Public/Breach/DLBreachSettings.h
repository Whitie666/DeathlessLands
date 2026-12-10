// Project Settings > Game > DeathlessLands Breaches & Raids. Saved to Config/DefaultGame.ini.
// Every number here is a tuning knob from the world-loop doc; (guess) values are marked in the README.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "Breach/DLBreachTypes.h"
#include "DLBreachSettings.generated.h"

class UDataTable;
class UGameplayEffect;
class UStateTree;
class USoundBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Breaches & Raids"))
class DEATHLESSLANDS_API UDLBreachSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLBreachSettings* Get() { return GetDefault<UDLBreachSettings>(); }

	/** PlayerDeadTag, or State.Dead when the ini leaves it empty (resolved at use time, not in the CDO). */
	FGameplayTag GetPlayerDeadTag() const;
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---- Tables -------------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLBreachTierRow"))
	TSoftObjectPtr<UDataTable> TiersTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLBreachModifierRow"))
	TSoftObjectPtr<UDataTable> ModifiersTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLBreachThemeRow"))
	TSoftObjectPtr<UDataTable> ThemesTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLBreachRoomRow"))
	TSoftObjectPtr<UDataTable> RoomsTable;
	/** DT_DefenseBehaviours (this pack). The recipes and base numbers live in the crafting pack's DT_TownDefenses. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLDefenseBehaviourRow"))
	TSoftObjectPtr<UDataTable> DefenseBehavioursTable;
	/** The crafting pack's DT_TownDefenses (FDLTownDefenseRow): recipe, base damage, radius, interval, duration, HP. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownDefenseRow"))
	TSoftObjectPtr<UDataTable> DefensesTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownServiceRow"))
	TSoftObjectPtr<UDataTable> TownServicesTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLRareBossRow"))
	TSoftObjectPtr<UDataTable> RareBossesTable;
	/** world/DT_WorldRegions (FWorldRegionsRow): bounds, min level, elite flag. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.WorldRegionsRow"))
	TSoftObjectPtr<UDataTable> RegionsTable;
	/** world/DT_WorldBosses (FWorldBossesRow): fixed world bosses on a game-hour timer. Optional. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.WorldBossesRow"))
	TSoftObjectPtr<UDataTable> WorldBossesTable;

	// ---- Clock --------------------------------------------------------------------------------

	/** Real seconds per in-game hour (in-game day = 4 real hours -> 600). Used for world boss timers. */
	UPROPERTY(Config, EditAnywhere, Category = "Clock", meta = (Units = "s")) float RealSecondsPerGameHour = 600.f;

	// ---- Breach spawning ----------------------------------------------------------------------

	/** One roll per occupied region per hour, at a random moment (Whitie). */
	UPROPERTY(Config, EditAnywhere, Category = "Breach", meta = (Units = "s")) float RegionRollPeriod_s = 3600.f;
	/** A region counts as occupied if a player was in it within this many seconds of its roll. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach", meta = (Units = "s")) float OccupiedGrace_s = 600.f;
	/** Max open Breaches owned by one occupied region (guess: 1). */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") int32 MaxOpenPerRegion = 1;
	/** Whitie 7 Dec: no Breach opens on its own until at least one hero online (on the map now) has this level.
	 *  Checked at each region's hourly roll; while closed the roll waits inside its hour and fires as soon as the gate
	 *  opens (missed hours are not banked). Open Breaches are never removed. 0 or 1 = gate off. Console: DL.Breach.Gate. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach", meta = (ClampMin = "0")) int32 MinHeroLevelForBreaches = 10;
	/** Quest / campaign Breaches (OpenScriptedBreach) also wait for the gate. Off (default) = quest Breaches always open. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") bool bGateScriptedBreaches = false;
	/** How far (region graph steps) a Breach may open from the player's region (Whitie: 2). */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") int32 MaxRegionDistance = 2;
	/** Weights for distance 0, 1, 2 (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") TArray<float> RegionDistanceWeights = { 60.f, 30.f, 10.f };
	/** An anchor must be this far from every player and every open Breach. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach", meta = (Units = "m")) float MinAnchorDistance_m = 150.f;
	/** Timer only runs while a player is in the Breach's region or next to it (doc fairness rule). Off = runs while anyone is online. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") bool bTimerOnlyWhenRegionOccupied = false;
	/** Seconds a cleared Breach stays open so the party can loot and leave. */
	UPROPERTY(Config, EditAnywhere, Category = "Breach", meta = (Units = "s")) float ClearedGrace_s = 120.f;
	/** Breach portal actor (BP child of ADLBreachPortal with the VFX). */
	UPROPERTY(Config, EditAnywhere, Category = "Breach") TSoftClassPtr<class ADLBreachPortal> PortalClass;
	UPROPERTY(Config, EditAnywhere, Category = "Breach") TSoftClassPtr<class ADLBreachHeart> HeartClass;
	UPROPERTY(Config, EditAnywhere, Category = "Breach") TSoftClassPtr<class ADLBreachChest> ChestClass;
	UPROPERTY(Config, EditAnywhere, Category = "Breach") TSoftClassPtr<class ADLBreachExit> ExitClass;

	// ---- Breach interiors ----------------------------------------------------------------------

	/** Interiors are built off-map: slot i sits at Origin + (i % Columns, i / Columns) * SlotSpacing.
	 *  Default: over the ocean beyond the SE corner of the 16 km map, 2.5 km up (below the cloud layer, above height fog). */
	UPROPERTY(Config, EditAnywhere, Category = "Interior") FVector InteriorOrigin = FVector(1050000.0, 1050000.0, 250000.0);
	UPROPERTY(Config, EditAnywhere, Category = "Interior", meta = (Units = "cm")) float SlotSpacing_cm = 160000.f;   // 1.6 km: an SS layout reaches up to ~17 cells (680 m) from its entrance (simulate_layout.py)
	UPROPERTY(Config, EditAnywhere, Category = "Interior") int32 SlotColumns = 6;
	UPROPERTY(Config, EditAnywhere, Category = "Interior") int32 MaxSlots = 24;
	/** Grid cell size: every room module must fit inside it with its doors at the edge centres. */
	UPROPERTY(Config, EditAnywhere, Category = "Interior", meta = (Units = "cm")) float RoomCellSize_cm = 4000.f;
	/** Room enemies spawn when a player comes this close to the room centre (lazy rooms). */
	UPROPERTY(Config, EditAnywhere, Category = "Interior", meta = (Units = "m")) float RoomWakeRadius_m = 35.f;
	/** Interior is torn down this long after the last player leaves an Open Breach (rebuilt on next entry). */
	UPROPERTY(Config, EditAnywhere, Category = "Interior", meta = (Units = "s")) float EmptyInteriorTeardown_s = 300.f;
	/** Rooms are sealed (door caps up) while their enemies live. */
	UPROPERTY(Config, EditAnywhere, Category = "Interior") bool bSealRoomsInCombat = false;

	// ---- Raids ----------------------------------------------------------------------------------

	/** +50% budget per extra player online (confirmed). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") float BudgetPerExtraPlayer = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid") int32 BudgetPlayerCap = 16;
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float WarningSeconds = 90.f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float WaveIntervalMin_s = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float WaveIntervalMax_s = 45.f;
	/** Next wave comes this soon after the current wave is wiped out. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float WaveClearedNext_s = 10.f;
	/** Live raider cap (doc: 60). Waves queue behind it. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") int32 LiveRaiderCap = 60;
	/** A second overflow during a raid adds its budget plus this much (+25%, guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") float StackedOverflowBonus = 0.25f;
	/** No raid in the first minutes of a session (doc fairness rule): overflow waits. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float NoRaidFirstSessionSeconds = 900.f;
	/** Raiders spawn on the lane this far outside the gate. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "m")) float WaveSpawnOutsideGate_m = 120.f;
	/** Town counts as abandoned when no player is inside its radius this long while raiders live -> wiped. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float AbandonedSeconds = 120.f;
	/** Give up and call it a defeat after this long in the Waves phase. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float MaxWavesPhase_s = 1500.f;
	/** Structure damage per raider per second = cost points x this (buildings 1500, barricade 800). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") float StructureDamagePerCostPerSec = 4.f;
	/** Paragon / Warden structure damage per second. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") float BossStructureDamagePerSec = 120.f;
	/** Town NPCs come back after 24 in-game hours = 4 real hours of server time. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float TownRespawnActiveSeconds = 14400.f;
	/** Defender's cache: vendors 10% cheaper for 30 min (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") float MoraleVendorDiscount = 0.1f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid", meta = (Units = "s")) float MoraleSeconds = 1800.f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid") FName DefenderCacheLootSource = TEXT("LS_TownDefenseReward");
	/** g7 R5: DLTownAutoSetup gives runtime-spawned ADLTownNPCs whose Services contain "Vendor" a UDLVendorComponent.
	 *  VendorId by NPCId first (e.g. NPC_GrimTallow -> V_Hearthmere_General), then by the town's TownId, then
	 *  DefaultNPCVendorId. Ini: NPCVendorIds=(("NPC_Brannik", "V_Hearthmere_Smith")) */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") TMap<FName, FName> NPCVendorIds;
	UPROPERTY(Config, EditAnywhere, Category = "Raid") TMap<FName, FName> TownVendorIds;
	UPROPERTY(Config, EditAnywhere, Category = "Raid") FName DefaultNPCVendorId = TEXT("V_Town_General");
	/** StateTree for raiders (copy of ST_Enemy_Base with the DL Raid tasks, see README). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") TSoftObjectPtr<UStateTree> RaiderStateTree;
	/** Aggro profile for raiders / marchers (no leash home: rows AP_Raider, AP_Marcher). */
	UPROPERTY(Config, EditAnywhere, Category = "Raid") FName RaiderAggroProfile = TEXT("AP_Raider");
	UPROPERTY(Config, EditAnywhere, Category = "Raid") FName MarcherAggroProfile = TEXT("AP_Marcher");

	// ---- SS march -------------------------------------------------------------------------------

	/** Share of the SS budget that walks with the boss as escort (guess). The rest comes as town waves. */
	UPROPERTY(Config, EditAnywhere, Category = "March") float EscortBudgetFrac = 0.25f;
	/** Beyond this distance from every player the march moves "virtually" (teleport along the route, no AI). */
	UPROPERTY(Config, EditAnywhere, Category = "March", meta = (Units = "m")) float VirtualMarchBeyond_m = 130.f;
	/** The march clock pauses while the boss is fighting (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "March") bool bPauseMarchInCombat = true;
	/** Escort ring radius around the boss. */
	UPROPERTY(Config, EditAnywhere, Category = "March", meta = (Units = "m")) float EscortSpacing_m = 4.f;

	// ---- Rare bosses ----------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Rare boss", meta = (Units = "s")) float RareBossRollPeriod_s = 1800.f;
	UPROPERTY(Config, EditAnywhere, Category = "Rare boss") float RareBossChance = 0.15f;
	UPROPERTY(Config, EditAnywhere, Category = "Rare boss") bool bEnableWorldBossTimers = true;
	/** playtest_8dec (Whitie 8 Dec: "a lot of notifications for risen someone"): a world boss timer only runs, warns
	 *  ("stirs") and spawns ("has risen!") while the highest hero online is at most this many levels below the boss
	 *  (the 8 world bosses are level 56-66). While no hero is close enough the clock waits; once one is, the first spawn is
	 *  staggered again. 0 or less = old behaviour (always). */
	UPROPERTY(Config, EditAnywhere, Category = "Rare boss") int32 WorldBossMaxLevelGap = 15;

	// ---- Defences -------------------------------------------------------------------------------

	/** Same as DT_CraftingGlobals.MaxStandingDefensesPerPlayer. */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") int32 MaxDefensesPerPlayer = 3;
	/** Quality bonus on damage and duration: Common, Magic, Rare, Epic. Same as the crafting pack's DT_DefenseQuality (0, +15%, +30%, +50%). */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") TArray<float> QualityBonus = { 0.f, 0.15f, 0.3f, 0.5f };
	/** Damage and HP x (1 + this x crafter level). Same as DT_CraftingGlobals.DefenseScalePerCrafterLevel. */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") float DefenseScalePerCrafterLevel = 0.12f;
	/** Max distance from the player when placing. */
	UPROPERTY(Config, EditAnywhere, Category = "Defense", meta = (Units = "m")) float PlaceReach_m = 8.f;
	/** Minimum gap between two defences. */
	UPROPERTY(Config, EditAnywhere, Category = "Defense", meta = (Units = "m")) float MinGap_m = 1.5f;
	/** Placement allowed only inside a town's defence radius or within this distance of an active march route. 0 = anywhere. */
	UPROPERTY(Config, EditAnywhere, Category = "Defense", meta = (Units = "m")) float MarchRoutePlaceDistance_m = 80.f;
	UPROPERTY(Config, EditAnywhere, Category = "Defense") bool bPlaceAnywhere = false;
	/** GE with SetByCaller Data.Defense.Damage (your damage pipeline turns it into damage). */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") TSubclassOf<UGameplayEffect> DefenseDamageEffect;
	/** Duration GE with SetByCaller Data.Defense.Slow (0.4 = -40% move speed). */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") TSubclassOf<UGameplayEffect> DefenseSlowEffect;
	/** Instant GE with SetByCaller Data.Defense.Heal (absolute health). */
	UPROPERTY(Config, EditAnywhere, Category = "Defense") TSubclassOf<UGameplayEffect> DefenseHealEffect;

	// ---- GAS / player data ------------------------------------------------------------------------

	/** Player level attribute; the highest online hero sets Breach levels. Empty = use IDLPlayerLevelSource or 1. */
	UPROPERTY(Config, EditAnywhere, Category = "GAS") FGameplayAttribute PlayerLevelAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "GAS") FGameplayAttribute HealthAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "GAS") FGameplayAttribute MaxHealthAttribute;
	/** Tag on a dead / downed player (from core-systems death pack). */
	UPROPERTY(Config, EditAnywhere, Category = "GAS") FGameplayTag PlayerDeadTag;
	/** Boss HP scaling per extra player near a rare boss (SetByCaller Data.Enemy.HPMult already exists). */
	UPROPERTY(Config, EditAnywhere, Category = "GAS") TSubclassOf<UGameplayEffect> BossPlayerScalingEffect;

	// ---- Save -----------------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Save") FString SaveSlot = TEXT("DLWorldEvents");
	UPROPERTY(Config, EditAnywhere, Category = "Save", meta = (Units = "s")) float AutoSaveInterval_s = 60.f;

	// ---- Audio (optional; the HUD can also react to announcements itself) --------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Audio") TMap<EDLWorldAnnouncement, TSoftObjectPtr<USoundBase>> AnnouncementSounds;
};
