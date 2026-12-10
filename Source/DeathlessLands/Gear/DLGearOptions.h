// DeathlessLands (g7 R5) - player-facing gear options and the preview-actor gear hookup (gear-visuals README step 6).
//   Show helmet: settings row "Show helmet" (SDLMenu) and console command "DL.ShowHelmet [0|1]" (no argument = toggle).
//   Both call UDLInventoryComponent::Server_SetHideFlags, which replicates, is saved with the hero and re-dresses
//   the pawn through DLGear::SyncFromInventory on every machine.
//   AttachPreviewGear: adds a UDLGearVisualComponent in preview mode to a preview actor (creator stage, a paper doll)
//   and dresses it from the local player's inventory when there is one.
#pragma once

#include "CoreMinimal.h"

class AActor;
class UDLGearVisualComponent;
class APlayerController;

namespace DLGearOptions
{
	/** True when the local hero's helmet is drawn (default true; also true with no hero yet). */
	DEATHLESSLANDS_API bool IsHelmetShown(const APlayerController* PC);
	/** Owning client or listen host: ask the server to show / hide the helmet. False if there is no inventory yet. */
	DEATHLESSLANDS_API bool SetHelmetShown(APlayerController* PC, bool bShown);
	/** Preview actor: add (once) a preview-mode gear component on its body mesh (component named "Body", else the first
	 *  skeletal mesh) and fill it from PC's inventory if there is one. Returns the component or null. */
	DEATHLESSLANDS_API UDLGearVisualComponent* AttachPreviewGear(AActor* PreviewActor, const APlayerController* PC);
}
