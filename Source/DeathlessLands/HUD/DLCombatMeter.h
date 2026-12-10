// DeathlessLands - DPS meter data (server authoritative) and the DPS meter HUD part.
//
// Flow:
//   attribute set PostGameplayEffectExecute (server) --UDLCombatMeterSubsystem::ReportFromEffect-->
//   per-player UDLCombatMeterComponent on the PlayerState (full numbers server side) --2 Hz, top N skills-->
//   replicated segments --> UDLDPSMeterWidget on every client in the group.
//
// Fights are shared by the group (party, or the whole alliance of 16): when anyone in the group hits or gets hit,
// everyone in the group starts the same fight at the same moment, and the fight ends when the WHOLE group has been
// quiet for CombatTimeoutSeconds (5 s). So DPS = damage / fight time, the same clock for everybody (fair ranking).
// Also feeds: "hide out of combat" on HUD parts, the leaderboard "biggest hit" (OnBiggestHit), boss kill timers.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "HUD/DLHUDElementWidget.h"
#include "HUD/DLHUDBar.h"
#include "DLCombatMeter.generated.h"

class APlayerState;
class UImage;
class UTextBlock;
class UPanelWidget;
class UButton;
struct FGameplayEffectModCallbackData;

UENUM(BlueprintType)
enum class EDLMeterEventKind : uint8
{
	Damage,
	Heal
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLMeterSkill
{
	GENERATED_BODY()

	/** Ability.Skill.X / Ability.Relic.X; empty = auto attacks and other sources ("Melee"). */
	UPROPERTY(BlueprintReadOnly) FGameplayTag Skill;
	UPROPERTY(BlueprintReadOnly) float Amount = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Hits = 0;
	UPROPERTY(BlueprintReadOnly) int32 Crits = 0;
	UPROPERTY(BlueprintReadOnly) float Biggest = 0.f;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLMeterTotals
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float Damage = 0.f;
	UPROPERTY(BlueprintReadOnly) float Healing = 0.f;
	UPROPERTY(BlueprintReadOnly) float DamageTaken = 0.f;
	UPROPERTY(BlueprintReadOnly) float Biggest = 0.f;
	UPROPERTY(BlueprintReadOnly) FGameplayTag BiggestSkill;
	/** Overall only: seconds spent in finished fights (the running fight is added on the client). */
	UPROPERTY(BlueprintReadOnly) float CombatSeconds = 0.f;
	/** Top skills (MeterTopSkills), biggest first. */
	UPROPERTY(BlueprintReadOnly) TArray<FDLMeterSkill> DamageSkills;
	UPROPERTY(BlueprintReadOnly) TArray<FDLMeterSkill> HealSkills;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLMeterSegment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 FightId = 0;
	UPROPERTY(BlueprintReadOnly) float StartServerTime = 0.f;
	/** < 0 while the fight is running. */
	UPROPERTY(BlueprintReadOnly) float EndServerTime = -1.f;
	UPROPERTY(BlueprintReadOnly) FDLMeterTotals Totals;

	float GetDuration(float ServerNow) const
	{
		if (FightId == 0) { return 0.f; }
		return FMath::Max(1.f, (EndServerTime < 0.f ? ServerNow : EndServerTime) - StartServerTime);
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnMeterUpdated);

/** On every PlayerState (add in the PlayerState constructor). */
UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLCombatMeterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLCombatMeterComponent();
	static UDLCombatMeterComponent* FindFor(const APlayerState* PS);

	UFUNCTION(BlueprintPure, Category = "Meter") const FDLMeterSegment& GetCurrent() const { return Current; }
	UFUNCTION(BlueprintPure, Category = "Meter") const FDLMeterSegment& GetPrevious() const { return Previous; }
	UFUNCTION(BlueprintPure, Category = "Meter") const FDLMeterTotals& GetOverall() const { return Overall; }
	UFUNCTION(BlueprintPure, Category = "Meter") bool IsInCombat() const { return bInCombat; }
	/** Weapon archetype for the row colour (Sword, Greataxe...). Set by the equipment code on the server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Meter") void SetWeaponArchetype(FName Archetype) { WeaponArchetype = Archetype; }
	UFUNCTION(BlueprintPure, Category = "Meter") FName GetWeaponArchetype() const { return WeaponArchetype; }

	UPROPERTY(BlueprintAssignable, Category = "Meter") FDLOnMeterUpdated OnMeterUpdated;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- server (called by the subsystem) ----
	void Server_StartFight(int32 FightId, float StartTime);
	void Server_EndFight(float EndTime);
	void Server_Add(EDLMeterEventKind Kind, bool bOutgoing, float Amount, const FGameplayTag& Skill, bool bCrit, float Now);
	void Server_Flush();
	float LastEventTime = -1000.f;
	/** Server: last time this hero personally dealt or took damage. Drives State.InCombat on the hero's ASC (per hero,
	 *  not per group fight: a party member idling in town is not "in combat" because the tank is fighting). */
	float LastPersonalCombatTime = -1000.f;
	/** Server: add/remove State.InCombat (DLAbilityTags) on this PlayerState's pawn ASC, replicated to clients. */
	void Server_SetCombatTag(bool bOn);

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION() void OnRep_Meter();
	void SetInCombat(bool bNew);

	struct FAccum
	{
		TMap<FGameplayTag, FDLMeterSkill> Damage;
		TMap<FGameplayTag, FDLMeterSkill> Heal;
		void Reset() { Damage.Reset(); Heal.Reset(); }
	};
	static void Bake(const FAccum& In, FDLMeterTotals& Out, int32 TopN);

	UPROPERTY(ReplicatedUsing = OnRep_Meter) FDLMeterSegment Current;
	UPROPERTY(ReplicatedUsing = OnRep_Meter) FDLMeterSegment Previous;
	UPROPERTY(ReplicatedUsing = OnRep_Meter) FDLMeterTotals Overall;
	UPROPERTY(ReplicatedUsing = OnRep_Meter) bool bInCombat = false;
	UPROPERTY(Replicated) FName WeaponArchetype;

	FAccum CurrentAcc;
	FAccum OverallAcc;
	bool bDirty = false;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FDLOnBiggestHit, APlayerState* /*Who*/, float /*Amount*/, FGameplayTag /*Skill*/);

/** Server: groups fights and ends them; static entry points for gameplay code. */
UCLASS()
class DEATHLESSLANDS_API UDLCombatMeterSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/**
	 * Call on the server for every damage or heal that landed (after mitigation, before overkill clamp or after:
	 * pass what you want the meter to count; recommended: actual HP removed, so overkill does not inflate DPS).
	 * Instigator/Target may be pawns or player states; pets and summons should pass their owner as instigator.
	 */
	static void Report(const UObject* WorldContext, AActor* Instigator, AActor* Target, float Amount, EDLMeterEventKind Kind, const FGameplayTag& Skill, bool bCrit);

	/** Convenience for UAttributeSet::PostGameplayEffectExecute: reads instigator, ability id and crit from the spec.
	 *  Crit = the spec has the dynamic asset tag "Damage.Crit" (set it in the damage execution when it crits). */
	static void ReportFromEffect(const FGameplayEffectModCallbackData& Data, float Amount, EDLMeterEventKind Kind);

	/** Leaderboards "biggest hit" listen here (server). */
	FDLOnBiggestHit OnBiggestHit;

private:
	void ReportInternal(APlayerState* Source, APlayerState* TargetPS, float Amount, EDLMeterEventKind Kind, const FGameplayTag& Skill, bool bCrit);
	void EnterCombat(APlayerState* PS, float Now);
	void CheckTimeouts();
	void FlushAll();
	float Now() const;

	int32 NextFightId = 1;
	FTimerHandle TimeoutTimer;
	FTimerHandle FlushTimer;
	TSet<TWeakObjectPtr<UDLCombatMeterComponent>> InCombat;
};

/** One row: rank, name, bar, value, share. WBP_DPSMeterRow: Bar (Image M_HUD_RoundedBar), NameText, ValueText, RankText. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLDPSMeterRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetRow(int32 Rank, const FText& Name, const FText& Value, float FractionOfTop, const FLinearColor& Color, bool bSelf);
	TWeakObjectPtr<APlayerState> RowPlayer;   // empty for breakdown rows
	FGameplayTag RowSkill;

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> Bar;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> ValueText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RankText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> SelfHighlight;

private:
	FDLHUDBar Fill;
};

/**
 * WBP_DPSMeter (royal frame small, 300 px wide, frameless option):
 *   Header: TitleText ("DPS · Current fight · 1:42"), ModeButton, SegmentButton, ScopeButton (Party/Alliance), ResetButton, ReportButton
 *   RowList (VerticalBox)    BreakdownTitle + BreakdownList (VerticalBox, shown when a row is clicked; click again = back)
 *   FooterText ("Group 186.4k DPS")
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLDPSMeterWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Meter") void CycleMode();
	UFUNCTION(BlueprintCallable, Category = "Meter") void CycleSegment();
	UFUNCTION(BlueprintCallable, Category = "Meter") void ToggleAllianceScope();
	/** Local reset: Overall starts from zero again for you (nothing is reset on the server or for others). */
	UFUNCTION(BlueprintCallable, Category = "Meter") void ResetOverall();
	/** Builds "DPS meter (Current, 1:42): 1. Isolde 42.1k ..." and passes it to OnReport (chat) and the clipboard. */
	UFUNCTION(BlueprintCallable, Category = "Meter") void Report();
	UFUNCTION(BlueprintCallable, Category = "Meter") void ShowBreakdown(APlayerState* PS);

	void OnRowClicked(UDLDPSMeterRowWidget* Row);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeEditModeChanged(bool bEditing) override;
	/** A click anywhere on the meter outside the rows closes the breakdown (works when it has no skill rows). */
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Meter") void OnReport(const FString& Text);

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPanelWidget> RowList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FooterText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> BreakdownList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> BreakdownTitle;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ModeButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SegmentButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ScopeButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ResetButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ReportButton;
	UPROPERTY(EditDefaultsOnly, Category = "Meter") TSubclassOf<UDLDPSMeterRowWidget> RowClass;
	UPROPERTY(EditDefaultsOnly, Category = "Meter") FLinearColor SelfColor = FLinearColor(0.8073f, 0.5705f, 0.1960f); // sRGB #E8C77A
	UPROPERTY(EditDefaultsOnly, Category = "Meter") FLinearColor OtherColor = FLinearColor(0.1960f, 0.0509f, 0.4624f); // sRGB #7A40B5

private:
	struct FLine { APlayerState* PS; float Value; float Display; };
	void Refresh();
	void RefreshBreakdown();
	float ValueFor(const APlayerState* PS, float ServerNow, float& OutDuration) const;
	FText ModeName() const;
	FText SegmentName() const;
	UDLDPSMeterRowWidget* GetRow(TArray<TObjectPtr<UDLDPSMeterRowWidget>>& Pool, int32 Index, UPanelWidget* Parent);
	void ApplyCompact();     // dps_compact: smaller header, padding and labels (dl.HUD.DPSCompact)
	bool bCompact = false;   // dps_compact
	void SetLayoutField(TFunctionRef<void(FDLHUDElementLayout&)> Fn);

	UFUNCTION() void HandleMode();
	UFUNCTION() void HandleSegment();
	UFUNCTION() void HandleScope();
	UFUNCTION() void HandleReset();
	UFUNCTION() void HandleReport();

	UPROPERTY() TArray<TObjectPtr<UDLDPSMeterRowWidget>> Rows;
	UPROPERTY() TArray<TObjectPtr<UDLDPSMeterRowWidget>> BreakdownRows;
	TMap<TWeakObjectPtr<APlayerState>, FDLMeterTotals> Baselines;   // local Reset
	TWeakObjectPtr<APlayerState> BreakdownPlayer;
	bool bAllianceScope = false;
	FTimerHandle RefreshTimer;
};
