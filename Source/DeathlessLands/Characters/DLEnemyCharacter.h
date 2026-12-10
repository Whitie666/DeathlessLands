#pragma once

#include "CoreMinimal.h"
#include "Characters/DLCharacterBase.h"
#include "AI/DLEnemyAITypes.h"
#include "DLEnemyCharacter.generated.h"

class ADLHeroCharacter;
class UDLEnemyBrainComponent;
class UPointLightComponent;
class UAnimSequenceBase;
class UDLStatusEffectComponent;
class UDLMinimapMarkerComponent;
class UDLFootstepComponent;
class UDLCreatureVoiceComponent;
class UDLFallDamageComponent;

UENUM()
enum class EDLEnemyState : uint8
{
	Idle,
	Chase,
	Windup,
	Recover,
	Return
};

// What an enemy does with its time when nobody is fighting it.
UENUM()
enum class EDLEnemyBehavior : uint8
{
	Guard,	// holds a post and looks around
	Patrol,	// walks a route
	Wander	// roams near home
};

// How one enemy is set up by the spawner.
struct FDLEnemySetup
{
	bool bAggressive = true;			// passive enemies never start a fight, but defend themselves
	bool bFullCircleAggro = false;		// notices in all directions instead of a forward cone
	EDLEnemyBehavior Behavior = EDLEnemyBehavior::Guard;
	int32 GroupId = 0;					// enemies sharing a group join each other's fights (0 = loner)
	float FacingYaw = 0.f;
	TArray<FVector> PatrolPoints;
};

/**
 * Test enemy with simple server-side AI: notices heroes inside its aggro range, chases,
 * telegraphs its attacks (so they can be dodged), and returns home if pulled too far.
 * Normal / Elite / Boss ranks change size, stats, loot and aggro range.
 */
UCLASS()
class DEATHLESSLANDS_API ADLEnemyCharacter : public ADLCharacterBase
{
	GENERATED_BODY()

public:
	ADLEnemyCharacter(const FObjectInitializer& ObjectInitializer);

	// Server: call before FinishSpawning.
	void InitEnemy(EDLEnemyRank InRank, int32 InLevel);
	void InitBehavior(const FDLEnemySetup& Setup);
	/** Named enemies (settlement chiefs). Call after InitEnemy and before the spawn finishes. */
	void SetEnemyName(const FString& InName) { EnemyName = InName; }
	/** Server, before FinishSpawning: family from the enemies table row (Spirit, Undead...) and its region. Only Spirit and
	 *  Undead prototype enemies get night strength (Whitie 5 Dec, "fix all"), using the region's DT_NightModifiers row. */
	void SetNightProfile(const FString& InFamily, FName InRegionId);
	// Test scaffolding: use one specific model from the look table (see -DLEnemyGallery).
	void DebugForceLook(int32 LookIndex) { ForcedLook = (int8)LookIndex; }
	// Server, before FinishSpawning: use the model with this name (e.g. "Grey wolf").
	void ForceLookByName(const FString& LookName);
	/** Server, before FinishSpawning (fix pack boss_models): the model mapped to this enemy id in DefaultGame.ini
	 *  [DeathlessLands.EnemyLooks] (+Look=EnemyId=Look name). Only when that look's mesh is in the project, so an
	 *  unimported model never turns the enemy into the grey mannequin. True when a look was forced. */
	bool ForceLookForEnemyId(FName EnemyId);
	static int32 GetNumLooks();
	static FString GetLookName(int32 LookIndex);
	static EDLEnemyRank GetLookRank(int32 LookIndex);
	/** hit_impacts: the enemy's shown name and the look it really shows on this machine (impact family keywords). */
	const FString& GetEnemyNameText() const { return EnemyName; }
	FString GetAppliedLookName() const { return GetLookName(AppliedLook); }
	/** hit_impacts look watchdog: looks this game session found broken (no render data, body posed far away / collapsed). */
	static bool IsLookMarkedBroken(int32 LookIndex);

	// Half angle of the forward aggro cone, in degrees.
	static constexpr float AggroConeHalfAngle = 55.f;

	virtual FString GetDisplayName() const override { return EnemyName; }
	virtual void Tick(float DeltaSeconds) override;
	virtual void HandleDeath(AActor* Killer) override;
	virtual void OnDamageTaken(float Amount, bool bCrit, AActor* DamageInstigator) override;
	virtual void PossessedBy(AController* NewController) override;

	EDLEnemyRank GetRank() const { return Rank; }
	// enemy_ai_fix: with a pack brain these read its replicated aggro profile (radius, cone, disposition), so the HUD
	// ring and the "(passive)" tag match what the brain really does. Without one: the prototype values.
	float GetAggroRadius() const;
	float GetAggroConeHalfAngle() const;
	bool IsAggroed() const { return bAggroed; }
	bool IsAggressive() const;
	bool HasFullCircleAggro() const;
	/** 1-5. The spawn data decides (4 Champion, 5 Legend); without it the rank does (boss 3, elite 2, else 1). */
	int32 GetStarCount() const;
	int32 GetGroupId() const { return GroupId; }
	// Server: start fighting this hero (used by group links and by being hit).
	void EngageTarget(ADLHeroCharacter* Hero, bool bAlertGroup);
	// Server: this enemy just hit its target (melee swing or its projectile). Resets the 20 s leash clock.
	void NoteHitLanded();
	// Leash rule (MEMORY): aggro drops after chasing for this long without landing a hit.
	static constexpr float LeashNoHitSeconds = 20.f;

	// ---- enemy_ai_fix: driven by the pack brain ----------------------------------------------------
	// A spawner / Breach enemy has an initialised UDLEnemyBrainComponent and an ADLEnemyAIController. Then the brain
	// decides aggro (cone / 360 / close sense, passive and neutral profiles), assist, threat and the 20 s leash, the
	// controller's behaviour (AI/DLEnemyBehaviour) moves it, and this class only plays the attacks it is asked for.
	// Its own prototype senses, chase, leash and return stay for pawns without a brain (sparring partners, game mode
	// test spawns), so there is one AI per enemy, never two.
	/** Server: true while the pack brain and an enemy controller drive this enemy. */
	bool IsBrainDriven() const;
	/** Server: a windup or recovery is running (the fight behaviour waits for it). */
	bool IsBrainAttackBusy() const { return State == EDLEnemyState::Windup || State == EDLEnemyState::Recover; }
	/** How far the basic attack reaches, in metres (melee arc, or the shooter's range). */
	float GetBasicAttackRange_m() const;
	bool IsRangedAttacker() const { return bRangedAttack; }
	/** Server, brain mode: start one attack on Target. Kind Melee/Charge = swing, Ranged = bolt, AoE = ground slam under
	 *  the target. DamageMult scales the hit; Telegraph_s > 0 replaces the windup. Bosses still slam every 9 s.
	 *  False = not possible now (busy, controlled, dead, out of reach). */
	bool BrainStartAttack(AActor* InTarget, EDLEnemyAbilityKind Kind, float DamageMult, float Telegraph_s, FName AbilityId = NAME_None);
	/** enemy_ai_fix v2: a war cry / banner / drum from an ally (or itself): outgoing damage x Mult for Duration_s.
	 *  The strongest running buff wins; buffs do not stack. */
	void ApplyBrainBuff(float Mult, float Duration_s);
	float GetBuffDamageMult() const;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Rank();

	// Clients (and a listen host): aggro voice when the enemy starts chasing a hero.
	UFUNCTION()
	void OnRep_Aggroed();

	void ApplyRankLook();
	// Real models from the Paragon packs: lane minions (normal), jungle monsters (elite), heroes (boss).
	// Falls back to the grey mannequin if the packs are not in the project.
	bool ApplyModel();
	/** hit_impacts: clients check a freshly applied look a moment later; a broken one is replaced by its +Fallback look
	 *  ([DeathlessLands.EnemyLooks] +Fallback=<Look>=<Look>), else a random working look of the rank. */
	void CheckLookSanity(int32 Pass);
	void UpdateLoopAnim();
	virtual void PlayActionLocal(FName ActionId, float Duration) override;
	virtual void OnDeathVisuals() override;
	// Every enemy ragdolls when its mesh has a physics asset (Whitie 5 Dec); the death clip is the fallback.
	virtual bool WantsRagdoll() const override { return true; }
	virtual bool HasDeathAnimation() const override { return bSingleNodeAnims && DeathAnim != nullptr; }
	void ApplyStats();

	// ---- Night strength (Spirit / Undead only) ----
	UFUNCTION()
	void HandleNightChanged(bool bIsNight);
	/** Server: scales max life and weapon damage by the region's night rule (undoes the previous scale first). */
	void ApplyNightStrength();
	FName NightFamilyTag;     // Enemy.Spirit / Enemy.Undead, None = never stronger at night
	FName NightRegionId;
	float AppliedNightDamageMult = 1.f;
	float AppliedNightHPMult = 1.f;
	ADLHeroCharacter* FindNearestHero(float MaxRange) const;
	// The nearest hero this enemy can actually notice: in range, in its cone (or all round), not behind a wall.
	ADLHeroCharacter* FindNoticedHero() const;
	// Assist rule: an aggressive idle enemy that sees an allied enemy fighting a hero (any pack, loners too) joins in.
	ADLHeroCharacter* FindAssistTarget() const;
	// Server: the hero's "another enemy is joining" warning (UDLThreatCueComponent on the PlayerController).
	void SendAssistCue(ADLHeroCharacter* Hero);
	void TickIdleBehavior(float DeltaSeconds);
	bool WalkTowards(const FVector& Point, float DeltaSeconds, float SpeedScale);
	void SetState(EDLEnemyState NewState, float Duration = 0.f);
	void StartAttack();
	void FinishAttack();
	// Server, on death: the whole kill loot through the pack (gear with Need / Greed, gold, materials, mount, named item,
	// personal bonus). False = pack item tables missing or no hero killer with a pack inventory: nothing was handed out.
	bool DLEnemyLootDistributePack(AActor* Killer);
	// Server, on death, fallback only: pack gold / materials / mount for the killer's group (no gear: prototype items drop instead).
	void DLEnemyLootGrantPackExtras(FRandomStream& Stream, ADLHeroCharacter* KillerHero);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> RankLight;

	// Replicated buff/debuff list read by the pack HUD target frame (UDLStatusEffectComponent::FindFor).
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLStatusEffectComponent> StatusEffects;

	// Client only: minimap marker for Elite / Named / Boss enemies (none for normal mobs or critters).
	UPROPERTY(Transient)
	TObjectPtr<UDLMinimapMarkerComponent> MapMarker;
	void UpdateMapMarker();

	// Pack components the enemy host (DLHosts::AddEnemyComponents) would add; prototype enemies are native classes.
	// Footsteps (anim notifies), creature voices (idle / aggro / death) and fall damage (cliff kills count).
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLFootstepComponent> Footsteps;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLCreatureVoiceComponent> CreatureVoice;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLFallDamageComponent> FallDamage;

	UPROPERTY(ReplicatedUsing = OnRep_Rank)
	EDLEnemyRank Rank = EDLEnemyRank::Normal;

	UPROPERTY(Replicated)
	FString EnemyName;

	UPROPERTY(Replicated)
	float AggroRadius = 1100.f;

	UPROPERTY(ReplicatedUsing = OnRep_Aggroed)
	bool bAggroed = false;

	UPROPERTY(ReplicatedUsing = OnRep_Rank)
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(ReplicatedUsing = OnRep_Rank)
	int8 ForcedLook = -1;

	UPROPERTY(Replicated)
	bool bAggressive = true;

	UPROPERTY(Replicated)
	bool bFullCircleAggro = false;

	// Picks between look-alikes of the same rank (for example Dawn or Dusk minions).
	UPROPERTY(ReplicatedUsing = OnRep_Rank)
	uint8 LookVariant = 0;

	// ---- Animation (played directly, the Paragon minions ship without anim blueprints) ----
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> IdleAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> RunAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> DeathAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> SpecialAnim;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> AttackAnims;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> CurrentLoop;

	bool bSingleNodeAnims = false;
	// Shoots from a distance instead of walking into melee (gunners, archers, casters).
	bool bRangedAttack = false;
	bool bModelApplied = false;
	// hit_impacts: index into the look table of the model really shown here (-1 = grey fallback / none yet).
	int8 AppliedLook = -1;
	// Look whose size the capsule keeps after a broken look was swapped on this client (-1 = none).
	int8 FitLookOverride = -1;
	FTimerHandle LookCheckTimer;
	uint8 SavedAnimTickOption = 0;
	float OneShotEndTime = 0.f;

	// ---- Server AI state ----
	EDLEnemyBehavior Behavior = EDLEnemyBehavior::Guard;
	int32 GroupId = 0;
	float HomeYaw = 0.f;
	float DesiredYaw = 0.f;
	float IdleTimer = 0.f;
	float IdleStuckTime = 0.f;
	int32 PatrolIndex = 0;
	TArray<FVector> PatrolPoints;
	FVector IdleGoal = FVector::ZeroVector;
	bool bHasIdleGoal = false;
	EDLEnemyState State = EDLEnemyState::Idle;
	float StateTime = 0.f;
	float StateDuration = 0.f;
	TWeakObjectPtr<ADLHeroCharacter> Target;
	FVector HomeLocation = FVector::ZeroVector;
	float AttackRange = 190.f;
	float AttackWindup = 0.6f;
	float AttackRecover = 1.1f;
	float NextSpecialTime = 0.f;
	bool bSpecialAttack = false;
	FVector SpecialPoint = FVector::ZeroVector;
	float SpecialRadius = 450.f;
	// World time of the last landed hit (or of the start of the chase); see LeashNoHitSeconds.
	float LastHitLandedTime = 0.f;
	// Idle: the assist scan (FindAssistTarget) runs about 4 times a second.
	float AssistScanTimer = 0.f;
	// enemy_ai_fix: the attack the brain asked for (reset when it lands).
	float PendingDamageMult = 1.f;
	float PendingWindup = 0.f;
	bool bPendingShot = false;
	TWeakObjectPtr<AActor> BrainTarget;
	// enemy_ai_fix v2: native Summon / Buff / Control / Movement / Charge rows (see FinishUtilityAbility).
	EDLEnemyAbilityKind PendingKind = EDLEnemyAbilityKind::Melee;
	FName PendingAbility;
	FVector PendingPoint = FVector::ZeroVector;   // where a Control telegraph lands (dodgeable)
	float PendingRadius = 0.f;
	double LungeHitTime = 0.0;                    // Charge: when the lunge's swing lands (0 = no lunge running)
	float BuffDamageMult = 1.f;
	double BuffUntil = 0.0;
	bool bAmbushHiddenApplied = false;
	TWeakObjectPtr<UDLEnemyBrainComponent> CachedBrainForVisuals;
	double NextVisualsBrainLookup = 0.0;
	bool IsUtilityKind(EDLEnemyAbilityKind Kind) const;
	void FinishUtilityAbility();
	void DoControl(ADLHeroCharacter* Hero);
	void DoBuff();
	void DoSummon();
	void DoMovement();
	void DoLunge();
	void LandLungeHit();
	void ResetPendingAttack();
	/** Ambushers (brain bHiddenAmbush): the pawn is hidden until it reveals itself. All net modes. */
	void SyncAmbushVisibility();
	// Brain mode: the last brain fight state mirrored into bAggroed (HUD aggro ring, music).
	void TickBrainDriven(float DeltaSeconds);
};
