// DeathlessLands (g7 R5) - town buildings and vendors from actor tags, so no Blueprint edits are needed (breaches README
// step 8, inventory README step 5). Server only; ADLTown runs it at BeginPlay and again every RescanSeconds for
// buildings that stream in later.
//   Actor tag "SVC_<Row>" (a DT_TownServices row: SVC_Blacksmith, SVC_SkillSwap, SVC_CraftBench, SVC_GemCutter,
//   SVC_QuestBoard, SVC_Healer, SVC_Vendor, SVC_Stable) inside the town radius -> UDLRaidTargetComponent with that
//   ServiceRow (raiders target it, a ruin closes the service, it can be repaired).
//   Actor tag "DLVendor:<VendorId>" (a DT_Vendors row, e.g. DLVendor:V_Hearthmere_General) on a replicated actor (an NPC)
//   -> UDLVendorComponent with that VendorId (the Royal UI interact key opens the shop).
// Actors that already carry the component are left alone (a hand-made BP wins).
#pragma once

#include "CoreMinimal.h"

class ADLTown;

namespace DLTownAutoSetup
{
	DEATHLESSLANDS_API void ScanTown(ADLTown* Town);
	/** ScanTown now and every RescanSeconds while the town lives. */
	DEATHLESSLANDS_API void StartForTown(ADLTown* Town, float RescanSeconds = 15.f);
}
