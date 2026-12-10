// Chat command router (group 6, fix pack R5). The tree has no C++ chat box yet, so this is the one place a chat
// input (BP chat widget, the chat thread's widget, or the console) hands each submitted line to.
//   /duel <name>              request a duel                    (UDLDuelComponent::HandleChatCommand)
//   /yield, /forfeit          give up the current duel          (UDLDuelComponent::HandleChatCommand)
//   /duel accept [name]       accept a pending duel request     (here)
//   /duel decline [name]      decline a pending duel request    (here)
//   /hud ...                  HUD layout commands               (UDLHUDSubsystem::HandleChatCommand)
// Console: DL.Chat <line>, DL.Duel <name|accept|decline>, DL.Yield.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLChatCommandRouter.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLChatCommandRouter : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Call from the chat input's OnTextCommitted before the line is sent as chat.
	 * Returns true when the line was a command and was used (do not send it as a chat message).
	 */
	UFUNCTION(BlueprintCallable, Category = "DL|Chat", meta = (WorldContext = "WorldContext"))
	static bool RouteChatLine(const UObject* WorldContext, const FString& Line);
};
