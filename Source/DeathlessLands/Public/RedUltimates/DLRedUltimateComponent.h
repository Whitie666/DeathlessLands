// DeathlessLands - red ultimates: per-hero state (PlayerState component, added by DLHosts::AddPlayerStateComponents).
//
// Server: runs the signature mechanic of the hero's red ultimate and the special part of every red upgrade it owns
// (DT_RedUltimateEffects), keeps the timed windows (Phoenix, Bastion, reflect, cheat death ...), the enemy marks (Brand,
// Clerk, chains) and the helpers (wolves, turret, thralls) on timers. Nothing ticks: timers only while something runs.
// Owning client: the replicated windows (buff row / Red Omen panel), toasts, the low-HP reveal and the Red Omen panel.
// Permadeath: the PlayerState is per life (UDLSkillComponent::ResetForNewLife wipes the skills; this resets with it).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Abilities/DLSkillCombat.h"
#include "RedUltimates/DLRedUltimateTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/NetSerialization.h"
#include "GameplayTagContainer.h"
#include "DLRedUltimateComponent.generated.h"

class UAbilitySystemComponent;
class UDLAttributeSet;
class UDLSkillComponent;
class UDLRedOmenWidget;
class UPrimitiveComponent;
class APlayerState;
class APawn;
struct FGameplayEventData;
struct FGameplayEffectSpec;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLOnRedUltSpecial, FName, Effect, FVector, Location, float, Duration, int32, Count);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnRedUltToast, const FText&, Text, bool, bHolder);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnRedUltWindowsChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLRedUltimateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRedUltimateComponent();

	/** PlayerState, its pawn or its controller. */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static UDLRedUltimateComponent* FindFor(const AActor* Actor);

	// ---------------- queries (server + owning client)
	/** The ULT_ skill in slot 12, None if the hero has none yet. */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") FName GetUltimate() const;
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") const TArray<FDLRedUltWindow>& GetWindows() const { return Windows; }
	/** ULT_ signature row + every owned UPG_ row of the current ultimate. */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") TArray<FName> GetOwnedEffectRows() const;

	// ---------------- owning client UI
	/** Red Omen panel (right-click the ultimate slot, DL.RedUlt.Omen). */
	UFUNCTION(BlueprintCallable, Category = "Red Ultimate") void ToggleOmenPanel();
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") bool IsOmenPanelOpen() const;

	/** Visual hook for content (all machines): Decoy, Thrall, Wolves, Mercenary, Stars, Turret, RepairKit, Meteor, Fist,
	 *  Tsunami, Quake, Shatter, VoidOut, VoidIn, Phoenix, Rewind. C++ already deals the damage; BP only draws. */
	UPROPERTY(BlueprintAssignable, Category = "Red Ultimate") FDLOnRedUltSpecial OnRedUltSpecial;
	/** Owning client: "Red Omen claimed" / "Not your omen" / "Phoenix Rebirth!" ... */
	UPROPERTY(BlueprintAssignable, Category = "Red Ultimate") FDLOnRedUltToast OnRedUltToast;
	UPROPERTY(BlueprintAssignable, Category = "Red Ultimate") FDLOnRedUltWindowsChanged OnWindowsChanged;

	// ---------------- server hooks (FDLRedUltRuntime)
	void HandleUltimateCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, const FVector& AimDir);
	void HandleUltimateHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location);
	/** Every primary skill hit of this hero (Pale Twin echoes them). */
	void HandleAnySkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location);
	float GetHitBonusPct(const FDLSkillHitContext& Ctx, AActor* Target);
	float GetArmorPenPct() const;
	/** This hero is the victim: own windows (DR, reflect, deflect, split, immunity). Returns the damage multiplier. */
	float ModifyIncomingSelf(AActor* Attacker, float Damage, const FGameplayEffectSpec& Spec);
	/** Another friendly actor is the victim: auras this hero cast (Bastion, Wall of allies). */
	float ModifyIncomingAlly(AActor* Victim) const;
	/** An enemy is the victim: marks this hero put on it (Brand, Clerk, Archer, linked damage). */
	float ModifyIncomingEnemy(AActor* Victim, AActor* Attacker, float Damage, const FGameplayEffectSpec& Spec);
	/** This hero dealt damage (Avatar fire waves, Siege armor). */
	void NoteOutgoing(AActor* Victim, float Damage, const FGameplayEffectSpec& Spec);
	bool BlocksHeal(const AActor* Target) const;
	bool HasEnemyMarks() const { return Marks.Num() > 0; }
	bool HasAllyAuras() const;
	bool TrySaveSelf(AActor* Avatar, UDLAttributeSet& Set);
	bool TrySaveAlly(AActor* Ally, UDLAttributeSet& Set);
	void HandleDodge();

	// ---------------- RPCs
	UFUNCTION(Client, Reliable) void Client_RedToast(const FText& Text, bool bHolder);
	UFUNCTION(Client, Reliable) void Client_StartReveal(float Seconds, float Threshold, float RadiusM);
	UFUNCTION(Client, Reliable) void Client_RefillDodges();
	UFUNCTION(NetMulticast, Reliable) void Multicast_SetVanished(bool bVanished);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_AvatarScale(float Scale, float Seconds);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Special(FName Effect, FVector_NetQuantize Location, float Duration, int32 Count);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Server: wipe every window, mark and timer (permadeath / new hero / ultimate replaced). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Red Ultimate") void ResetAll();

protected:
	UPROPERTY(ReplicatedUsing = OnRep_Windows) TArray<FDLRedUltWindow> Windows;
	UFUNCTION() void OnRep_Windows();
	UFUNCTION() void OnSkillsChanged();
	UFUNCTION() void OnCardPicked(const FDLCardPick& Pick, bool bRerolled);
	UFUNCTION() void HandlePawnSet(APlayerState* InPlayerState, APawn* NewPawn, APawn* OldPawn);

private:
	struct FOwnedRow { FName Source; FDLRedUltEffectRow Row; };
	struct FActive
	{
		FName Source;
		EDLRedUltEffect Effect = EDLRedUltEffect::None;
		float Start = 0.f;
		float Until = 0.f;
		bool bShow = true;
		FVector Center = FVector::ZeroVector;
		int32 Charges = 0;
		float V1 = 0.f, V2 = 0.f, V3 = 0.f, Radius = 0.f;
		FString Status;
		TSet<TWeakObjectPtr<AActor>> Used;
	};
	struct FMark
	{
		TWeakObjectPtr<AActor> Enemy;
		EDLRedUltEffect Effect = EDLRedUltEffect::None;
		float Until = 0.f;
		float V1 = 0.f, V2 = 0.f;
		int32 Group = 0;
		FString Status;
	};
	struct FRewindSample { float Time = 0.f; FVector Location = FVector::ZeroVector; FRotator Rotation = FRotator::ZeroRotator; float Health = 0.f; };

	/** Owned rows of Skill (None = the ultimate in slot 12). Cached per ultimate + pick count. */
	void RefreshOwned(FName Skill = NAME_None);
	const FOwnedRow* FindOwned(EDLRedUltEffect Effect) const;
	FActive* FindActive(EDLRedUltEffect Effect);
	const FActive* FindActive(EDLRedUltEffect Effect) const;
	FActive& StartWindow(const FOwnedRow& O, float Seconds, bool bShowOnHUD = true);
	void EndWindow(EDLRedUltEffect Effect);
	void PruneTick();
	void EnsurePruneTimer();
	void PushWindows();
	void AddMark(AActor* Enemy, EDLRedUltEffect Effect, float Seconds, float V1, float V2, int32 Group = 0, const FString& Status = FString());
	void Later(float Delay, TFunction<void()> Fn);
	void Repeating(float Interval, int32 Count, float FirstDelay, TFunction<void(int32)> Fn);
	void Special(FName Effect, const FVector& Location, float Duration, int32 Count = 1);
	void RefundUltimate(float Fraction);
	void ApplyMeterAfterCast(const FDLSkillHitContext& Ctx);
	void ApplyCastBonusRows(const FDLSkillHitContext& Ctx, float InNow);
	void RunCastRow(const FOwnedRow& O, const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, const FVector& AimDir, float EndDelay, float RunTime);
	void RunHitRow(const FOwnedRow& O, const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location, bool bFirstTarget);
	void HandleKillEvent(const FGameplayEventData* Payload);
	void SampleRewind();
	bool DoRewind(AActor* Avatar, UDLAttributeSet& Set);
	void BindServerEvents();
	void UnbindServerEvents();
	/** Frac hit + exact status (DurationSec) on every enemy in the radius. */
	int32 AreaExact(const FDLSkillHitContext& Ctx, const FVector& Center, float RadiusCm, float Frac, const FString& Status, float Duration,
		const FVector& Forward = FVector::ZeroVector, float ConeDeg = 360.f);
	/** Context for hits that come after the cast (kills, helpers): the last cast, else freshly resolved params. */
	bool MakeCtx(FDLSkillHitContext& Out) const;
	FVector DeliveryCenter(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint) const;
	void AlliesInRadius(const FVector& Center, float RadiusCm, bool bIncludeSelf, TArray<AActor*>& Out) const;
	AActor* NearestEnemy(const FVector& Center, float RadiusCm, const TSet<TWeakObjectPtr<AActor>>* Skip = nullptr) const;
	void DropThreatOnMe(float RadiusCm);
	void TimedTag(const FGameplayTag& Tag, float Seconds);
	AActor* GetAvatar() const;
	UAbilitySystemComponent* GetASC() const;
	UDLSkillComponent* GetSkills() const;
	float Now() const;
	float ServerNow() const;

	TArray<FOwnedRow> Owned;
	FName OwnedFor;
	int32 OwnedPickCount = -1;
	TArray<FActive> Active;
	TArray<FMark> Marks;
	TArray<FRewindSample> RewindHistory;
	TMap<TWeakObjectPtr<AActor>, float> PreHitFrac;
	TSet<TWeakObjectPtr<AActor>> CastHits;
	FDLSkillHitContext LastCtx;
	bool bHasLastCtx = false;
	FVector LastAim = FVector::ZeroVector;
	float LastCastTime = -1000.f;
	int32 PrevCastHitCount = 0;
	float CastBonusPct = 0.f;
	float CastBonusUntil = 0.f;
	float LastWaveTime = 0.f;
	float LastDodgeTime = -1000.f;
	float DamageDealtWindow = 0.f;
	float SelfHealReadyAt = 0.f;
	float LastStandReadyAt = 0.f;
	int32 NextMarkGroup = 1;
	TWeakObjectPtr<AActor> BountyMark;
	FTimerHandle PruneTimer;
	FTimerHandle RewindTimer;
	FTimerHandle RevealTimer;
	FTimerHandle ScaleTimer;
	float RevealUntil = 0.f;
	float RevealThreshold = 0.f;
	float RevealRadiusCm = 0.f;
	FVector OriginalMeshScale = FVector::OneVector;
	bool bScaled = false;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> RevealedPrims;
	TArray<FTimerHandle> Timers;
	FDelegateHandle KillEventHandle;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	UPROPERTY(Transient) TObjectPtr<UDLRedOmenWidget> OmenPanel;
	void RevealTick();
	void ClearReveal();
};

/** All red-ultimate components in a world (the damage hook asks them about auras and marks). */
UCLASS()
class DEATHLESSLANDS_API UDLRedUltimateWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UDLRedUltimateWorldSubsystem* Get(const UObject* WorldContext);
	void Register(UDLRedUltimateComponent* C) { Components.AddUnique(C); }
	void Unregister(UDLRedUltimateComponent* C) { Components.Remove(C); }
	const TArray<TWeakObjectPtr<UDLRedUltimateComponent>>& GetAll() const { return Components; }
private:
	TArray<TWeakObjectPtr<UDLRedUltimateComponent>> Components;
};
