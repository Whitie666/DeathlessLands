// DeathlessLands - strong fall damage (WORLD_PLAN 13, DT_FallBands + DT_FallTuning). % of max HP, ignores armor.
// Works on any ACharacter (heroes AND enemies: cliff kills count). Damage is applied on the server only;
// the owning client runs the same maths for the height indicator and the landing-roll feedback.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLFallDamageComponent.generated.h"

class ACharacter;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLFallLanded, const FDLFallResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLHeightWarningChanged, EDLHeightWarning, Warning, float, Height_m);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLFallDamageComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLFallDamageComponent();

	static UDLFallDamageComponent* FindFor(const AActor* Actor);

	/**
	 * Pure maths, easy to unit test: % of max HP (1.0 = 100%, >= 9.99 = lethal) for a fall of Height_m with the
	 * piecewise-linear bands. OutBand receives the matching band (roll / stagger / cripple values).
	 */
	static float ComputeDamagePct(float Height_m, FDLFallBandRow* OutBand = nullptr);

	/** Apply the water / soft landing / snow rules to a raw height. Returns the effective height (-1 = no damage at all). */
	static float ApplyLandingRules(float RawHeight_m, bool bWater, float WaterDepth_m, bool bSoftLanding, float SnowAmount, bool& bOutForceLethal);

	/** The next landing deals no fall damage (Dive Strike hit, Featherfall Charm, scripted drops). Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Fall") void CancelNextFallDamage() { bCancelNext = true; }
	/** Quest Featherfall Charm: saves you from one lethal fall (Pell's quest only). Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Fall") void SetLethalFallCharges(int32 Charges) { LethalSaves = Charges; }
	/** Treat the current position as the start of a fall (glider fold, knock-up). */
	UFUNCTION(BlueprintCallable, Category = "Fall") void ResetFallStart();

	UFUNCTION(BlueprintPure, Category = "Fall") EDLHeightWarning GetHeightWarning() const { return Warning; }

	UPROPERTY(BlueprintAssignable, Category = "Fall") FDLFallLanded OnFallLanded;        // server + owning client, only when Height_m > 4
	UPROPERTY(BlueprintAssignable, Category = "Fall") FDLFallLanded OnLandingRoll;       // play the roll (client) / skip stagger
	UPROPERTY(BlueprintAssignable, Category = "Fall") FDLHeightWarningChanged OnHeightWarningChanged; // local player HUD

	/** Enemies: set false to skip the HUD trace work (it only runs for locally controlled players anyway). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fall") bool bApplyDamage = true;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	UFUNCTION() void HandleLanded(const FHitResult& Hit);
	UFUNCTION() void HandleMovementModeChanged(ACharacter* Character, EMovementMode PrevMovementMode, uint8 PreviousCustomMode);

	void Resolve(float RawHeight_m, bool bWater, float WaterDepth_m, const FHitResult* GroundHit);
	float TraceWaterDepth_m() const;
	bool IsSoftLanding(const FHitResult* GroundHit) const;
	float GetSnowAmountHere() const;
	void ApplyEffects(const FDLFallResult& R);

	TWeakObjectPtr<ACharacter> Char;
	float FallStartZ = 0.f;
	bool bTrackingFall = false;
	bool bCancelNext = false;
	int32 LethalSaves = 0;
	EDLHeightWarning Warning = EDLHeightWarning::None;
	float WarningTraceTimer = 0.f;
	uint64 LeftGlideFrame = 0;   // frame the glider closed (touch-down from a glide deals no damage)
};
