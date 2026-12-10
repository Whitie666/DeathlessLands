// DeathlessLands - the only file in the HUD that includes other packs (enemy AI, core-systems death, online party,
// settings keybinds/devices). Each bridge compiles only when that pack's header is in the project (__has_include),
// so the HUD builds on its own and lights up as the other packs are merged.
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDTypes.h"

class AActor;
class APlayerState;
class APlayerController;
class ULocalPlayer;
struct FSlateBrush;
class UTexture2D;

namespace DLHUDAdapters
{
	// ---- input (settings pack) ----
	/** Current key label for a mapping name ("1", "Q", "LMB", "A"). Empty if unbound or the settings pack is missing. */
	DEATHLESSLANDS_API FText GetKeyLabel(const ULocalPlayer* LP, FName MappingName, const FSlateBrush** OutGlyph = nullptr);
	DEATHLESSLANDS_API bool IsUsingGamepad(const ULocalPlayer* LP);
	/** Live layer prefix of a mapping row in the current device's names ("L1 +", "LB + LT +", "Ctrl +").
	 *  Empty when the row has no layer, no metadata, or the settings pack is missing. */
	DEATHLESSLANDS_API FText GetLayerPrefix(const ULocalPlayer* LP, FName MappingName);
	/** True while the relic bar modifier (row Layer.Relic) is a Shift key, or when it cannot be read: the bar shows the ⇧ glyph. */
	DEATHLESSLANDS_API bool IsRelicModifierShift(const ULocalPlayer* LP);

	// ---- targets (enemy-ai pack + player states) ----
	DEATHLESSLANDS_API FDLHUDTargetInfo GetTargetInfo(const AActor* Target, const APlayerController* Viewer);

	// ---- death (core-systems pack) ----
	/** 0 alive, 1 downed, 2 dead. False if the actor has no death component. */
	DEATHLESSLANDS_API bool GetLifeState(const AActor* Hero, int32& OutState, float& OutReviveSecondsLeft, int32& OutFreeRevives);
	DEATHLESSLANDS_API void RequestUseFreeRevive(AActor* Hero);

	// ---- party (online pack) ----
	/** Your party without you (in join order), max 3. */
	DEATHLESSLANDS_API TArray<APlayerState*> GetPartyOthers(APlayerState* Me);
	/** The other parties of your alliance, each a list of members. Empty when not in an alliance. */
	DEATHLESSLANDS_API TArray<TArray<APlayerState*>> GetAllianceOtherParties(APlayerState* Me);
	/** Everyone the DPS meter should list: you + party, or the whole alliance. */
	DEATHLESSLANDS_API TArray<APlayerState*> GetMeterGroup(APlayerState* Me, bool bWholeAlliance);
	DEATHLESSLANDS_API bool IsPartyLeader(const APlayerState* PS);
	DEATHLESSLANDS_API bool AreAllies(const APlayerState* A, const APlayerState* B);
	/** Bind fn to "parties changed" (returns false if the party component is not there yet: try again later). */
	DEATHLESSLANDS_API bool BindPartiesChanged(const UObject* WorldContext, UObject* Listener, FName FunctionName);
	DEATHLESSLANDS_API void UnbindPartiesChanged(const UObject* WorldContext, UObject* Listener);

	// ---- quests (quest pack: fog of war + map markers) ----
	/** 512x512 G8 fog mask over the 16 km world (255 = revealed), or null. UV = (WorldXY_cm + 800000) / 1600000. */
	DEATHLESSLANDS_API UTexture2D* GetFogTexture(const UObject* WorldContext);
	DEATHLESSLANDS_API bool BindFogUpdated(const UObject* WorldContext, UObject* Listener, FName FunctionName);
	DEATHLESSLANDS_API void UnbindFogUpdated(const UObject* WorldContext, UObject* Listener);
	/** Quest givers, turn-ins, tracked objectives and Waystones for the minimap. */
	DEATHLESSLANDS_API TArray<FDLHUDMapMarker> GetQuestMarkers(const UObject* WorldContext);
}
