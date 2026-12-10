// The visible part of a duel: a replicated actor at the midpoint between the two heroes. A Blueprint child
// (BP_DuelArena) draws the 40 m ring (NS_DuelRing / decal), the 3-2-1 banner, the timer and the result.
// All rules live in UDLDuelSubsystem; this actor only shows them.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Social/DLSocialTypes.h"
#include "DLDuelArena.generated.h"

class APlayerState;

UCLASS()
class DEATHLESSLANDS_API ADLDuelArena : public AActor
{
	GENERATED_BODY()

public:
	ADLDuelArena();

	void InitArena(int32 InDuelId, APlayerState* InA, APlayerState* InB, float InRadiusCm, float CountdownEndsServerTime, float FightEndsServerTime);
	void SetPhase(EDLDuelPhase NewPhase);
	void SetResult(const FDLDuelResult& InResult);

	UFUNCTION(BlueprintPure, Category = "Duel") APlayerState* GetDuelistA() const { return DuelistA; }
	UFUNCTION(BlueprintPure, Category = "Duel") APlayerState* GetDuelistB() const { return DuelistB; }
	UFUNCTION(BlueprintPure, Category = "Duel") EDLDuelPhase GetPhase() const { return Phase; }
	UFUNCTION(BlueprintPure, Category = "Duel") float GetRadiusCm() const { return RadiusCm; }
	UFUNCTION(BlueprintPure, Category = "Duel") const FDLDuelResult& GetResult() const { return Result; }
	UFUNCTION(BlueprintPure, Category = "Duel") int32 GetDuelId() const { return DuelId; }
	/** 3, 2, 1 during the countdown (0 after). */
	UFUNCTION(BlueprintPure, Category = "Duel") int32 GetCountdownNumber() const;
	UFUNCTION(BlueprintPure, Category = "Duel") float GetSecondsLeft() const;
	UFUNCTION(BlueprintPure, Category = "Duel") bool Involves(const APlayerState* PS) const { return PS && (PS == DuelistA || PS == DuelistB); }

	/** BP: drive the ring colour (gold countdown, red fight, fade out on end) and the banners. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Duel") void BP_OnPhaseChanged(EDLDuelPhase NewPhase);
	/** BP: "Isolde defeats Brannoc!" banner + chat line for everyone nearby (bDraw for time up / interrupted). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Duel") void BP_OnResult(const FDLDuelResult& InResult);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Phase();
	UFUNCTION() void OnRep_Result();

	UPROPERTY(Replicated) int32 DuelId = 0;
	UPROPERTY(Replicated) TObjectPtr<APlayerState> DuelistA;
	UPROPERTY(Replicated) TObjectPtr<APlayerState> DuelistB;
	UPROPERTY(Replicated) float RadiusCm = 2000.f;
	UPROPERTY(Replicated) float CountdownEndsAt = 0.f;
	UPROPERTY(Replicated) float FightEndsAt = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_Phase) EDLDuelPhase Phase = EDLDuelPhase::Countdown;
	UPROPERTY(ReplicatedUsing = OnRep_Result) FDLDuelResult Result;

	/** Editor / debug: draws the ring with debug lines when no BP child is used (Development builds only). */
	UPROPERTY(EditDefaultsOnly, Category = "Duel") bool bDebugDrawRing = true;
	virtual void Tick(float DeltaSeconds) override;
};
