// DeathlessLands - lingering skill areas: ground AoEs, burning ground, traps, walls, damage auras.
// Server ticks damage; clients spawn the Area.<element> VFX slot sized to the radius.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Abilities/DLSkillCombat.h"
#include "DLSkillAreaActor.generated.h"

class UFXSystemComponent;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLSkillAreaActor : public AActor
{
	GENERATED_BODY()

public:
	ADLSkillAreaActor();

	/** Between SpawnActorDeferred and FinishSpawning (server). Ctx.Params.WeaponDamagePct = damage per tick. */
	void InitArea(const FDLSkillHitContext& InCtx, float InRadius, float InDuration, int32 InTicks, bool bInTrap, AActor* InFollow);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** BP: walls can turn on projectile-blocking collision here. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Skill") void OnAreaStarted(float AreaRadius, float AreaDuration, bool bIsWall);

protected:
	void TickDamage();
	void TrapCheck();
	void HitAll(float Mult);

	UPROPERTY(Replicated) FName VisualSkill;
	UPROPERTY(Replicated) FName VisualElement;
	UPROPERTY(Replicated) float Radius = 300.f;
	UPROPERTY(Replicated) bool bTrap = false;
	UPROPERTY(Replicated) bool bWall = false;
	UPROPERTY(Transient) TObjectPtr<UFXSystemComponent> AreaFX;

	FDLSkillHitContext Ctx;
	TWeakObjectPtr<AActor> Follow;
	float Duration = 4.f;
	int32 Ticks = 4;
	int32 TicksDone = 0;
	FTimerHandle TickTimer;
};
