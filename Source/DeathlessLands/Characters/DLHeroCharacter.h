#pragma once

#include "CoreMinimal.h"
#include "Characters/DLCharacterBase.h"
#include "Core/DLTypes.h"
#include "Quests/DLQuestHeroInterface.h"
#include "CoreSystems/Environment/DLEnvironmentGear.h"
#include "Social/DLSocialHeroInterface.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "PairedUltimate/DLPairedBodyInterface.h"
#include "DLHeroCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UDLAppearanceComponent;
class UStaticMesh;
class UInputAction;
class UInputMappingContext;
class ADLLootDropActor;
class UDLRoyalWindowSubsystem;
class UDLRangedComponent;
struct FInputActionValue;
struct FDLHeroSaveCore;

// What the next left-click swing uses (alternates hands when dual wielding).
struct FDLAttackHand
{
	EDLWeaponType Type = EDLWeaponType::None;
	float WeaponDamage = 5.f;
	float CritChance = 5.f;
	float Reach = 150.f;
	bool bRanged = false;
	bool bSpell = false;
	EDLElement Element = EDLElement::Physical;
};

USTRUCT()
struct FDLLogLine
{
	GENERATED_BODY()

	FString Text;
	FLinearColor Color = FLinearColor::White;
	float Time = 0.f;
};

/**
 * The player hero. Skill bar layout (12 slots):
 *   1-8  personal skills (unlock one every 2 levels from a random kit of 12)
 *   Q, E weapon spells (main hand / off hand, or both from a 2h weapon)
 *   R    ultimate
 *   9    legendary weapon spell (was F; F is now "pick up item on the ground", Whitie R4)
 */
UCLASS()
class DEATHLESSLANDS_API ADLHeroCharacter : public ADLCharacterBase, public IDLQuestHeroInterface, public IDLEnvironmentGear, public IDLSocialHeroInterface, public IDLAudioActorInterface, public IDLPairedBody
{
	GENERATED_BODY()

public:
	ADLHeroCharacter(const FObjectInitializer& ObjectInitializer);

	static constexpr int32 NumSkillSlots = 12;
	static constexpr int32 SlotWeaponQ = 8;
	static constexpr int32 SlotWeaponE = 9;
	static constexpr int32 SlotUltimate = 10;
	static constexpr int32 SlotLegendary = 11;
	// Outside the pack ranges (skills 1..12, weapon spells 21+, relics 101..108, potion 200): heavy attack on 101
	// collided with relic slot 1 (FindAbilitySpecFromInputID picked either ability).
	static constexpr int32 InputLightAttack = 150;
	static constexpr int32 InputHeavyAttack = 151;

	virtual bool IsHero() const override { return true; }
	virtual FString GetDisplayName() const override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void OnRep_PlayerState() override;
	virtual void OnRep_Controller() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void HandleDeath(AActor* Killer) override;
	virtual FVector GetAimDirection() const override;
	virtual ADLCharacterBase* GetAimTarget() const override;

	// ---------- Skills ----------
	const FDLSkillDef* GetSkillDefForSlot(int32 Slot) const;
	FName GetSkillIdForSlot(int32 Slot) const;
	int32 GetSkillLevelForSlot(int32 Slot) const;
	EDLElement GetSkillElementForSlot(int32 Slot) const;
	bool IsSlotOnCooldown(int32 Slot) const;
	float GetCooldownRemaining(int32 Slot) const;
	float GetCooldownFraction(int32 Slot) const;
	void StartCooldown(int32 Slot, float Duration);
	static FString GetSlotKeyLabel(int32 Slot);
	/** Key label of a skill slot as the local player has it bound (Settings > Keybinds), on the device used last.
	 *  Falls back to GetSlotKeyLabel with the built-in keys. Local player only (HUD, local log lines). */
	FString GetBoundSlotKeyLabel(int32 Slot) const;
	int32 GetUnlockedPersonalSkills() const;

	// ---------- Weapon attacks ----------
	bool CanStartAttack() const;
	void ConsumeAttack(float Interval);
	// heavy_charge (Whitie 8 Dec): right click on a melee weapon = hold to charge, let go to strike.
	bool IsHeavyHeld() const { return bHeavyHeld; }
	/** Server: a release that arrived before the charge started (used within 1 s). */
	bool ConsumePendingHeavyRelease(float& OutFrac);
	/** Owning client: lets go of a charging heavy here and tells the server. */
	void ReleaseHeavyChargeLocal();
	UFUNCTION(Server, Reliable)
	void Server_ReleaseHeavyCharge(float Frac);
	FDLAttackHand GetAttackHand() const;
	float GetAttackReadyFraction() const;
	FVector GetGroundTargetPoint(float MaxRange) const;

	// ---------- Gear ----------
	const TArray<FDLItem>& GetInventory() const { return Inventory; }
	const TArray<FDLItem>& GetEquipped() const { return Equipped; }
	const FDLItem* GetLastPickedItem() const;
	const FDLItem* GetEquippedInSlot(EDLEquipSlot Slot) const;
	// Server: picks up an item (auto-equips into empty slots).
	bool AddItem(const FDLItem& Item);
	UFUNCTION(Server, Reliable)
	void Server_EquipItemById(FGuid ItemId);

	// ---------- XP ----------
	int32 GetXP() const { return XP; }
	// The hero's rolled ultimate (the "Ultimate: X" of the creation log); on the bar from the 12th personal unlock.
	FName GetStartingUltimate() const { return UltimateSkill; }
	int32 GetXPToNextLevel() const;
	void AddXP(int32 Amount);

	// ---------- Server hero save (UDLHeroSaveSubsystem) ----------
	// Server: the prototype part of the hero (look, level/XP, kit, gear, life/mana fraction) for the hero save.
	void WriteHeroSaveCore(FDLHeroSaveCore& Out) const;

	ADLCharacterBase* GetCurrentTarget() const;

	// ---------- IDLQuestHeroInterface (quests, exploration, achievements -> prototype hero + pack inventory) ----------
	virtual int32 GetHeroLevel_Implementation() const override { return CharacterLevel; }
	virtual void GrantXP_Implementation(int64 Amount, FName Source) override;
	virtual void GrantGold_Implementation(int64 Amount, FName Source) override;
	virtual void GrantItems_Implementation(const TArray<FDLItemInstance>& Items, FName Source) override;
	virtual void GrantItemById_Implementation(FName ItemId, int32 Count, FName Source) override;
	virtual void GrantUnlock_Implementation(FName UnlockId, FName Source) override;
	virtual void GrantAchievementReward_Implementation(FName AchievementId, const FString& RewardText) override;
	virtual int32 CountItem_Implementation(FName ItemId) const override;
	virtual void RemoveQuestItem_Implementation(FName ItemId, int32 Count) override;
	virtual float GetMagicFind_Implementation() const override;

	// ---------- IDLEnvironmentGear (weather hazards): prototype gear, or the pack inventory's equipment tags ----------
	virtual bool HasTorchInHand() const override;
	virtual float GetWarmTraitTotal() const override;
	virtual bool HasChestCover() const override;

	// ---------- IDLSocialHeroInterface (leaderboards, Hall of the Fallen): hero name, weapon, level, purse, gear ----------
	virtual FString GetSocialHeroName_Implementation() const override;
	virtual FName GetSocialWeapon_Implementation() const override;
	virtual int32 GetSocialLevel_Implementation() const override { return CharacterLevel; }
	virtual int64 GetSocialGold_Implementation() const override;
	virtual bool IsWearingNoArmor_Implementation() const override;
	virtual bool GetBestItem_Implementation(FString& OutText, FName& OutRarity) const override;

	// ---------- IDLAudioActorInterface (audio notifies, combat cues): voice set from the creator body, main-hand weapon type ----------
	virtual FName GetHeroVoiceSet_Implementation() const override { return bFemaleBody ? FName(TEXT("Female")) : FName(TEXT("Male")); }
	virtual FName GetMainWeaponType_Implementation() const override { return GetSocialWeapon_Implementation(); }

	// Test scaffolding (server, started with -DLAutoTest): fights the nearest enemy on its own.
	void AutoTestAct();
	// Test scaffolding: targets the nearest enemy without fighting (shows its aggro shape in screenshots).
	void AutoTestTargetNearest();
	// Test scaffolding (-DLGallery): equips one weapon of the given type and turns the camera to face the hero.
	void DebugShowWeapon(EDLWeaponType Type);
	// Rebuild M1 arena: equips Main (and Off when not None) on the server, clearing the weapon slots first.
	void DebugEquipWeapons(EDLWeaponType Main, EDLWeaponType Off);
	// Rolls and equips all 7 armour slots (arena testing). Seed 0 = random.
	void DebugEquipArmor(int32 Seed, EDLRarity Rarity, bool bClear);

	// Rebuild M1 right mouse: block with a shield in the off hand, aim-zoom with a bow, charge otherwise.
	UFUNCTION(Server, Reliable)
	void Server_SetBlocking(bool bNew);
	EDLWeaponType GetSlotWeaponType(EDLEquipSlot Slot) const;
	bool HasBowMainHand() const;
	bool bBlockHeld = false;
	bool bAimHeld = false;
	float AimBlend = 0.f;
	float GetAimBlend() const { return AimBlend; }
	// Test hook: press or release the light/heavy mouse action exactly as the input bindings do (local player).
	void DebugPress(bool bHeavy, bool bDown);
	// Test scaffolding (-DLEnemyGallery): stand at Location with a pulled-back camera looking along +X.
	void DebugGalleryView(const FVector& Location);
	// Test scaffolding (-DLMoveTest): runs the slide, climb, vault and dodge on its own and logs results.
	void TickMoveTest(float DeltaSeconds);
	const TArray<FDLLogLine>& GetLogLines() const { return LogLines; }
	void AddLocalLog(const FString& Text, FLinearColor Color);
	UFUNCTION(Client, Reliable)
	void Client_Log(const FString& Text, FLinearColor Color);
	bool IsHelpVisible() const { return bShowHelp; }

	// ---------- Ground loot pick-up (F, Whitie R4) ----------
	/** Local hero: pack ground items (ADLLootDropActor) in pick-up range that this player may take now, nearest first.
	 *  Drops just asked for (an F press waiting for the server) are left out, so the next press takes the next one. */
	int32 GetPickupCandidates(TArray<ADLLootDropActor*>& OutDrops) const;
	/** "F" as the local player has Pickup bound on the device used last (Settings > Keybinds). On a controller with no
	 *  Pickup.Pad key, the Interact button (it picks up the nearest drop too). Built-in label "F" without the pack. */
	FString GetPickupKeyLabel() const;
	/** The local player's Royal UI window subsystem when the Royal UI is on (settings bEnabled, dl.UI.Royal), else null.
	 *  F (after the ground drops) and Interact open its grave / vendor windows through TryInteract. */
	UDLRoyalWindowSubsystem* GetRoyalWindows() const;
	// Applies local settings from the settings menu (field of view).
	void ApplyUserSettings();
	bool IsFemaleBody() const { return bFemaleBody; }
	// Look made in the character creator (replicated to everyone).
	UDLAppearanceComponent* GetAppearanceComponent() const { return Appearance; }

	// ---------- Paired ultimate body (IDLPairedBody, Characters/DLHeroCharacterPaired.cpp) ----------
	virtual FDLPairedBodyInfo GetPairedBodyInfo_Implementation() const override;
	virtual void SetPairedWeaponsHidden_Implementation(bool bHideWeapons) override;
	virtual void SetPairedPartner_Implementation(APawn* Partner, bool bIsLead) override;
	virtual void SetPairedExpression_Implementation(FName Expression, float Weight) override;
	/** AnimBP / Control Rig: the partner of the running paired scene (null outside a scene) and whether this hero leads. */
	UFUNCTION(BlueprintPure, Category = "Paired") APawn* GetPairedPartner() const { return PairedPartner.Get(); }
	UFUNCTION(BlueprintPure, Category = "Paired") bool IsPairedLead() const { return bPairedLead; }
	/** Face AnimBP: weight 0..1 of a paired expression ("Smile", "Blush", "EyesClosed"); 0 when not set. */
	UFUNCTION(BlueprintPure, Category = "Paired") float GetPairedExpressionWeight(FName Expression) const;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void InitializeHero();          // server, once
	void RollStartingKit();         // server
	void GrantAbilities();          // server
	void RecalculateStats();        // server
	void RefreshSkillSlots();       // server
	// server: every new hero starts clean (pack PlayerState components). bResumingSavedHero: the hero save is imported
	// right after, so skip the new-hero setup (new HeroId / leaderboard record, starting waystones, level pool rolls).
	void ResetPlayerStateForNewHero(bool bResumingSavedHero = false);
	void ApplyHeroSaveCore(const FDLHeroSaveCore& In); // server: InitializeHero for a saved hero
	// Server: quest completed -> hero save soon (UDLQuestComponent::OnQuestCompleted).
	UFUNCTION()
	void HandleQuestCompletedForSave(FName QuestId, int64 QuestXP, int64 QuestGold, bool bRepeatable);
	// Worn armor: binds the PlayerState's pack inventory to the gear visual component (server/listen + clients).
	void BindPackGearVisuals();
	UFUNCTION()
	void HandlePackEquipmentChanged();
	// dual_wield_hands (9 Dec): the pack inventory's Main/Off hand weapons are the hero's real hands. They are mirrored
	// into Equipped (type, hands, look, rarity, weapon damage only), so swings, reach, held and hip/back models follow
	// them. Stats and spells stay with the pack (UDLInventoryComponent::ApplyStatsEffect / ApplyItemSpells). Server.
	void AdoptPackHands();          // InitializeHero: move an old prototype hand weapon into the pack, bind, mirror
	void MigrateProtoHandsToPack(); // the random starting weapon (or an old save's) becomes a real inventory item
	bool SyncHandsFromPack();       // true when Equipped hands changed
	UFUNCTION()
	void HandlePackWeaponsChanged();
	bool bHandsFromPack = false;    // set in InitializeHero when a pack inventory exists
	bool bPackHandsBound = false;
	void PushHUDTarget();          // owning client: show CurrentTarget in the pack HUD target frame
	void OnAttackSpeedPctChanged(const struct FOnAttributeChangeData& Data); // server: pack AttackSpeedPct modifiers
	float ComputeAttacksPerSecond(float GearBonusPct) const;
	// Prototype gear attack speed bonus (EDLStat::AttackSpeedPct) from the last RecalculateStats.
	float GearAttackSpeedPct = 0.f;
	bool bAttackSpeedBound = false;
	void EquipItem(const FDLItem& Item, TArray<FDLItem>& OutRemoved); // server
	void DropAllGear();             // server, on death

	virtual void PlayActionLocal(FName ActionId, float Duration) override;
	// Placeholder bodies until the MetaHuman character creator: UE5 Manny (male) or Quinn (female).
	void ApplyBody();
	UFUNCTION()
	void OnRep_Body();

	// Simple stand-in weapons in the hands, sized by weapon type and coloured by rarity.
	void UpdateWeaponVisuals();
public:
	// Test aids (arena grip screenshots).
	void DebugRefreshWeaponVisuals() { UpdateWeaponVisuals(); }
	UStaticMeshComponent* DebugHandMesh(bool bOff) const { return bOff ? OffHandMesh.Get() : MainHandMesh.Get(); }
	// rebuild grips (10 Dec): slides each held weapon so its grip sits in the hollow of the posed fist.
	void FitHeldToFist(UStaticMeshComponent* Comp, int32 Hand);
	TWeakObjectPtr<UStaticMesh> FistFitMesh[2];
	FVector FistFitBase[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FName FistFitSocket[2];
protected:
	// Out of combat the weapons are stowed: small ones at the hips, two-handers and shields on the back (cosmetic, every client).
	bool StowWeapon(UStaticMeshComponent* Comp, const struct FDLItem& Item, bool bOffHand);
	void UpdateWeaponDrawn();
	bool bWeaponsDrawn = false;
	float LastCombatVisualTime = -100.f;

	// Fix pack "anims": per-weapon clips (UDLHeroAnimSettings families + DT_SkillMontages) and draw/sheathe.
	/** Key for the clip tables: "Dual" for two 1H weapons, else the main-hand weapon type name ("None" unarmed). */
	FName GetAnimWeaponKey() const;
	/** True when the off hand holds a shield or buckler (asks the "ShieldOff" family first for heavy/guard clips). */
	bool HasShieldOffHand() const;
	/** The clip for a skill from DT_SkillMontages: its tuning row's MontageSlot, else one derived from its shape. */
	class UAnimSequenceBase* FindSkillClip(FName SkillId, const struct FDLSkillDef* Def) const;
	/** Plays the family's Draw/Sheathe on the upper body and swaps the weapon visual part-way; false = swap now. */
	bool BeginDrawSwap(bool bDraw);
	void FinishDrawSwap();
	void CancelPendingDraw();
	void PreloadAnimFamily();
	FTimerHandle PendingDrawTimer;
	int8 PendingDrawState = -1;   // -1 none, 0 sheathing, 1 drawing
	FName PreloadedAnimKey;
	UFUNCTION()
	void OnRep_Equipped();

	void CreateInputAssets();
	void TryActivateInputId(int32 InputId);

	// Input
	void Input_Move(const FInputActionValue& Value);
	void Input_Look(const FInputActionValue& Value);
	void Input_Zoom(const FInputActionValue& Value);
	void Input_JumpPressed();
	void Input_JumpReleased();
	void Input_SprintPressed();
	void Input_SprintReleased();
	void Input_SprintHoldPressed();
	void Input_SprintHoldReleased();
	void Input_CrouchPressed();
	void Input_CrouchReleased();
	void Input_Dodge();
	void Input_LightPressed();
	void Input_LightReleased();
	void Input_HeavyPressed();
	void Input_HeavyReleased();     // fix pack "bows": releasing right click looses a power shot
	void Input_CycleTarget();
	void Input_Equip();             // G: free revive while downed, else loot a nearby grave, else equip the last pick-up
	void Input_Mount();             // H: mount toggle ability (traversal pack)
	bool TryLootNearbyGrave();
	// G: take the nearest pack ground item (ADLLootDropActor) this player may take; the server re-checks everything.
	bool TryPickUpNearbyLoot();
	void Input_PickUp();            // F: pick up the nearest ground item (each press the next nearest), else open a grave / vendor (Royal UI)
	// Royal UI: open the nearest grave window, else the nearest vendor (UDLRoyalWindowSubsystem::TryInteract).
	bool TryRoyalInteract();
	void Input_ToggleHelp();
	void Input_Menu();
	void Input_Skill0()  { TryActivateInputId(0); }
	void Input_Skill1()  { TryActivateInputId(1); }
	void Input_Skill2()  { TryActivateInputId(2); }
	void Input_Skill3()  { TryActivateInputId(3); }
	void Input_Skill4()  { TryActivateInputId(4); }
	void Input_Skill5()  { TryActivateInputId(5); }
	void Input_Skill6()  { TryActivateInputId(6); }
	void Input_Skill7()  { TryActivateInputId(7); }
	void Input_Skill8()  { TryActivateInputId(8); }
	void Input_Skill9()  { TryActivateInputId(9); }
	void Input_Skill10() { TryActivateInputId(10); }
	void Input_Skill11() { TryActivateInputId(11); }
	// Relic bar (default Shift+1..8, LB+LT+face/D-pad on a pad): InputID UDLSkillComponent::FirstRelicInput + slot.
	void Input_RelicPressed(int32 SlotIndex);
	void Input_RelicReleased(int32 SlotIndex);
	void Input_Relic0() { Input_RelicPressed(0); }
	void Input_Relic1() { Input_RelicPressed(1); }
	void Input_Relic2() { Input_RelicPressed(2); }
	void Input_Relic3() { Input_RelicPressed(3); }
	void Input_Relic4() { Input_RelicPressed(4); }
	void Input_Relic5() { Input_RelicPressed(5); }
	void Input_Relic6() { Input_RelicPressed(6); }
	void Input_Relic7() { Input_RelicPressed(7); }
	void Input_Relic0Up() { Input_RelicReleased(0); }
	void Input_Relic1Up() { Input_RelicReleased(1); }
	void Input_Relic2Up() { Input_RelicReleased(2); }
	void Input_Relic3Up() { Input_RelicReleased(3); }
	void Input_Relic4Up() { Input_RelicReleased(4); }
	void Input_Relic5Up() { Input_RelicReleased(5); }
	void Input_Relic6Up() { Input_RelicReleased(6); }
	void Input_Relic7Up() { Input_RelicReleased(7); }
	/** Return Spell (B / hold D-pad down): the quest-granted UDLGameplayAbility_ReturnSpell. Fires once per press. */
	void Input_ReturnSpell();
	void Input_ReturnSpellReleased() { bReturnSpellPressed = false; }
	bool bReturnSpellPressed = false;
	/** True while the settings pack IMCs drive this hero (rebindable); false = built-in IMC_Hero keys. */
	bool bUsingPackInput = false;

	// ---- Pack skill bar routing (R5 group 1 skills-hud; Characters/DLHeroSkillRouting.cpp) ----
	// One owner per key at a time: the key fires the pack skill (UDLSkillComponent InputID) when the pack has one
	// there, else the prototype slot (fallback). Prototype UDLGA_Skill specs live on PrototypeSkillInputBase + slot.
public:
	/** Fix pack "melee_vfx": slash trail on the held melee weapon(s) for one swing (cosmetic, runs on each machine).
	 *  SwingDuration = the swing clip's length (attack speed already in it); WindowOverride >= 0 = start now, last that long. */
	void PlayWeaponTrail(float SwingDuration, float WindowOverride = -1.f);
	static constexpr int32 PrototypeSkillInputBase = 300;
	/** Key slots: 0..11 = the skill keys 1-8, Q, E, R, 9; 12..14 = pack skills 9-11 (0, -, =); 15 = 4th weapon spell (T);
	 *  16 = armour set spell (V). */
	static constexpr int32 NumPackKeySlots = 17;
	/** Pack InputID this key fires now, or INDEX_NONE when the prototype slot owns the key. */
	int32 ResolvePackSkillInput(int32 KeySlot) const;
	/** InputID the action bar shows for skill key 0..11: the pack id, else the prototype spec (PrototypeSkillInputBase + slot). */
	int32 ResolveSkillBarInputId(int32 KeySlot) const;
protected:
	bool RoutePackSkillKey(int32 KeySlot);
	void Input_SkillKeyReleased(int32 KeySlot);
	void Input_Skill0Up()  { Input_SkillKeyReleased(0); }
	void Input_Skill1Up()  { Input_SkillKeyReleased(1); }
	void Input_Skill2Up()  { Input_SkillKeyReleased(2); }
	void Input_Skill3Up()  { Input_SkillKeyReleased(3); }
	void Input_Skill4Up()  { Input_SkillKeyReleased(4); }
	void Input_Skill5Up()  { Input_SkillKeyReleased(5); }
	void Input_Skill6Up()  { Input_SkillKeyReleased(6); }
	void Input_Skill7Up()  { Input_SkillKeyReleased(7); }
	void Input_Skill8Up()  { Input_SkillKeyReleased(8); }
	void Input_Skill9Up()  { Input_SkillKeyReleased(9); }
	void Input_Skill10Up() { Input_SkillKeyReleased(10); }
	void Input_Skill11Up() { Input_SkillKeyReleased(11); }
	void Input_PackExtraPressed(int32 Index);
	void Input_PackExtra0() { Input_PackExtraPressed(0); }
	void Input_PackExtra1() { Input_PackExtraPressed(1); }
	void Input_PackExtra2() { Input_PackExtraPressed(2); }
	void Input_PackExtra3() { Input_PackExtraPressed(3); }
	void Input_PackExtra4() { Input_PackExtraPressed(4); }
	void Input_PackExtra0Up() { Input_SkillKeyReleased(12); }
	void Input_PackExtra1Up() { Input_SkillKeyReleased(13); }
	void Input_PackExtra2Up() { Input_SkillKeyReleased(14); }
	void Input_PackExtra3Up() { Input_SkillKeyReleased(15); }
	void Input_PackExtra4Up() { Input_SkillKeyReleased(16); }
	/** K (settings pack row UI.Skills): open the next stored card draft, or close ("Later") the open one. */
	void Input_OpenDraft();
	/** End of SetupPlayerInputComponent: release bindings, the extra keys and the local draft UI host. */
	void SetupPackSkillInput(class UEnhancedInputComponent* Input, class UDLKeybindSubsystem* Keys);
	/** Server, InitializeHero: a new hero (or a save without skills) gets its pack archetype + starting spell. */
	void PackSkillsOnNewHero(bool bHasSavedSkills);
	/** Server, end of PossessedBy: re-grant pack specs / relic spells missing on this pawn's ASC, catch up the level schedule. */
	void PackSkillsAfterPossess();
	/** Server, AddXP: run the pack level schedule (learn 1 of 3, card drafts, ultimate quest...). */
	void PackSkillsOnLevelUp();
	TArray<int32> PackKeyDownInput;
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> IA_PackExtras;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_OpenDraft;

	UFUNCTION(Server, Reliable)
	void Server_SetTarget(ADLCharacterBase* NewTarget);

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, Category = "Weapons")
	TObjectPtr<UStaticMeshComponent> MainHandMesh;

	UPROPERTY(VisibleAnywhere, Category = "Weapons")
	TObjectPtr<UStaticMeshComponent> OffHandMesh;

	// Body, hair, skin and jiggle from the character creator.
	UPROPERTY(VisibleAnywhere, Category = "Appearance")
	TObjectPtr<UDLAppearanceComponent> Appearance;

	// Fix pack "bows": draw, aim and arrow visuals of bows and crossbows (Combat/DLRangedComponent).
	UPROPERTY(VisibleAnywhere, Category = "Combat")
	TObjectPtr<UDLRangedComponent> Ranged;
	friend class UDLRangedComponent;

	// Starting weapon type picked in the creator (None = random).
	EDLWeaponType StartArchetype = EDLWeaponType::None;

	// Plain box used when a weapon type has no model in the project.
	UPROPERTY()
	TObjectPtr<UStaticMesh> FallbackWeaponMesh;

	// Paired ultimate scene state (cosmetic, every machine; set by ADLPairedScene through IDLPairedBody).
	TWeakObjectPtr<APawn> PairedPartner;
	bool bPairedLead = false;
	TMap<FName, float> PairedExpressionWeights;
	TArray<TWeakObjectPtr<USceneComponent>> PairedHiddenComponents;
	TArray<TWeakObjectPtr<AActor>> PairedHiddenActors;

	// ---------- Replicated state ----------
	UPROPERTY(Replicated)
	FString HeroName;

	UPROPERTY(ReplicatedUsing = OnRep_Body)
	bool bFemaleBody = false;

	UPROPERTY(Replicated)
	TArray<FName> SkillSlots;

	UPROPERTY(Replicated)
	TArray<int32> SkillSlotLevels;

	UPROPERTY(Replicated)
	TArray<FName> PersonalSkillKit;

	UPROPERTY(Replicated)
	FName UltimateSkill;

	UPROPERTY(Replicated)
	TArray<FDLItem> Inventory;

	UPROPERTY(ReplicatedUsing = OnRep_Equipped)
	TArray<FDLItem> Equipped;

	UPROPERTY(Replicated)
	FGuid LastPickedId;

	UPROPERTY(Replicated)
	int32 XP = 0;

	UPROPERTY(Replicated)
	TObjectPtr<ADLCharacterBase> CurrentTarget;

	// ---------- Local state ----------
	TArray<float> CooldownEnd;
	TArray<float> CooldownDuration;
	float NextAttackTime = 0.f;
	float LastAttackInterval = 2.f;
	mutable bool bOffHandNext = false;
	bool bLightHeld = false;
	bool bLightBuffered = false;
	// heavy_charge
	bool bHeavyHeld = false;
	float PendingHeavyReleaseFrac = -1.f;
	double PendingHeavyReleaseTime = -100.0;
	TWeakObjectPtr<class UAnimMontage> HeavyChargeMontage;
	bool bHeavyChargeOnHeavyClip = false;
	FTimerHandle HeavyHoldTimer;
	class UDLGA_HeavyAttack* FindHeavyAbility() const;
	void StartHeavyChargePose();
	bool ResumeHeavyChargePose(float Duration);
	void StopHeavyChargePose(float BlendOut);
	// playtest_8dec_b: release only when the mapped key is really up (see Input_HeavyReleased).
	TWeakObjectPtr<const class UInputAction> HeavyPollAction;
	FTimerHandle HeavyReleasePollTimer;
	bool IsHeavyKeyPhysicallyDown() const;
	bool bHeroInitialized = false;
	bool bShowHelp = true;
	float HelpAutoHideTime = 25.f;
	TArray<FDLLogLine> LogLines;
	/** Ground drops this client just asked the server for (and when): skipped by GetPickupCandidates for a moment. */
	TArray<TPair<TWeakObjectPtr<ADLLootDropActor>, float>> PickupRequested;

	int32 LightComboIndex = 0;

	int32 MT_Phase = 0;
	float MT_Time = 0.f;
	float MT_MaxSpeed = 0.f;
	float MT_MaxZ = 0.f;
	bool MT_SawSlide = false;
	bool MT_SawClimb = false;
	bool MT_SawMantle = false;
	bool MT_Pressed = false;
	FVector MT_Start = FVector::ZeroVector;

	// Input assets are created in code so the prototype needs no editor assets.
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> InputContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Move;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Look;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Zoom;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Jump;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Sprint;
	// Hold Left Shift to sprint (always hold, whatever the toggle setting; Caps Lock / L3 keep the toggle).
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_SprintHold;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Crouch;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Dodge;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Light;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Heavy;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Target;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Equip;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Help;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Menu;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Mount;   // H: mount toggle (summon cast / dismount)
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Pickup;  // F: pick up the nearest ground item
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> IA_Skills;
	// Built-in relic bar and controller layers (used only while the settings pack IMCs are missing).
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ReturnSpell;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_RelicModifier;   // Left Shift
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_PadLayerL;       // hold LB: skills 1-8
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_PadLayerR;       // hold LT: skills 9-12 (LB + LT: relics)
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> IA_Relics;
	/** With the pack IMCs: hero actions the pack has no row for yet (Crouch C, Help F1, Pickup F until the input assets
	 *  are rebuilt with the Pickup row). Not rebindable. */
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> ExtrasContext;
};
