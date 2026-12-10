#include "Abilities/DLSkillComponent.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLGameplayAbility_PairedUltimate.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLCurses.h"
#include "CoreSystems/DLCoreTypes.h"      // DLTags::State_Downed / State_Dead (draft window gate)
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "Engine/DataTable.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "Crafting/DLSupportGemRuntime.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#if __has_include("Crafting/DLSkillSupportComponent.h")
#include "Crafting/DLSkillSupportComponent.h"   // crafting pack: support gems
#define DL_WITH_SUPPORT_GEMS 1
#else
#define DL_WITH_SUPPORT_GEMS 0
#endif
#if __has_include("Quests/DLQuestComponent.h")
#include "Quests/DLQuestComponent.h"           // quest pack: level, choices, tutorial events
#include "Quests/DLQuestEvents.h"
#include "Social/DLSocialEvents.h"
#define DL_WITH_QUESTS 1
#else
#define DL_WITH_QUESTS 0
#endif

// ============================================================================ fast array callbacks
void FDLLearnedSkillArray::PostReplicatedAdd(const TArrayView<int32>&, int32) { if (Owner) { Owner->OnLearnedReplicated(); } }
void FDLLearnedSkillArray::PostReplicatedChange(const TArrayView<int32>&, int32) { if (Owner) { Owner->OnLearnedReplicated(); } }
void FDLLearnedSkillArray::PreReplicatedRemove(const TArrayView<int32>&, int32) { if (Owner) { Owner->OnLearnedReplicated(); } }

namespace
{
	FName SkillSlotEventName(int32 InputID) { return FName(*FString::Printf(TEXT("Skill_Slot%d"), InputID)); }
	bool IsBarSlot(int32 InputID) { return InputID >= UDLSkillComponent::FirstSkillInput && InputID < UDLSkillComponent::UltimateInput; }

	/** "DLAttributeSet.PhysicalDamagePct" -> "PhysicalDamagePct" */
	FString AttrShortName(const FString& In)
	{
		FString L, R;
		return In.Split(TEXT("."), &L, &R, ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? R : In;
	}

	/** GE_CardAttributes uses SetByCaller *names* (Data.Attr.X / Data.AttrPct.X), so no ini tags are needed for them. */
	void AddSetByCaller(TMap<FName, float>& Sum, const TCHAR* Prefix, const FString& Attr, float Value)
	{
		const FString Short = AttrShortName(Attr.TrimStartAndEnd());
		if (Short.IsEmpty() || FMath::IsNearlyZero(Value)) { return; }
		Sum.FindOrAdd(FName(*(FString(Prefix) + Short))) += Value;
	}

	/** Card attribute value: Life, Mana, ManaRegen, LifeRegen, Defense, WeaponDamage are % of base (Data.AttrPct, as a
	 *  fraction); everything else is added as points (Data.Attr). See FDLGeneralCardRow::Attribute. */
	void SkillCardAddAttribute(TMap<FName, float>& Sum, const FString& Attr, float Value)
	{
		static const TSet<FString> PctOfBaseAttrs = { TEXT("Life"), TEXT("Mana"), TEXT("ManaRegen"), TEXT("LifeRegen"), TEXT("Defense"), TEXT("WeaponDamage") };
		const bool bPct = PctOfBaseAttrs.Contains(AttrShortName(Attr.TrimStartAndEnd()));
		AddSetByCaller(Sum, bPct ? TEXT("Data.AttrPct.") : TEXT("Data.Attr."), Attr, bPct ? Value / 100.f : Value);
	}
}

// ============================================================================ basics
UDLSkillComponent::UDLSkillComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Learned.Owner = this;
}

UDLSkillComponent* UDLSkillComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLSkillComponent* C = Actor->FindComponentByClass<UDLSkillComponent>()) { return C; }
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) { PS = Pawn->GetPlayerState(); }
		else if (const AController* C = Cast<AController>(Actor)) { PS = C->PlayerState; }
		else if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner())) { PS = OwnerPawn->GetPlayerState(); } // summons, projectiles
	}
	return PS ? PS->FindComponentByClass<UDLSkillComponent>() : nullptr;
}

APlayerState* UDLSkillComponent::GetPlayerState() const
{
	AActor* Owner = GetOwner();
	if (APlayerState* PS = Cast<APlayerState>(Owner)) { return PS; }
	if (APawn* Pawn = Cast<APawn>(Owner)) { return Pawn->GetPlayerState(); }
	return nullptr;
}

UAbilitySystemComponent* UDLSkillComponent::GetASC() const
{
	APlayerState* PS = GetPlayerState();
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS ? PS : GetOwner())) { return ASC; }
	return PS ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()) : nullptr;
}

float UDLSkillComponent::ServerNow() const
{
	const UWorld* W = GetWorld();
	if (!W) { return 0.f; }
	const AGameStateBase* GS = W->GetGameState();
	return GS ? float(GS->GetServerWorldTimeSeconds()) : W->GetTimeSeconds();
}

FRandomStream& UDLSkillComponent::Rng()
{
	if (!bStreamSeeded) { Stream.Initialize(HeroSeed); bStreamSeeded = true; }
	return Stream;
}

void UDLSkillComponent::SeedDraftStream(int32 Salt)
{
	// Same hero + same level + same kind of draft = same offers, so closing/relogging can't fish.
	Stream.Initialize(int32(HashCombine(GetTypeHash(HeroSeed), GetTypeHash(Salt))));
	bStreamSeeded = true;
}

void UDLSkillComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Only the owner needs the build details; everyone needs the weapon (montages) and the paired opt-in.
	DOREPLIFETIME_CONDITION(UDLSkillComponent, Learned, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, Picks, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, Draft, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, PendingRewards, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, QueuedDraftCount, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, DraftWindowCloseServerTime, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, DraftReopenServerTime, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, RerollCrystals, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLSkillComponent, UltimateCharge, COND_OwnerOnly);
	DOREPLIFETIME(UDLSkillComponent, ArchetypeWeapon);
	DOREPLIFETIME(UDLSkillComponent, EquippedWeaponType);
	DOREPLIFETIME(UDLSkillComponent, bPairedOptIn);
}

void UDLSkillComponent::BeginPlay()
{
	Super::BeginPlay();
	Learned.Owner = this;
	BindToASC();
	// The hero pawn (and its ASC) usually arrives after this on clients, and changes after a death: rebind then.
	if (APlayerState* PS = GetPlayerState()) { PS->OnPawnSet.AddUniqueDynamic(this, &UDLSkillComponent::HandlePawnSet); }
	// Cursed-card body changes (Giant / Pixie size, Feather Bones jump) on every machine: they read the replicated Curse.*
	// tags on the hero's ASC, so other players see the size and the owning client predicts the same jump.
	GetWorld()->GetTimerManager().SetTimer(CurseBodyTimer, this, &UDLSkillComponent::CurseBodyTick, 0.5f, true);
	if (GetOwner()->HasAuthority())
	{
		// Paired ultimate invites: on by default (UDLPairedSettings::bDefaultAllowInvites, README section 2). The
		// player's saved choice arrives through UDLPairedUltimateComponent's prefs (AllowInvites).
		if (!bPairedOptInFromPlayer) { bPairedOptIn = UDLPairedSettings::Get()->bDefaultAllowInvites; }
		GetWorld()->GetTimerManager().SetTimer(UltimateTimer, this, &UDLSkillComponent::UltimateTick, 0.25f, true);
	}
}

void UDLSkillComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (APlayerState* PS = GetPlayerState()) { PS->OnPawnSet.RemoveDynamic(this, &UDLSkillComponent::HandlePawnSet); }
	UnbindASC();
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(RechargeTimer);
		W->GetTimerManager().ClearTimer(UltimateTimer);
		W->GetTimerManager().ClearTimer(DraftAutoPickTimer);
		W->GetTimerManager().ClearTimer(CurseTimer);
		W->GetTimerManager().ClearTimer(CurseBodyTimer);
		W->GetTimerManager().ClearTimer(MirrorDanceTimer);
		W->GetTimerManager().ClearTimer(DraftCombatLimitTimer);
	}
	Super::EndPlay(Reason);
}

void UDLSkillComponent::BindToASC()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (ASC == BoundASC.Get()) { return; }
	UnbindASC();
	if (!ASC) { return; }
	BoundASC = ASC;

	if (GetOwner()->HasAuthority())
	{
		KillEventHandle = ASC->GenericGameplayEventCallbacks.FindOrAdd(DLAbilityTags::Event_Skill_Kill)
			.AddUObject(this, &UDLSkillComponent::OnKillEvent);
		// Draft window limit in combat (owner decision 5): State.InCombat is granted by UDLCombatMeterComponent.
		InCombatTagHandle = ASC->RegisterGameplayTagEvent(DLAbilityTags::State_InCombat, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &UDLSkillComponent::OnInCombatTagChanged);
	}
	// Gear that changes skill numbers (both sides: the client HUD previews the same numbers).
	for (const FGameplayAttribute& A : { UDLAttributeSet::GetAreaOfEffectAttribute(), UDLAttributeSet::GetCooldownRecoveryAttribute(),
		UDLAttributeSet::GetGrantedSpellLevelAttribute() })
	{
		AttributeHandles.Add(ASC->GetGameplayAttributeValueChangeDelegate(A).AddUObject(this, &UDLSkillComponent::OnGearAttributeChanged));
	}
#if DL_WITH_SUPPORT_GEMS
	AActor* Avatar = ASC->GetAvatarActor();
	UDLSkillSupportComponent* Sup = Avatar ? Avatar->FindComponentByClass<UDLSkillSupportComponent>() : nullptr;
	if (!Sup && GetPlayerState()) { Sup = GetPlayerState()->FindComponentByClass<UDLSkillSupportComponent>(); }
	if (Sup) { Sup->OnSupportsChanged.AddUniqueDynamic(this, &UDLSkillComponent::HandleSupportsChanged); }
#endif
	InvalidateParams();
}

void UDLSkillComponent::HandlePawnSet(APlayerState* InPlayerState, APawn* NewPawn, APawn* OldPawn)
{
	BindToASC(); // no-op when the ASC did not change; InvalidateParams otherwise
}

void UDLSkillComponent::UnbindASC()
{
	UAbilitySystemComponent* ASC = BoundASC.Get();
	if (ASC)
	{
		if (KillEventHandle.IsValid())
		{
			if (auto* D = ASC->GenericGameplayEventCallbacks.Find(DLAbilityTags::Event_Skill_Kill)) { D->Remove(KillEventHandle); }
		}
		if (InCombatTagHandle.IsValid())
		{
			ASC->RegisterGameplayTagEvent(DLAbilityTags::State_InCombat, EGameplayTagEventType::NewOrRemoved).Remove(InCombatTagHandle);
		}
		const FGameplayAttribute Attrs[] = { UDLAttributeSet::GetAreaOfEffectAttribute(), UDLAttributeSet::GetCooldownRecoveryAttribute(),
			UDLAttributeSet::GetGrantedSpellLevelAttribute() };
		for (int32 i = 0; i < AttributeHandles.Num() && i < UE_ARRAY_COUNT(Attrs); ++i)
		{
			ASC->GetGameplayAttributeValueChangeDelegate(Attrs[i]).Remove(AttributeHandles[i]);
		}
	}
	KillEventHandle.Reset();
	InCombatTagHandle.Reset();
	AttributeHandles.Reset();
	BoundASC.Reset();
}

// ============================================================================ life cycle
void UDLSkillComponent::InitNewHero(FName InArchetype, int32 Seed)
{
	ResetForNewLife();
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }

	HeroSeed = Seed != 0 ? Seed : FMath::Rand();
	SeedDraftStream(0);

	// "Random" archetype: any weapon that has a Starting pool.
	if (InArchetype.IsNone() || InArchetype == S->RandomArchetypeName)
	{
		TArray<FName> Weapons;
		for (const FName& N : Data->GetAllSkillNames())
		{
			const FDLSkillTuningRow* T = Data->GetTuning(N);
			if (T && T->Source == EDLSkillSource::Weapon && T->Pool == TEXT("Starting") && !T->Weapon.IsNone()) { Weapons.AddUnique(T->Weapon); }
		}
		InArchetype = Weapons.Num() ? Weapons[Rng().RandHelper(Weapons.Num())] : NAME_None;
	}
	ArchetypeWeapon = InArchetype;
	EquippedWeaponType = InArchetype;
	HandleLevelUp(1);
	EnsurePairedUltimateGranted(); // ResetForNewLife cleared it (g1 review fix)
}

void UDLSkillComponent::ResetForNewLife()
{
	if (!GetOwner()->HasAuthority()) { return; }
	for (const FDLLearnedSkill& E : Learned.Items) { ClearSpec(E.Slot); }
	GrantedSpecs.Reset();
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		if (PairedSpec.IsValid()) { ASC->ClearAbility(PairedSpec); }
		if (CardAttributesHandle.IsValid()) { ASC->RemoveActiveGameplayEffect(CardAttributesHandle); }
	}
	PairedSpec = FGameplayAbilitySpecHandle();
	CardAttributesHandle = FActiveGameplayEffectHandle();
	SetDrafting(false);

	Learned.Items.Reset();
	Learned.MarkArrayDirty();
	Picks.Reset();
	RebuildCardAttributes(); // no picks left: removes curse tags
	Draft = FDLDraftState();
	ParkedDraft = FDLDraftState();
	PendingRewards.Reset();
	QueuedDrafts.Reset();
	DraftOfferCache.Reset();
	DraftKind = EDraftKind::None;
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(DraftCombatLimitTimer); }
	DraftWindowCloseServerTime = 0.f;
	DraftReopenServerTime = 0.f;
	bDraftWindowSawCombat = false;
	RerollCrystals = 0;
	UltimateCharge = 0.f;
	LastProcessedLevel = 0;
	ArchetypeWeapon = NAME_None;
	EquippedWeaponType = NAME_None;
	HeroSeed = 0;
	bStreamSeeded = false;
	InvalidateParams();
	OnRep_Draft();
	OnRep_Pending();
	OnRep_DraftQueue();
}

void UDLSkillComponent::HandleLevelUp(int32 NewLevel)
{
	if (!GetOwner()->HasAuthority()) { return; }
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	if (!Data) { return; }

	const int32 PendingBefore = PendingRewards.Num();
	for (int32 L = LastProcessedLevel + 1; L <= NewLevel; ++L)
	{
		for (const FDLLevelReward& R : Data->GetRewardsForLevel(L))
		{
			switch (R.Event)
			{
			case EDLLevelEvent::StartingSpell:
			{
				// Whitie: starting spells come ONLY from the starting weapon's own pool.
				TArray<FName> Pool = Data->GetStartingPool(ArchetypeWeapon);
				SeedDraftStream(L * 16 + 1);
				for (int32 i = 0; i < S->StartingSpellCount && Pool.Num() > 0; ++i)
				{
					const int32 Pick = Rng().RandHelper(Pool.Num());
					LearnSkill(Pool[Pick], NextFreeSkillSlot(), L);
					Pool.RemoveAtSwap(Pick);
				}
				break;
			}
			case EDLLevelEvent::UltimateQuest:
				break; // the red quest's last step 'Choice UltimateDraft_<Theme>' opens the draft (UDLQuestComponent::PromptStoryChoiceIfNeeded)
			case EDLLevelEvent::SkillUnlock:
			case EDLLevelEvent::CardDraft:
				PendingRewards.Add(R);
				break;
			default:
				break;
			}
		}
	}
	LastProcessedLevel = FMath::Max(LastProcessedLevel, NewLevel);
	OnRep_Pending();

#if DL_WITH_QUESTS
	if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(GetOwner())) { Q->NotifyLevelChanged(NewLevel); }
#endif
	// Owner decision 5: level-ups stack in the queue (several at once if XP jumps); the HUD shows "Draft ready".
	if (PendingRewards.Num() > PendingBefore) { NotifyDraft(EDLDraftNotify::DraftQueued); }
	if (S->DraftAutoPickSeconds > 0.f && Draft.Stage == EDLDraftStage::None) { ProcessNextReward(); }
}

void UDLSkillComponent::EnsurePairedUltimateGranted()
{
	if (!GetOwner()->HasAuthority()) { return; }
	BindToASC();
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return; }
	if (PairedSpec.IsValid() && ASC->FindAbilitySpecFromHandle(PairedSpec)) { return; } // already on this ASC
	PairedSpec = FGameplayAbilitySpecHandle();
	const FName PairedSkill = UDLAbilitySettings::Get()->PairedUltimateSkill;
	if (UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this); Data && Data->GetTuning(PairedSkill))
	{
		TSubclassOf<UGameplayAbility> Cls = Data->GetAbilityClass(PairedSkill);
		// R5: GA_PairedUltimate is an empty BP child (no graph). Until the asset exists GetAbilityClass returns the
		// generic skill ability (or nothing): use the native paired ability instead.
		if (!Cls || !Cls->IsChildOf(UDLGameplayAbility_PairedUltimate::StaticClass())) { Cls = UDLGameplayAbility_PairedUltimate::StaticClass(); }
		if (Cls)
		{
			FGameplayAbilitySpec Spec(Cls, 1, INDEX_NONE, this);
			Spec.GetDynamicSpecSourceTags().AddTag(UDLSkillCombat::SkillTag(PairedSkill));
			Spec.GetDynamicSpecSourceTags().AddTag(UDLSkillCombat::AbilityIdTag(PairedSkill));
			PairedSpec = ASC->GiveAbility(Spec);
		}
	}
}

void UDLSkillComponent::RefreshGrantedAbilities()
{
	if (!GetOwner()->HasAuthority()) { return; }
	BindToASC();
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return; }

	for (const TPair<int32, FGameplayAbilitySpecHandle>& It : GrantedSpecs) { ASC->ClearAbility(It.Value); }
	GrantedSpecs.Reset();
	for (FDLLearnedSkill& E : Learned.Items) { GrantSpec(E); }

	// Paired ultimate: granted to every hero with no key; the ultimate key fires it when a partner is near.
	if (PairedSpec.IsValid()) { ASC->ClearAbility(PairedSpec); PairedSpec = FGameplayAbilitySpecHandle(); }
	EnsurePairedUltimateGranted();

	CardAttributesHandle = FActiveGameplayEffectHandle(); // a new ASC has none of ours
	CurseConditionalHandle = FActiveGameplayEffectHandle();
	CurseConditionalMask = 0;
	RebuildCardAttributes();
	if (Draft.Stage != EDLDraftStage::None) { DraftingHandle = FActiveGameplayEffectHandle(); SetDrafting(true); }
}

// ============================================================================ save
FDLSkillSaveData UDLSkillComponent::ExportSave() const
{
	FDLSkillSaveData Out;
	Out.ArchetypeWeapon = ArchetypeWeapon;
	Out.Picks = Picks;
	Out.RerollCrystals = RerollCrystals;
	Out.LastProcessedLevel = LastProcessedLevel;
	Out.Seed = HeroSeed;
	Out.UltimateCharge = UltimateCharge;
	const float Now = ServerNow();
	for (const FDLLearnedSkill& E : Learned.Items)
	{
		if (E.ItemId.IsValid()) { continue; } // weapon / relic spells come back with their item
		Out.Skills.Add(E);
		float Remaining = 0.f;
		if (ProjectedCharges(E, Now, &Remaining) < E.MaxCharges && Remaining > 0.f) { Out.CooldownLeft.Add(E.Skill, Remaining); }
	}
	// An open-but-unpicked level draft is still pending (it is re-rolled from the same seed on load).
	for (const FDLLevelReward& R : PendingRewards) { Out.PendingLevels.Add(R.Level); }
	// The whole draft queue (owner decision 5): stored level / free drafts as they are (a free draft keeps its quality),
	// then the quest/NPC drafts. An open quest/NPC window is saved first in line with its offers, as the combat limit parks it.
	Out.bHasDraftQueue = true;
	for (const FDLLevelReward& R : PendingRewards)
	{
		FDLSavedLevelReward& S = Out.PendingRewardList.AddDefaulted_GetRef();
		S.Level = R.Level;
		S.Event = R.Event;
		S.Choices = R.Choices;
		S.MinQuality = R.MinQuality;
	}
	const bool bOpenIsLevelDraft = Draft.Stage != EDLDraftStage::None && (DraftKind == EDraftKind::Level || DraftKind == EDraftKind::Free);
	Out.ParkedLevelDraft = bOpenIsLevelDraft ? Draft : ParkedDraft;
	if (Draft.Stage != EDLDraftStage::None && DraftKind != EDraftKind::None && !bOpenIsLevelDraft)
	{
		FDLSavedQueuedDraft& S = Out.QueuedDrafts.AddDefaulted_GetRef();
		S.Kind = uint8(DraftKind);
		S.Theme = DraftTheme;
		S.MinQuality = Draft.MinQuality;
		S.SwapInput = DraftSwapInput;
		S.Parked = Draft;
	}
	for (const FQueuedDraft& Q : QueuedDrafts)
	{
		FDLSavedQueuedDraft& S = Out.QueuedDrafts.AddDefaulted_GetRef();
		S.Kind = uint8(Q.Kind);
		S.Theme = Q.Theme;
		S.MinQuality = Q.MinQuality;
		S.SwapInput = Q.SwapInput;
		S.Parked = Q.Parked;
	}
	return Out;
}

void UDLSkillComponent::ImportSave(const FDLSkillSaveData& Save)
{
	if (!GetOwner()->HasAuthority()) { return; }
	ResetForNewLife();
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }

	HeroSeed = Save.Seed;
	ArchetypeWeapon = Save.ArchetypeWeapon;
	EquippedWeaponType = Save.ArchetypeWeapon;
	RerollCrystals = Save.RerollCrystals;
	LastProcessedLevel = Save.LastProcessedLevel;
	UltimateCharge = Save.UltimateCharge;
	Picks = Save.Picks;
	for (const FDLLearnedSkill& E : Save.Skills)
	{
		if (!Data->GetTuning(E.Skill)) { UE_LOG(LogDLAbilities, Warning, TEXT("Save: unknown skill %s dropped"), *E.Skill.ToString()); continue; }
		const float* Left = Save.CooldownLeft.Find(E.Skill);
		LearnSkill(E.Skill, E.Slot, E.LearnedLevel, FGuid(), Left ? *Left : 0.f);
	}
	if (Save.bHasDraftQueue)
	{
		for (const FDLSavedLevelReward& S : Save.PendingRewardList)
		{
			if (S.Event != EDLLevelEvent::SkillUnlock && S.Event != EDLLevelEvent::CardDraft) { continue; }
			FDLLevelReward& R = PendingRewards.AddDefaulted_GetRef();
			R.Level = S.Level;
			R.Event = S.Event;
			R.Choices = S.Choices;
			R.MinQuality = S.MinQuality;
		}
		for (const FDLSavedQueuedDraft& S : Save.QueuedDrafts)
		{
			const EDraftKind Kind = EDraftKind(S.Kind);
			if (Kind != EDraftKind::UltimateUnlock && Kind != EDraftKind::UltimateUpgrade && Kind != EDraftKind::TrainerSwap) { continue; }
			FQueuedDraft Q{ Kind, S.Theme, S.MinQuality, S.SwapInput };
			Q.Parked = S.Parked; // same offers and reroll state; ProcessNextReward re-checks that they are still valid
			QueuedDrafts.Add(Q);
		}
		// OpenDraftForReward reopens it when its level comes up (same offers, same reroll state).
		if (Save.ParkedLevelDraft.Stage != EDLDraftStage::None) { ParkedDraft = Save.ParkedLevelDraft; ParkedDraft.OpenedServerTime = 0.f; }
	}
	else
	{
		TSet<int32> Done;
		for (int32 L : Save.PendingLevels)
		{
			if (Done.Contains(L)) { continue; }
			Done.Add(L);
			for (const FDLLevelReward& R : Data->GetRewardsForLevel(L))
			{
				if (R.Event == EDLLevelEvent::SkillUnlock || R.Event == EDLLevelEvent::CardDraft) { PendingRewards.Add(R); }
			}
		}
	}
	RebuildCardAttributes();
	InvalidateParams();
	OnRep_Picks();
	OnRep_Pending();
	EnsurePairedUltimateGranted(); // ResetForNewLife cleared it (g1 review fix)
}

// ============================================================================ learned skills / specs
FDLLearnedSkill* UDLSkillComponent::FindLearned(int32 InputID)
{
	return Learned.Items.FindByPredicate([InputID](const FDLLearnedSkill& E) { return E.Slot == InputID; });
}

const FDLLearnedSkill* UDLSkillComponent::FindLearned(int32 InputID) const
{
	return Learned.Items.FindByPredicate([InputID](const FDLLearnedSkill& E) { return E.Slot == InputID; });
}

const FDLLearnedSkill* UDLSkillComponent::FindLearnedBySkill(FName Skill, int32 InputID) const
{
	if (const FDLLearnedSkill* E = FindLearned(InputID); E && E->Skill == Skill) { return E; }
	return Learned.Items.FindByPredicate([Skill](const FDLLearnedSkill& E) { return E.Skill == Skill; });
}

FName UDLSkillComponent::GetSkillInSlot(int32 InputID) const
{
	const FDLLearnedSkill* E = FindLearned(InputID);
	return E ? E->Skill : NAME_None;
}

int32 UDLSkillComponent::NextFreeSkillSlot() const
{
	for (int32 Id = FirstSkillInput; Id < UltimateInput; ++Id)
	{
		if (!FindLearned(Id)) { return Id; }
	}
	return INDEX_NONE;
}

void UDLSkillComponent::MarkLearnedDirty(FDLLearnedSkill& E)
{
	Learned.MarkItemDirty(E);
	OnSkillsChanged.Broadcast();
}

bool UDLSkillComponent::LearnSkill(FName Skill, int32 InputID, int32 Level, FGuid ItemId, float CooldownLeft)
{
	if (!GetOwner()->HasAuthority() || InputID == INDEX_NONE) { return false; }
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data || !Data->GetTuning(Skill)) { return false; }

	if (FindLearned(InputID))
	{
		ClearSpec(InputID);
		Learned.Items.RemoveAll([InputID](const FDLLearnedSkill& E) { return E.Slot == InputID; });
		Learned.MarkArrayDirty();
	}

	FDLLearnedSkill& E = Learned.Items.AddDefaulted_GetRef();
	E.Skill = Skill;
	E.Slot = InputID;
	E.LearnedLevel = Level;
	E.ItemId = ItemId;
	ParamsCache.Remove(Skill);
	const FDLSkillParams P = GetResolvedParams(Skill);
	E.MaxCharges = FMath::Max(1, P.MaxCharges);
	E.Charges = E.MaxCharges;
	if (CooldownLeft > 0.f)
	{
		E.Charges = E.MaxCharges - 1;
		E.RechargeDuration = FMath::Max(CooldownLeft, P.CooldownSec);
		E.RechargeEndServerTime = ServerNow() + CooldownLeft;
		GetWorld()->GetTimerManager().SetTimer(RechargeTimer, this, &UDLSkillComponent::RechargeTick, 0.1f, true);
	}
	GrantSpec(E);
	MarkLearnedDirty(E);

	ReportQuestClientEvent(TEXT("Equip"), SkillSlotEventName(InputID)); // tutorial "Equip Skill_Slot2"
	return true;
}

void UDLSkillComponent::GrantSpec(FDLLearnedSkill& Entry)
{
	UAbilitySystemComponent* ASC = GetASC();
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!ASC || !Data || !GetOwner()->HasAuthority()) { return; }
	ClearSpec(Entry.Slot);

	TSubclassOf<UGameplayAbility> Cls = Data->GetAbilityClass(Entry.Skill);
	if (!Cls) { UE_LOG(LogDLAbilities, Error, TEXT("No ability class for %s"), *Entry.Skill.ToString()); return; }

	// InputID = slot: the HUD and Enhanced Input use the same numbers. Identity lives in the source tags.
	FGameplayAbilitySpec Spec(Cls, 1, Entry.Slot, this);
	Spec.GetDynamicSpecSourceTags().AddTag(UDLSkillCombat::SkillTag(Entry.Skill));
	if (const FGameplayTag Id = UDLSkillCombat::AbilityIdTag(Entry.Skill); Id.IsValid()) { Spec.GetDynamicSpecSourceTags().AddTag(Id); }
	GrantedSpecs.Add(Entry.Slot, ASC->GiveAbility(Spec));
}

void UDLSkillComponent::ClearSpec(int32 InputID)
{
	FGameplayAbilitySpecHandle H;
	if (!GrantedSpecs.RemoveAndCopyValue(InputID, H)) { return; }
	if (UAbilitySystemComponent* ASC = GetASC()) { ASC->ClearAbility(H); }
}

bool UDLSkillComponent::GrantItemSkill(FName Skill, int32 InputID, FGuid ItemId, float CooldownLeft)
{
	if (InputID < FirstWeaponSpellInput) { UE_LOG(LogDLAbilities, Warning, TEXT("GrantItemSkill: %d is a bar slot"), InputID); return false; }
	return LearnSkill(Skill, InputID, LastProcessedLevel, ItemId, CooldownLeft);
}

float UDLSkillComponent::RevokeItemSkill(int32 InputID)
{
	if (!GetOwner()->HasAuthority()) { return 0.f; }
	const FDLLearnedSkill* E = FindLearned(InputID);
	if (!E) { return 0.f; }
	float Remaining = 0.f;
	if (ProjectedCharges(*E, ServerNow(), &Remaining) >= E->MaxCharges) { Remaining = 0.f; }
	ClearSpec(InputID);
	Learned.Items.RemoveAll([InputID](const FDLLearnedSkill& X) { return X.Slot == InputID; });
	Learned.MarkArrayDirty();
	OnSkillsChanged.Broadcast();
	return Remaining;
}

void UDLSkillComponent::Server_SwapSlots_Implementation(int32 A, int32 B)
{
	if (A == B || !IsBarSlot(A) || !IsBarSlot(B)) { return; }
	FDLLearnedSkill* EA = FindLearned(A);
	FDLLearnedSkill* EB = FindLearned(B);
	if (!EA && !EB) { return; }
	ClearSpec(A);
	ClearSpec(B);
	if (EA) { EA->Slot = B; }
	if (EB) { EB->Slot = A; }
	// Re-fetch: the pointers stay valid (no reallocation), but grant in a stable order.
	if (FDLLearnedSkill* NA = FindLearned(A)) { GrantSpec(*NA); Learned.MarkItemDirty(*NA); }
	if (FDLLearnedSkill* NB = FindLearned(B)) { GrantSpec(*NB); Learned.MarkItemDirty(*NB); }
	OnSkillsChanged.Broadcast();
	ReportQuestClientEvent(TEXT("SwapSkill"), TEXT("AnySkill")); // R5 quests: Q_G_HM_03 "SwapSkill AnySkill" (server: reports directly)
}

// ============================================================================ cooldowns / charges
void UDLSkillComponent::SettleCharges(FDLLearnedSkill& E, float Now)
{
	while (E.RechargeEndServerTime > 0.f && Now >= E.RechargeEndServerTime)
	{
		E.Charges = FMath::Min(E.Charges + 1, E.MaxCharges);
		if (E.Charges >= E.MaxCharges || E.RechargeDuration <= 0.f) { E.RechargeEndServerTime = 0.f; }
		else { E.RechargeEndServerTime += E.RechargeDuration; }
	}
}

int32 UDLSkillComponent::ProjectedCharges(const FDLLearnedSkill& E, float Now, float* OutRemaining)
{
	FDLLearnedSkill Copy = E;
	SettleCharges(Copy, Now);
	if (OutRemaining) { *OutRemaining = Copy.RechargeEndServerTime > 0.f ? FMath::Max(0.f, Copy.RechargeEndServerTime - Now) : 0.f; }
	return Copy.Charges;
}

bool UDLSkillComponent::HasChargeReady(FName Skill, int32 InputID) const
{
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const bool bUltimate = InputID == UltimateInput || Skill == S->PairedUltimateSkill;
	if (bUltimate && UltimateCharge < 1.f) { return false; }
	const FDLLearnedSkill* E = FindLearnedBySkill(Skill, InputID);
	if (!E) { return true; } // not bar-managed (paired ultimate, core abilities)
	return ProjectedCharges(*E, ServerNow()) > 0;
}

void UDLSkillComponent::ConsumeCharge(FName Skill, int32 InputID, float CooldownSec, int32 MaxCharges)
{
	// Server owns the numbers; the predicting client waits for replication (abilities still activate predicted).
	if (!GetOwner()->HasAuthority()) { return; }
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	if (InputID == UltimateInput || Skill == S->PairedUltimateSkill) { UltimateCharge = 0.f; }

	FDLLearnedSkill* E = const_cast<FDLLearnedSkill*>(FindLearnedBySkill(Skill, InputID));
	if (!E || CooldownSec <= 0.f) { return; }
	const float Now = ServerNow();
	SettleCharges(*E, Now);
	E->MaxCharges = FMath::Max(1, MaxCharges);
	E->Charges = FMath::Clamp(E->Charges, 0, E->MaxCharges) - 1;
	if (E->Charges < 0) { E->Charges = 0; }
	if (E->RechargeEndServerTime <= 0.f)
	{
		E->RechargeDuration = CooldownSec;
		E->RechargeEndServerTime = Now + CooldownSec;
	}
	MarkLearnedDirty(*E);
	GetWorld()->GetTimerManager().SetTimer(RechargeTimer, this, &UDLSkillComponent::RechargeTick, 0.1f, true);
}

void UDLSkillComponent::RechargeTick()
{
	const float Now = ServerNow();
	bool bAny = false;
	for (FDLLearnedSkill& E : Learned.Items)
	{
		if (E.RechargeEndServerTime <= 0.f) { continue; }
		const int32 Before = E.Charges;
		SettleCharges(E, Now);
		if (E.Charges != Before) { MarkLearnedDirty(E); }
		bAny |= E.RechargeEndServerTime > 0.f;
	}
	if (!bAny) { GetWorld()->GetTimerManager().ClearTimer(RechargeTimer); }
}

void UDLSkillComponent::GetCooldown(FName Skill, int32 InputID, float& Remaining, float& Duration) const
{
	Remaining = 0.f;
	Duration = 0.f;
	if (const FDLLearnedSkill* E = FindLearnedBySkill(Skill, InputID))
	{
		const int32 Charges = ProjectedCharges(*E, ServerNow(), &Remaining);
		Duration = E->RechargeDuration;
		if (Charges > 0 && E->MaxCharges > 1) { /* HUD shows the recharge swirl + charge count */ }
		else if (Charges > 0) { Remaining = 0.f; }
	}
	if (InputID == UltimateInput && UltimateCharge < 1.f)
	{
		const float MeterLeft = (1.f - UltimateCharge) * UltimateFillSeconds;
		if (MeterLeft > Remaining) { Remaining = MeterLeft; Duration = UltimateFillSeconds; }
	}
}

void UDLSkillComponent::ResetCooldown(FName Skill)
{
	if (!GetOwner()->HasAuthority()) { return; }
	for (FDLLearnedSkill& E : Learned.Items)
	{
		if (E.Skill != Skill) { continue; }
		E.Charges = E.MaxCharges;
		E.RechargeEndServerTime = 0.f;
		MarkLearnedDirty(E);
	}
}

void UDLSkillComponent::ReduceCooldownsByFraction(FName OnlySkill, float Fraction)
{
	if (!GetOwner()->HasAuthority() || FMath::IsNearlyZero(Fraction)) { return; }
	const float Now = ServerNow();
	bool bAny = false;
	for (FDLLearnedSkill& E : Learned.Items)
	{
		if ((!OnlySkill.IsNone() && E.Skill != OnlySkill) || E.RechargeEndServerTime <= 0.f || E.RechargeDuration <= 0.f) { continue; }
		E.RechargeEndServerTime -= E.RechargeDuration * FMath::Clamp(Fraction, -2.f, 1.f);
		SettleCharges(E, Now);
		MarkLearnedDirty(E);
		bAny |= E.RechargeEndServerTime > 0.f;
	}
	if (bAny) { GetWorld()->GetTimerManager().SetTimer(RechargeTimer, this, &UDLSkillComponent::RechargeTick, 0.1f, true); }
}

// ============================================================================ ultimate meter
void UDLSkillComponent::AddUltimateCharge(float AmountPct)
{
	if (!GetOwner()->HasAuthority() || !FindLearned(UltimateInput)) { return; }
	UltimateCharge = FMath::Clamp(UltimateCharge + AmountPct / 100.f, 0.f, 1.f);
}

void UDLSkillComponent::UltimateTick()
{
	if (UltimateCharge >= 1.f || UltimateFillSeconds <= 0.f || !FindLearned(UltimateInput)) { return; }
	UltimateCharge = FMath::Min(1.f, UltimateCharge + 0.25f / UltimateFillSeconds);
}

// ============================================================================ params
void UDLSkillComponent::InvalidateParams()
{
	ParamsCache.Reset();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// Charges cards (+1 charge) take effect right away.
		for (FDLLearnedSkill& E : Learned.Items)
		{
			const int32 Max = FMath::Max(1, GetResolvedParams(E.Skill).MaxCharges);
			if (Max != E.MaxCharges)
			{
				if (Max > E.MaxCharges) { E.Charges += Max - E.MaxCharges; }
				E.MaxCharges = Max;
				E.Charges = FMath::Min(E.Charges, Max);
				Learned.MarkItemDirty(E);
			}
		}
	}
	OnSkillsChanged.Broadcast();
}

FDLSkillParams UDLSkillComponent::GetResolvedParams(FName Skill) const
{
	if (const FDLSkillParams* P = ParamsCache.Find(Skill)) { return *P; }
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return FDLSkillParams(); }
	const UAbilitySystemComponent* ASC = GetASC();
	const FDLSkillParams P = Data->ResolveParams(Skill, Picks, ASC);
	// Without the hero's ASC (client before the pawn arrives) the numbers miss gear: don't keep them.
	if (ASC) { ParamsCache.Add(Skill, P); }
	return P;
}

FDLSkillParams UDLSkillComponent::PreviewWithCard(FName Skill, const FDLCardOffer& Offer) const
{
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return FDLSkillParams(); }
	TArray<FDLCardPick> Temp = Picks;
	FDLCardPick& P = Temp.AddDefaulted_GetRef();
	P.Skill = Skill;
	P.CardRow = Offer.CardRow;
	P.Quality = Offer.Quality;
	return Data->ResolveParams(Skill, Temp, GetASC());
}

int32 UDLSkillComponent::CountStacks(FName CardRow) const
{
	int32 N = 0;
	for (const FDLCardPick& P : Picks) { N += P.CardRow == CardRow ? 1 : 0; }
	return N;
}

TArray<FDLCardPick> UDLSkillComponent::GetPicksForSkill(FName Skill) const
{
	return Picks.FilterByPredicate([Skill](const FDLCardPick& P) { return P.Skill == Skill; });
}

void UDLSkillComponent::OnGearAttributeChanged(const FOnAttributeChangeData&) { InvalidateParams(); }
void UDLSkillComponent::HandleSupportsChanged() { InvalidateParams(); }

// ============================================================================ general + cursed cards -> one GE
void UDLSkillComponent::RebuildCardAttributes()
{
	UAbilitySystemComponent* ASC = GetASC();
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!ASC || !Data || !GetOwner()->HasAuthority()) { return; }
	if (CardAttributesHandle.IsValid()) { ASC->RemoveActiveGameplayEffect(CardAttributesHandle); CardAttributesHandle = FActiveGameplayEffectHandle(); }

	TMap<FName, float> Sum;
	FGameplayTagContainer Curses;
	for (const FDLCardPick& P : Picks)
	{
		if (const FDLGeneralCardRow* G = Data->GetGeneralCard(P.CardRow))
		{
			const FDLCardQualityRow* Q = Data->GetQuality(P.Quality);
			const float V = G->Value * (Q ? Q->ValueMult : 1.f);
			TArray<FString> Attrs;
			G->Attribute.ParseIntoArray(Attrs, TEXT("|"));
			for (const FString& A : Attrs) { SkillCardAddAttribute(Sum, A, V); }
			// Drawback "Life:-10" = -10% of that attribute (does not scale with quality). AttrPct is a fraction.
			FString DA, DV;
			if (G->Drawback.Split(TEXT(":"), &DA, &DV)) { AddSetByCaller(Sum, TEXT("Data.AttrPct."), DA, FCString::Atof(*DV) / 100.f); }
		}
		else if (const FDLCursedCardRow* C = Data->GetCursedCard(P.CardRow))
		{
			SkillCardAddAttribute(Sum, C->BenefitAttribute, C->BenefitValue);   // same % of base rules as general cards
			SkillCardAddAttribute(Sum, C->DrawbackAttribute, C->DrawbackValue); // Hollow LifeRegen -100 = no regen
			// Second attribute of a card text the table has no column for (Magnet gold find, Giant area, Pixie dodge).
			for (const TPair<FString, float>& X : DLCurses::GetExtraCardAttributes(C->CurseTag)) { SkillCardAddAttribute(Sum, X.Key, X.Value); }
			if (!C->CurseTag.IsNone())
			{
				const FGameplayTag T = FGameplayTag::RequestGameplayTag(C->CurseTag, false);
				if (T.IsValid()) { Curses.AddTag(T); } // the behaviours read these tags (DLCurses.h / DLCurses.cpp)
			}
		}
	}

	// Curse tags: replicated loose tags, so the owning client's HUD/abilities see them too.
	for (const FGameplayTag& T : AppliedCurses) { ASC->RemoveLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	AppliedCurses = Curses;
	for (const FGameplayTag& T : AppliedCurses) { ASC->AddLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	RefreshCurseRuntime(); // timers for the curses that tick (eruption, lightning rod, drains, frenzy, red mist)
	if (Sum.Num() == 0) { return; }

	TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->CardAttributesEffect.LoadSynchronous();
	if (!GE) { GE = UDLGE_CardAttributes::StaticClass(); }
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
	if (!Spec.IsValid()) { return; }
	// The GE has a SetByCaller modifier per attribute: FillSpec sets them all (Additive 0, MultiplyAdditive 1 + fraction).
	UDLGE_CardAttributes::FillSpec(*Spec.Data.Get(), Sum);
	CardAttributesHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}

// ============================================================================ drafts
void UDLSkillComponent::SetDrafting(bool bOn)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || !GetOwner()->HasAuthority()) { return; }
	const bool bHas = DraftingHandle.IsValid();
	if (bOn == bHas) { return; }

	if (bOn)
	{
		// Whitie: while choosing, the hero is immortal and can't act. Cancel everything running (pack skills, prototype
		// attacks, charges, channels); no passive/always-on abilities are granted anywhere.
		ASC->CancelAbilities(nullptr);
		TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->DraftingEffect.LoadSynchronous();
		if (!GE) { GE = UDLGE_Drafting::StaticClass(); }
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
		Spec.Data->DynamicGrantedTags.AddTag(DLAbilityTags::State_Drafting); // the attribute set zeroes damage on this tag
		DraftingHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
	else
	{
		if (DraftingHandle.IsValid()) { ASC->RemoveActiveGameplayEffect(DraftingHandle); }
		DraftingHandle = FActiveGameplayEffectHandle();
	}
}

void UDLSkillComponent::Server_OpenDraft_Implementation()
{
	if (Draft.Stage != EDLDraftStage::None) { return; }
	// Owner decision 5: allowed in combat (bAllowDraftInCombat true), the game never pauses; in combat the re-open
	// cooldown applies (CanOpenDraftWindow) so the immortal window can't be chained to escape death.
	float CooldownLeft = 0.f;
	if (PendingRewards.Num() + QueuedDrafts.Num() == 0 || !CanOpenDraftWindow(&CooldownLeft))
	{
		NotifyDraft(CooldownLeft > 0.f ? EDLDraftNotify::ReopenOnCooldown : EDLDraftNotify::OpenRefused, CooldownLeft);
		return;
	}
	ProcessNextReward();
}

void UDLSkillComponent::ProcessNextReward()
{
	if (Draft.Stage != EDLDraftStage::None) { return; }
	if (!CanOpenDraftWindow()) { return; } // stays queued (downed/dead, or the in-combat re-open cooldown)
	if (QueuedDrafts.Num() > 0)
	{
		const FQueuedDraft Q = QueuedDrafts[0];
		QueuedDrafts.RemoveAt(0);
		// A quest/NPC draft closed by the combat time limit reopens with the same offers while they are still valid.
		bool bRestore = Q.Parked.Stage != EDLDraftStage::None;
		if (bRestore && Q.Kind == EDraftKind::UltimateUpgrade) { bRestore = Q.Parked.TargetSkill == GetSkillInSlot(UltimateInput); }
		if (bRestore && Q.Parked.Stage == EDLDraftStage::ChooseNewSkill)
		{
			for (const FName& Choice : Q.Parked.SkillChoices) { if (FindLearnedBySkill(Choice, INDEX_NONE)) { bRestore = false; break; } }
		}
		if (bRestore)
		{
			DraftKind = Q.Kind;
			DraftTheme = Q.Theme;
			DraftSwapInput = Q.SwapInput;
			DraftOfferCache.Reset();
			Draft = Q.Parked;
			Draft.OpenedServerTime = ServerNow();
			SetDrafting(true);
			OnRep_Draft();
			OnDraftWindowOpened();
			return;
		}
		OpenSpecialDraft(Q.Kind, Q.Theme, Q.MinQuality, Q.SwapInput);
		return;
	}
	if (PendingRewards.Num() > 0) { OpenDraftForReward(PendingRewards[0]); }
}

// ---------------------------------------------------------------------------- draft queue / in-combat window
bool UDLSkillComponent::IsHeroInCombat() const
{
	const UAbilitySystemComponent* ASC = GetASC();
	return ASC && ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
}

bool UDLSkillComponent::IsHeroDownedOrDead() const
{
	const UAbilitySystemComponent* ASC = GetASC();
	return ASC && (ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead));
}

bool UDLSkillComponent::CanOpenDraftWindow(float* OutCooldownLeft) const
{
	if (OutCooldownLeft) { *OutCooldownLeft = 0.f; }
	if (Draft.Stage != EDLDraftStage::None) { return false; }
	// Downed: the free revive button and the bleed-out must not be touched by an immortal draft window (guess).
	if (IsHeroDownedOrDead()) { return false; }
	if (IsHeroInCombat())
	{
		if (!UDLAbilitySettings::Get()->bAllowDraftInCombat) { return false; }
		const float Left = DraftReopenServerTime - ServerNow();
		if (Left > 0.f)
		{
			if (OutCooldownLeft) { *OutCooldownLeft = Left; }
			return false;
		}
	}
	return true;
}

float UDLSkillComponent::GetDraftWindowTimeLeft() const
{
	if (Draft.Stage == EDLDraftStage::None || DraftWindowCloseServerTime <= 0.f) { return 0.f; }
	return FMath::Max(0.f, DraftWindowCloseServerTime - ServerNow());
}

float UDLSkillComponent::GetDraftReopenCooldownLeft() const
{
	if (!IsHeroInCombat()) { return 0.f; }
	return FMath::Max(0.f, DraftReopenServerTime - ServerNow());
}

bool UDLSkillComponent::CanOpenDraftNow() const
{
	return QueuedDraftCount > 0 && CanOpenDraftWindow();
}

bool UDLSkillComponent::RequestOpenNextDraft()
{
	if (Draft.Stage != EDLDraftStage::None) { return true; } // already open: the HUD just shows it
	if (QueuedDraftCount <= 0)
	{
		OnDraftNotify.Broadcast(EDLDraftNotify::OpenRefused, QueuedDraftCount, 0.f);
		return false;
	}
	float CooldownLeft = 0.f;
	if (!CanOpenDraftWindow(&CooldownLeft))
	{
		OnDraftNotify.Broadcast(CooldownLeft > 0.f ? EDLDraftNotify::ReopenOnCooldown : EDLDraftNotify::OpenRefused, QueuedDraftCount, CooldownLeft);
		return false;
	}
	Server_OpenDraft();
	return true;
}

void UDLSkillComponent::OnDraftWindowOpened()
{
	if (!GetOwner()->HasAuthority()) { return; }
	bDraftWindowSawCombat = false;
	UpdateDraftCombatLimit();
}

void UDLSkillComponent::UpdateDraftCombatLimit()
{
	UWorld* W = GetWorld();
	if (!W || !GetOwner()->HasAuthority()) { return; }
	FTimerManager& TM = W->GetTimerManager();
	const bool bInCombatWindow = Draft.Stage != EDLDraftStage::None && IsHeroInCombat();
	if (bInCombatWindow) { bDraftWindowSawCombat = true; }
	const float MaxOpen = UDLAbilitySettings::Get()->DraftCombatMaxOpenSeconds;
	if (bInCombatWindow && MaxOpen > 0.f)
	{
		if (!TM.IsTimerActive(DraftCombatLimitTimer))
		{
			TM.SetTimer(DraftCombatLimitTimer, this, &UDLSkillComponent::OnDraftCombatLimitReached, MaxOpen, false);
			DraftWindowCloseServerTime = ServerNow() + MaxOpen;
			OnRep_DraftQueue();
			NotifyDraft(EDLDraftNotify::CombatTimeLimit, MaxOpen);
		}
	}
	else if (TM.IsTimerActive(DraftCombatLimitTimer) || DraftWindowCloseServerTime > 0.f)
	{
		// Out of combat (or closed): no limit.
		TM.ClearTimer(DraftCombatLimitTimer);
		DraftWindowCloseServerTime = 0.f;
		OnRep_DraftQueue();
	}
}

void UDLSkillComponent::OnDraftCombatLimitReached()
{
	DraftWindowCloseServerTime = 0.f;
	if (Draft.Stage == EDLDraftStage::None || !IsHeroInCombat()) { OnRep_DraftQueue(); return; }
	ParkOpenDraft(); // the draft stays queued with the same offers
	NotifyDraft(EDLDraftNotify::ClosedByCombatLimit);
}

void UDLSkillComponent::ParkOpenDraft()
{
	if (!GetOwner()->HasAuthority() || Draft.Stage == EDLDraftStage::None) { return; }
	if (DraftKind == EDraftKind::Level || DraftKind == EDraftKind::Free)
	{
		ParkedDraft = Draft; // reopened by OpenDraftForReward (same level = same offers)
	}
	else
	{
		FQueuedDraft Q{ DraftKind, DraftTheme, Draft.MinQuality, DraftSwapInput };
		Q.Parked = Draft;
		QueuedDrafts.Insert(Q, 0); // first in line, as it was open
	}
	Draft = FDLDraftState();
	DraftKind = EDraftKind::None;
	DraftTheme = NAME_None;
	DraftSwapInput = INDEX_NONE;
	GetWorld()->GetTimerManager().ClearTimer(DraftAutoPickTimer);
	SetDrafting(false);
	OnDraftWindowClosed();
	OnRep_Draft();
}

void UDLSkillComponent::OnDraftWindowClosed()
{
	if (!GetOwner()->HasAuthority()) { return; }
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(DraftCombatLimitTimer); }
	DraftWindowCloseServerTime = 0.f;
	const float Cooldown = UDLAbilitySettings::Get()->DraftCombatReopenCooldown;
	if ((bDraftWindowSawCombat || IsHeroInCombat()) && Cooldown > 0.f) { DraftReopenServerTime = ServerNow() + Cooldown; }
	bDraftWindowSawCombat = false;
	OnRep_DraftQueue();
}

void UDLSkillComponent::OnInCombatTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	UpdateDraftCombatLimit();
	if (NewCount <= 0 && Draft.Stage == EDLDraftStage::None)
	{
		UpdateDraftQueueInfo();
		if (QueuedDraftCount > 0) { NotifyDraft(EDLDraftNotify::CombatEndedDraftsWaiting); }
	}
}

void UDLSkillComponent::UpdateDraftQueueInfo()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	const bool bOpenIsStored = Draft.Stage != EDLDraftStage::None && (DraftKind == EDraftKind::Level || DraftKind == EDraftKind::Free);
	const int32 NewCount = FMath::Max(0, PendingRewards.Num() - (bOpenIsStored ? 1 : 0)) + QueuedDrafts.Num();
	if (NewCount != QueuedDraftCount)
	{
		QueuedDraftCount = NewCount;
		OnRep_DraftQueue();
	}
}

void UDLSkillComponent::NotifyDraft(EDLDraftNotify Kind, float Seconds)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	UpdateDraftQueueInfo();
	Client_DraftNotify(Kind, QueuedDraftCount, Seconds);
}

void UDLSkillComponent::Client_DraftNotify_Implementation(EDLDraftNotify Kind, int32 QueuedCount, float Seconds)
{
	OnDraftNotify.Broadcast(Kind, QueuedCount, Seconds);
}

void UDLSkillComponent::OpenDraftForReward(const FDLLevelReward& Reward)
{
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }
	DraftKind = EDraftKind::Level;

	if (ParkedDraft.Stage != EDLDraftStage::None && ParkedDraft.Level == Reward.Level)
	{
		Draft = ParkedDraft; // closed earlier without picking: same offers
	}
	else
	{
		DraftOfferCache.Reset();
		Draft = FDLDraftState();
		Draft.Level = Reward.Level;
		Draft.MinQuality = Reward.MinQuality;
		SeedDraftStream(Reward.Level * 16 + int32(Reward.Event) + 2);

		const bool bUnlock = Reward.Event == EDLLevelEvent::SkillUnlock && NextFreeSkillSlot() != INDEX_NONE;
		if (bUnlock)
		{
			TSet<FName> Known;
			for (const FDLLearnedSkill& E : Learned.Items) { Known.Add(E.Skill); }
			Draft.Stage = EDLDraftStage::ChooseNewSkill;
			Draft.SkillChoices = Data->RollSkillChoices(ArchetypeWeapon, FMath::Max(1, Reward.Choices), Known, Rng());
			if (Draft.SkillChoices.Num() == 0) { Draft.Stage = EDLDraftStage::ChooseTargetSpell; } // pool exhausted: cards instead
		}
		else
		{
			Draft.Stage = EDLDraftStage::ChooseTargetSpell; // a full bar turns unlocks into card drafts
		}
		if (Draft.Stage == EDLDraftStage::ChooseTargetSpell)
		{
			// Spells that can take cards (+ None = General cards, shown as its own tile).
			const bool bWeaponCards = UDLAbilitySettings::Get()->bCardsOnWeaponSpells;
			Draft.SkillChoices.Reset();
			for (const FDLLearnedSkill& E : Learned.Items)
			{
				const FDLSkillTuningRow* T = Data->GetTuning(E.Skill);
				if (!T || !T->bCardsAllowed || Data->GetCardsForSkill(E.Skill).Num() == 0) { continue; }
				if (E.Slot >= FirstRelicInput || (E.Slot >= FirstWeaponSpellInput && !bWeaponCards)) { continue; }
				Draft.SkillChoices.AddUnique(E.Skill);
			}
		}
	}
	Draft.OpenedServerTime = ServerNow();
	SetDrafting(true);
	OnRep_Draft();
	OnDraftWindowOpened();
	ReportQuestClientEvent(TEXT("OpenUI"), TEXT("UI_CardDraft"));

	const float Auto = UDLAbilitySettings::Get()->DraftAutoPickSeconds;
	if (Auto > 0.f)
	{
		GetWorld()->GetTimerManager().SetTimer(DraftAutoPickTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			// Auto-pick walks the stages with the first option (only when the designer turns it on).
			for (int32 Guard = 0; Guard < 3 && Draft.Stage != EDLDraftStage::None; ++Guard)
			{
				if (Draft.Stage == EDLDraftStage::ChooseNewSkill) { Server_ChooseSkill_Implementation(0); }
				else if (Draft.Stage == EDLDraftStage::ChooseTargetSpell) { Server_ChooseTarget_Implementation(Draft.SkillChoices.Num() ? Draft.SkillChoices[0] : NAME_None); }
				else if (Draft.Stage == EDLDraftStage::ChooseCard) { Server_PickCard_Implementation(0); }
			}
		}), Auto, false);
	}
}

void UDLSkillComponent::Server_CloseDraft_Implementation()
{
	if (Draft.Stage == EDLDraftStage::None) { return; }
	// Only level drafts can be put away; NPC/quest drafts must be finished (the NPC is right there). In combat the time
	// limit also closes quest/NPC drafts (they go back to the front of the queue, see ParkOpenDraft).
	if (DraftKind != EDraftKind::Level && DraftKind != EDraftKind::Free) { return; }
	ParkOpenDraft();
}

void UDLSkillComponent::OpenSpecialDraft(EDraftKind Kind, FName Theme, EDLCardQuality MinQuality, int32 SwapInput)
{
	if (!GetOwner()->HasAuthority()) { return; }
	// Another draft open, or (owner decision 5) the in-combat re-open cooldown / downed: wait in the queue.
	if (!CanOpenDraftWindow())
	{
		QueuedDrafts.Add({ Kind, Theme, MinQuality, SwapInput });
		NotifyDraft(EDLDraftNotify::DraftQueued);
		return;
	}
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }

	DraftKind = Kind;
	DraftTheme = Theme;
	DraftSwapInput = SwapInput;
	DraftOfferCache.Reset();
	Draft = FDLDraftState();
	Draft.Level = LastProcessedLevel;
	Draft.MinQuality = MinQuality;
	SeedDraftStream(int32(GetTypeHash(Theme)) ^ (int32(Kind) << 24) ^ (LastProcessedLevel * 977) ^ CountStacks(NAME_None));

	switch (Kind)
	{
	case EDraftKind::UltimateUnlock:
	{
		// 1 of 3 of that boss's 5 ultimates. Theme "Ember" matches UltimateBoss "Boss_EmberHeretic" and ULT_Ember_*.
		TArray<FName> Pool;
		for (const FName& N : Data->GetAllSkillNames())
		{
			const FDLSkillTuningRow* T = Data->GetTuning(N);
			if (T && T->Source == EDLSkillSource::Ultimate &&
				(T->UltimateBoss == Theme || T->UltimateBoss.ToString().Contains(Theme.ToString()) || N.ToString().StartsWith(TEXT("ULT_") + Theme.ToString() + TEXT("_"))))
			{
				Pool.Add(N);
			}
		}
		for (int32 i = 0; i < 3 && Pool.Num() > 0; ++i)
		{
			const int32 P = Rng().RandHelper(Pool.Num());
			Draft.SkillChoices.Add(Pool[P]);
			Pool.RemoveAtSwap(P);
		}
		Draft.Stage = Draft.SkillChoices.Num() ? EDLDraftStage::ChooseNewSkill : EDLDraftStage::None;
		break;
	}
	case EDraftKind::UltimateUpgrade:
		Draft.TargetSkill = GetSkillInSlot(UltimateInput);
		Draft.Cards = RollUltimateUpgrades(Theme, 3);
		Draft.Stage = (!Draft.TargetSkill.IsNone() && Draft.Cards.Num()) ? EDLDraftStage::ChooseCard : EDLDraftStage::None;
		break;
	case EDraftKind::TrainerSwap:
	{
		TSet<FName> Known;
		for (const FDLLearnedSkill& E : Learned.Items) { Known.Add(E.Skill); }
		Draft.SkillChoices = Data->RollSkillChoices(ArchetypeWeapon, 3, Known, Rng());
		Draft.Stage = Draft.SkillChoices.Num() ? EDLDraftStage::ChooseNewSkill : EDLDraftStage::None;
		break;
	}
	default:
		break;
	}

	if (Draft.Stage == EDLDraftStage::None)
	{
		UE_LOG(LogDLAbilities, Warning, TEXT("Special draft (%d, %s) had nothing to offer"), int32(Kind), *Theme.ToString());
		DraftKind = EDraftKind::None;
		return;
	}
	Draft.OpenedServerTime = ServerNow();
	SetDrafting(true);
	OnRep_Draft();
	OnDraftWindowOpened();
	ReportQuestClientEvent(TEXT("OpenUI"), TEXT("UI_CardDraft"));
}

TArray<FDLCardOffer> UDLSkillComponent::RollUltimateUpgrades(FName Theme, int32 Count)
{
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	TArray<FName> Pool;
	if (Theme == FName(TEXT("Random")))
	{
		// Endless red quest (Q_R_Endless, 'UpgradeDraft_Random'): any boss's upgrades not taken yet.
		if (const UDataTable* Table = Data ? UDLAbilitySettings::Get()->UltimateUpgradeTable.LoadSynchronous() : nullptr)
		{
			for (const FName& Row : Table->GetRowNames())
			{
				if (Data->GetUltimateUpgrade(Row) && CountStacks(Row) == 0) { Pool.Add(Row); }
			}
		}
	}
	for (int32 i = 1; Data && Theme != FName(TEXT("Random")) && i <= 10; ++i)
	{
		const FName Row(*FString::Printf(TEXT("UPG_%s_%d"), *Theme.ToString(), i));
		if (Data->GetUltimateUpgrade(Row) && CountStacks(Row) == 0) { Pool.Add(Row); } // each upgrade once
	}
	TArray<FDLCardOffer> Out;
	for (int32 i = 0; i < Count && Pool.Num() > 0; ++i)
	{
		const int32 P = Rng().RandHelper(Pool.Num());
		FDLCardOffer& O = Out.AddDefaulted_GetRef();
		O.CardRow = Pool[P];
		O.Quality = EDLCardQuality::Legendary;
		O.Table = 3;
		Pool.RemoveAtSwap(P);
	}
	return Out;
}

void UDLSkillComponent::OpenUltimateDraft(FName Theme) { OpenSpecialDraft(EDraftKind::UltimateUnlock, Theme, EDLCardQuality::Legendary, INDEX_NONE); }
void UDLSkillComponent::OpenUltimateUpgradeDraft(FName Theme) { OpenSpecialDraft(EDraftKind::UltimateUpgrade, Theme, EDLCardQuality::Legendary, INDEX_NONE); }

void UDLSkillComponent::GrantFreeDraft(EDLCardQuality MinQuality)
{
	if (!GetOwner()->HasAuthority()) { return; }
	// A free card draft (tutorial Q_Y00_06): first in line, opened right away if nothing else is open.
	FDLLevelReward R;
	R.Level = LastProcessedLevel;
	R.Event = EDLLevelEvent::CardDraft;
	R.Choices = 3;
	R.MinQuality = MinQuality;
	PendingRewards.Insert(R, 0);
	OnRep_Pending();
	if (CanOpenDraftWindow()) { ParkedDraft = FDLDraftState(); OpenDraftForReward(R); DraftKind = EDraftKind::Free; UpdateDraftQueueInfo(); }
	else { NotifyDraft(EDLDraftNotify::DraftQueued); } // owner decision 5: waits in the queue (in-combat cooldown, downed)
}

bool UDLSkillComponent::HandleQuestUnlock(FName UnlockId, FName Source)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return false; }
	const FString U = UnlockId.ToString();
	if (UnlockId == FName(TEXT("Feature_CardDraft")))
	{
		GrantFreeDraft(); // tutorial Q_Y00_06
		return true;
	}
	if (UnlockId == FName(TEXT("Skill_Slot12_Ultimate")))
	{
		// Normally already learned at the quest's 'Choice UltimateDraft_<Theme>' step. Fallback for quest data
		// without that step: the theme comes from the quest id (Q_R24_Ember -> Ember).
		FString Theme;
		if (!FindLearned(UltimateInput) && Source.ToString().Split(TEXT("Q_R24_"), nullptr, &Theme) && !Theme.IsEmpty())
		{
			OpenUltimateDraft(FName(*Theme));
		}
		return true;
	}
	if (U.StartsWith(TEXT("UltimateUpgradeDraft_")))
	{
		return true; // the draft was opened (and picked) at the quest's 'Choice UpgradeDraft_<Theme>' step
	}
	return false;
}

void UDLSkillComponent::AddRerollCrystals(int32 Count)
{
	if (GetOwner()->HasAuthority()) { RerollCrystals = FMath::Max(0, RerollCrystals + Count); }
}

bool UDLSkillComponent::LearnUltimateNow(FName Skill)
{
	if (!GetOwner()->HasAuthority() || Skill.IsNone()) { return false; }
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data || !Data->GetTuning(Skill)) { return false; }
	if (FindLearned(UltimateInput))
	{
		// Same rule as the ultimate draft: replacing an ultimate drops its upgrades.
		const FName Old = GetSkillInSlot(UltimateInput);
		if (Old != Skill)
		{
			Picks.RemoveAll([Old](const FDLCardPick& P) { return P.Skill == Old; });
			OnRep_Picks();
		}
	}
	return LearnSkill(Skill, UltimateInput, LastProcessedLevel);
}

bool UDLSkillComponent::OpenTrainerSwap(int32 InputID)
{
	const FDLLearnedSkill* E = FindLearned(InputID);
	if (!E || !IsBarSlot(InputID) || E->ItemId.IsValid()) { return false; }
	OpenSpecialDraft(EDraftKind::TrainerSwap, NAME_None, EDLCardQuality::Magic, InputID);
	return true;
}

void UDLSkillComponent::Server_ChooseSkill_Implementation(int32 Index)
{
	if (Draft.Stage != EDLDraftStage::ChooseNewSkill || !Draft.SkillChoices.IsValidIndex(Index)) { return; }
	const FName Skill = Draft.SkillChoices[Index];

	switch (DraftKind)
	{
	case EDraftKind::UltimateUnlock:
		if (FindLearned(UltimateInput))
		{
			// Replacing an ultimate drops its upgrades (they belong to the old one).
			const FName Old = GetSkillInSlot(UltimateInput);
			Picks.RemoveAll([Old](const FDLCardPick& P) { return P.Skill == Old; });
			OnRep_Picks();
		}
		LearnSkill(Skill, UltimateInput, LastProcessedLevel);
		UltimateCharge = 1.f; // first one is ready to try
		ReportQuestChoice(TEXT("UltimateDraft_") + DraftTheme.ToString());
		break;
	case EDraftKind::TrainerSwap:
	{
		const FName Old = GetSkillInSlot(DraftSwapInput);
		Picks.RemoveAll([Old](const FDLCardPick& P) { return P.Skill == Old; }); // guess: its cards are lost
		OnRep_Picks();
		LearnSkill(Skill, DraftSwapInput, LastProcessedLevel);
		ReportQuestChoice(TEXT("TrainerSwap"));
		break;
	}
	default:
	{
		const int32 Slot = NextFreeSkillSlot();
		if (Slot == INDEX_NONE) { return; }
		LearnSkill(Skill, Slot, Draft.Level);
		break;
	}
	}
	FinishDraft();
}

void UDLSkillComponent::Server_ChooseTarget_Implementation(FName Skill)
{
	if (Draft.Stage != EDLDraftStage::ChooseTargetSpell && Draft.Stage != EDLDraftStage::ChooseCard) { return; }
	if (DraftKind == EDraftKind::UltimateUpgrade) { return; }
	if (Draft.bRerollUsed && Skill != Draft.TargetSkill) { return; } // the reroll locks the target
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }

	if (Skill.IsNone()) { if (!UDLAbilitySettings::Get()->bOfferGeneralCards) { return; } }
	else if (!Draft.SkillChoices.Contains(Skill)) { return; }

	TArray<FDLCardOffer>* Cached = DraftOfferCache.Find(Skill);
	if (!Cached)
	{
		// Each target's offers come from their own seed (draft level + kind + target), so the order in which the player
		// looks at the targets, a relog or a parked draft can't fish for other cards.
		SeedDraftStream(int32(HashCombine(GetTypeHash(Draft.Level * 16 + int32(DraftKind) + 2), GetTypeHash(Skill))));
		TArray<FDLCardOffer> Offers = Data->RollCards(Skill, 3, Draft.MinQuality, Rng());
		// Owner decision 4 Dec: a cursed card only ever comes as an optional extra next to the normal cards. The chance is
		// read before touching the stream, so with the default 0 the offers stay exactly as before.
		const float CursedChance = UDLAbilitySettings::Get()->DraftCursedOfferChance;
		if (CursedChance > 0.f && Rng().FRand() < CursedChance) { Data->AddOptionalCursedOffer(Offers, Rng()); }
		Cached = &DraftOfferCache.Add(Skill, Offers);
	}
	Draft.TargetSkill = Skill;
	Draft.Cards = *Cached;
	for (FDLCardOffer& O : Draft.Cards) { O.OwnedStacks = CountStacks(O.CardRow); }
	Draft.Stage = EDLDraftStage::ChooseCard;
	OnRep_Draft();
}

void UDLSkillComponent::Server_Reroll_Implementation()
{
	if (Draft.Stage != EDLDraftStage::ChooseCard || Draft.bRerollUsed || RerollCrystals <= 0) { return; }
	if (DraftKind == EDraftKind::UltimateUpgrade) { return; } // boss upgrades are fixed
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data) { return; }
	--RerollCrystals;
	Draft.bRerollUsed = true;
	UDLSocialEvents::ReportStat(GetOwner(), TEXT("RerollCrystalsUsed"), 1);   // social stat
	SeedDraftStream(int32(HashCombine(GetTypeHash(Draft.Level * 16 + int32(DraftKind) + 3), GetTypeHash(Draft.TargetSkill))));
	Draft.Cards = Data->RerollCards(Draft.TargetSkill, 3, Draft.MinQuality, Rng());
	for (FDLCardOffer& O : Draft.Cards) { O.OwnedStacks = CountStacks(O.CardRow); }
	DraftOfferCache.Add(Draft.TargetSkill, Draft.Cards);
	OnRep_Draft();
}

void UDLSkillComponent::Server_PickCard_Implementation(int32 Index)
{
	if (Draft.Stage != EDLDraftStage::ChooseCard || !Draft.Cards.IsValidIndex(Index)) { return; }
	const FDLCardOffer Offer = Draft.Cards[Index];

	const bool bCursedPick = Offer.Table == 2 || Offer.bCursed;
	FDLCardPick& P = Picks.AddDefaulted_GetRef();
	P.Level = Draft.Level;
	// A curse is hero-wide (FDLCardPick::Skill None = General or Cursed): it is not lost with a trainer swap and does not
	// travel with a weapon item.
	P.Skill = bCursedPick ? NAME_None : Draft.TargetSkill;
	P.CardRow = Offer.CardRow;
	P.Quality = Offer.Quality;
	P.bRerolled = Draft.bRerollUsed;
	P.StackIndex = CountStacks(Offer.CardRow); // includes this one
	if (const FDLLearnedSkill* E = bCursedPick ? nullptr : FindLearnedBySkill(Draft.TargetSkill, INDEX_NONE)) { P.WeaponItemId = E->ItemId; }
	const FDLCardPick Copy = P;

	if (Offer.Table == 1 || Offer.Table == 2) { RebuildCardAttributes(); }
	InvalidateParams();
	OnRep_Picks();
	OnCardPicked.Broadcast(Copy, Copy.bRerolled);
	if (bCursedPick) { UDLSocialEvents::ReportStat(GetOwner(), TEXT("CursedCardsPicked"), 1); }   // social stat
	// Quest data: last step of the red upgrade quests is 'Choice UpgradeDraft_<Theme>' (Q_R29_Wolf, Q_R_Endless 'Random').
	if (DraftKind == EDraftKind::UltimateUpgrade) { ReportQuestChoice(TEXT("UpgradeDraft_") + DraftTheme.ToString()); }
	FinishDraft();
}

void UDLSkillComponent::FinishDraft()
{
	if (DraftKind == EDraftKind::Level || DraftKind == EDraftKind::Free)
	{
		if (PendingRewards.Num() > 0) { PendingRewards.RemoveAt(0); }
		OnRep_Pending();
	}
	GetWorld()->GetTimerManager().ClearTimer(DraftAutoPickTimer);
	Draft = FDLDraftState();
	// Only a finished level/free draft was the parked one: a quest/NPC draft that opened in between keeps the parked
	// level draft (its offers and a reroll crystal already spent on it).
	if (DraftKind == EDraftKind::Level || DraftKind == EDraftKind::Free) { ParkedDraft = FDLDraftState(); }
	DraftOfferCache.Reset();
	DraftKind = EDraftKind::None;
	DraftTheme = NAME_None;
	DraftSwapInput = INDEX_NONE;
	SetDrafting(false);
	OnDraftWindowClosed(); // in combat: starts the re-open cooldown (owner decision 5)
	OnRep_Draft();
	// Quest/NPC drafts that waited open next (not in combat during the re-open cooldown: they stay queued);
	// level rewards stay stored until the player opens them.
	if (QueuedDrafts.Num() > 0) { ProcessNextReward(); }
}

// ============================================================================ kills (ResetOnKill, StatusSpread)
void UDLSkillComponent::OnKillEvent(const FGameplayEventData* Payload)
{
	if (!Payload) { return; }
	CurseOnKill(Payload); // Endless Hunger, Frenzy, Jinx: every kill, also weapon attacks
	const FName Skill = UDLSkillCombat::SkillFromTags(Payload->InstigatorTags);
	if (Skill.IsNone()) { return; }
	if (GetOwner()->HasAuthority()) { FDLSupportGemRuntime::OnSkillKill(GetASC(), Skill, Payload); } // R5 gems: Avalanche, Phoenix
	const FDLSkillParams P = GetResolvedParams(Skill);

	const float ResetPct = P.GetExtra(EDLSkillStat::ResetOnKill);
	if (ResetPct > 0.f && FMath::FRand() * 100.f < ResetPct) { ResetCooldown(Skill); }

	const int32 Spread = FMath::FloorToInt(P.GetExtra(EDLSkillStat::StatusSpread));
	const AActor* Victim = Payload->Target.Get();
	UAbilitySystemComponent* ASC = GetASC();
	if (Spread > 0 && Victim && ASC && P.Statuses.Num() > 0)
	{
		FDLSkillHitContext Ctx;
		Ctx.SourceASC = ASC;
		Ctx.SourceAvatar = ASC->GetAvatarActor();
		Ctx.Params = P;
		Ctx.bPrimary = false;
		Ctx.Origin = Victim->GetActorLocation();
		TArray<AActor*> Near;
		UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), Ctx.Origin, 600.f, Near);
		Near.Remove(const_cast<AActor*>(Victim));
		for (int32 i = 0; i < Near.Num() && i < Spread; ++i)
		{
			for (const TPair<FName, float>& S : P.Statuses) { UDLSkillCombat::ApplyStatus(Ctx, Near[i], S.Key, 100.f); }
		}
	}
}

// ============================================================================ input (owning client)
void UDLSkillComponent::InputPressed(int32 InputID)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return; }
	// A press during a lock is simply ignored: the ability's ActivationBlockedTags refuse it, nothing is queued.
	// Paired ultimate (paired-ultimate pack): with an eligible partner, F sends the consent invite instead of casting.
	// F again while waiting cancels the invite and falls through to the normal ultimate.
	if (InputID == UltimateInput)
	{
		if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(GetOwner()); Paired && Paired->TryPairedUltimateInput()) { return; }
	}
	// R5 quests: "ComboInstant" = an Instant skill pressed while an attack montage is already playing (Instant combines with attacks).
	const ACharacter* ComboChar = Cast<ACharacter>(ASC->GetAvatarActor());
	const UAnimInstance* ComboAnim = ComboChar && ComboChar->GetMesh() ? ComboChar->GetMesh()->GetAnimInstance() : nullptr;
	const bool bComboWasAttacking = ComboAnim && ComboAnim->IsAnyMontagePlaying();
	ASC->AbilityLocalInputPressed(InputID);
	if (FindLearned(InputID)) { ReportQuestClientEvent(TEXT("UseSkill"), SkillSlotEventName(InputID)); }
	if (const FDLLearnedSkill* ComboLearned = FindLearned(InputID); bComboWasAttacking && ComboLearned && GetResolvedParams(ComboLearned->Skill).CastType == EDLCastType::Instant)
	{
		ReportQuestClientEvent(TEXT("ComboInstant"), SkillSlotEventName(InputID));
	}
}

void UDLSkillComponent::InputReleased(int32 InputID)
{
	if (UAbilitySystemComponent* ASC = GetASC()) { ASC->AbilityLocalInputReleased(InputID); }
}

void UDLSkillComponent::SetTarget(AActor* NewTarget)
{
	CurrentTarget = NewTarget;
	if (!GetOwner()->HasAuthority()) { Server_SetTarget(NewTarget); }
}

void UDLSkillComponent::Server_SetTarget_Implementation(AActor* NewTarget)
{
	// Every reader of CurrentTarget wants a living hostile (Debuff, homing, follow areas): never trust the client's pick.
	const APlayerState* PS = GetPlayerState();
	const APawn* Me = PS ? PS->GetPawn() : nullptr;
	CurrentTarget = (NewTarget && Me && UDLSkillCombat::IsHostile(Me, NewTarget) && UDLSkillCombat::IsAlive(NewTarget)) ? NewTarget : nullptr;
}
void UDLSkillComponent::Server_SetPairedOptIn_Implementation(bool bOptIn) { bPairedOptIn = bOptIn; bPairedOptInFromPlayer = true; }

APawn* UDLSkillComponent::FindPairedPartner() const
{
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const APlayerState* MyPS = GetPlayerState();
	const APawn* Me = MyPS ? MyPS->GetPawn() : nullptr;
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!Me || !GS || (S->bRequireBothOptIn && !bPairedOptIn)) { return nullptr; }

	APawn* Best = nullptr;
	float BestD = FMath::Square(S->PairedRangeCm);
	for (APlayerState* PS : GS->PlayerArray)
	{
		APawn* Other = PS && PS != MyPS ? PS->GetPawn() : nullptr;
		if (!Other || !UDLSkillCombat::IsAlive(Other) || UDLSkillCombat::IsHostile(Me, Other)) { continue; }
		const UDLSkillComponent* OS = PS->FindComponentByClass<UDLSkillComponent>();
		if (!OS || (S->bRequireBothOptIn && !OS->bPairedOptIn)) { continue; }
		const float D = FVector::DistSquared(Me->GetActorLocation(), Other->GetActorLocation());
		if (D < BestD) { BestD = D; Best = Other; }
	}
	return Best;
}

bool UDLSkillComponent::TryPairedUltimate()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || UltimateCharge < 1.f || !FindPairedPartner()) { return false; }
	// Find the spec on this side (the handle member is server-only; spec handles replicate with the spec).
	const FGameplayTag PairedTag = UDLSkillCombat::SkillTag(UDLAbilitySettings::Get()->PairedUltimateSkill);
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.GetDynamicSpecSourceTags().HasTagExact(PairedTag))
		{
			return ASC->TryActivateAbility(Spec.Handle);
		}
	}
	return false;
}

// ============================================================================ quest hooks
void UDLSkillComponent::ReportQuestChoice(const FString& Target)
{
#if DL_WITH_QUESTS
	if (APlayerState* PS = GetPlayerState()) { UDLQuestEvents::ReportEvent(PS, TEXT("Choice"), FName(*Target)); }
#endif
}

void UDLSkillComponent::ReportQuestClientEvent(FName Type, FName Target)
{
#if DL_WITH_QUESTS
	APlayerState* PS = GetPlayerState();
	if (!PS) { return; }
	if (GetOwner()->HasAuthority()) { UDLQuestEvents::ReportEvent(PS, Type, Target); }
	else if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS)) { Q->ReportClientEvent(Type, Target); }
#endif
}

// ============================================================================ replication notifies
void UDLSkillComponent::OnLearnedReplicated() { BindToASC(); InvalidateParams(); }
void UDLSkillComponent::OnRep_Picks() { BindToASC(); InvalidateParams(); }
void UDLSkillComponent::OnRep_Draft() { OnDraftChanged.Broadcast(); UpdateDraftQueueInfo(); }
void UDLSkillComponent::OnRep_Pending() { OnPendingRewardsChanged.Broadcast(PendingRewards.Num()); UpdateDraftQueueInfo(); }
void UDLSkillComponent::OnRep_DraftQueue() { OnDraftQueueChanged.Broadcast(QueuedDraftCount); }
