// Add to the player's PlayerController (C++ or BP). Receives one-shot enemy cues on the owning client:
// "noticed you" alert sound, assist warning ("another enemy is joining"), alarm, night rage, leash broken.
// The HUD binds OnEnemyCue to show the warning at the screen edge pointing at the enemy.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/DLEnemyAITypes.h"
#include "DLThreatCueComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnEnemyCue, AActor*, Enemy, EDLEnemyCue, Cue);

UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLThreatCueComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLThreatCueComponent();

	/** Unreliable: a lost warning is better than a late one. */
	UFUNCTION(Client, Unreliable)
	void ClientEnemyCue(AActor* Enemy, EDLEnemyCue Cue);

	UPROPERTY(BlueprintAssignable, Category = "Enemy AI")
	FDLOnEnemyCue OnEnemyCue;

	/** Optional default sounds per cue (2D, played on the client). The HUD may handle sound instead and leave these empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy AI")
	TMap<EDLEnemyCue, TObjectPtr<USoundBase>> CueSounds;

	/** Sound slots (DT_SoundSlots) used when CueSounds has no entry. AssistJoining -> Combat.Assist.Warning. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy AI")
	TMap<EDLEnemyCue, FName> CueSoundSlots;

	/** A red "!" the canvas HUD draws over the enemy, or at the screen edge pointing at it when it is off screen
	 *  (Whitie 5 Dec: assist-aggro cue = red "!" plus a sound). */
	struct FMarker
	{
		TWeakObjectPtr<AActor> Enemy;
		EDLEnemyCue Cue = EDLEnemyCue::AssistJoining;
		double Until = 0.0;
	};
	/** Live markers (expired and dead ones are dropped here). */
	const TArray<FMarker>& GetMarkers();

	/** Seconds a "!" stays up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy AI")
	float MarkerSeconds = 2.5f;

private:
	TArray<FMarker> Markers;
};
