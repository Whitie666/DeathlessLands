#include "RedUltimates/DLRedUltimateRuntime.h"
#include "RedUltimates/DLRedUltimateComponent.h"
#include "RedUltimates/DLRedUltimateSettings.h"
#include "RedUltimates/DLRedUltimateTags.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "Data/DLDataRows.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootTypes.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestSystemTypes.h"
#include "EngineUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLRedUlt, Log, All);

namespace DLRedUltPrivate
{
	struct FBossInfo { FName ThemeKey; int32 Tier = 24; FString Name; FString Theme; };

	TMap<FName, FDLRedUltEffectRow>& BuiltIn()
	{
		static TMap<FName, FDLRedUltEffectRow> Map;
		if (Map.Num() == 0)
		{
#define DL_RED_ULT_ROW(N, E, S, A, B, C, D, R) { FDLRedUltEffectRow Row; Row.Effect = EDLRedUltEffect::E; Row.Status = S; Row.V1 = A; Row.V2 = B; Row.V3 = C; Row.DurationSec = D; Row.RadiusM = R; Map.Add(FName(N), Row); }
#define DL_RED_BOSS(B, K, T, N, TH)
#include "DLRedUltimateDefaults.inl"
#undef DL_RED_BOSS
#undef DL_RED_ULT_ROW
		}
		return Map;
	}

	TMap<FName, FBossInfo>& Bosses()
	{
		static TMap<FName, FBossInfo> Map;
		if (Map.Num() == 0)
		{
#define DL_RED_ULT_ROW(N, E, S, A, B, C, D, R)
#define DL_RED_BOSS(B, K, T, N, TH) { FBossInfo I; I.ThemeKey = FName(K); I.Tier = T; I.Name = N; I.Theme = TH; Map.Add(FName(B), I); }
#include "DLRedUltimateDefaults.inl"
#undef DL_RED_BOSS
#undef DL_RED_ULT_ROW
			// Optional tables win over the built-in copy (names edited in the editor).
			const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
			if (const UDataTable* Up = S->RedUltimateUpgradesTable.LoadSynchronous())
			{
				Up->ForeachRow<FDLRedUltimateUpgradesRow>(TEXT("DLRedUlt"), [](const FName& Key, const FDLRedUltimateUpgradesRow& R)
				{
					FBossInfo& I = Map.FindOrAdd(FName(*R.Boss));
					I.ThemeKey = FDLRedUltRuntime::ThemeKeyOf(Key);
					I.Tier = R.TierLevel;
					if (!R.BossName.IsEmpty()) { I.Name = R.BossName; }
					if (!R.Theme.IsEmpty()) { I.Theme = R.Theme; }
				});
			}
			if (const UDataTable* Ul = S->RedUltimatesTable.LoadSynchronous())
			{
				Ul->ForeachRow<FDLRedUltimatesRow>(TEXT("DLRedUlt"), [](const FName& Key, const FDLRedUltimatesRow& R)
				{
					FBossInfo& I = Map.FindOrAdd(FName(*R.Boss));
					I.ThemeKey = FDLRedUltRuntime::ThemeKeyOf(Key);
					I.Tier = 24;
				});
			}
		}
		return Map;
	}

	/** Effect rows the hero owns for Skill, from the picks (works on the server, the owning client and in UI previews). */
	void RowsFor(FName Skill, const TArray<FDLCardPick>& Picks, TArray<const FDLRedUltEffectRow*>& Out, TArray<FName>* OutNames = nullptr)
	{
		if (const FDLRedUltEffectRow* Sig = FDLRedUltRuntime::FindEffect(Skill)) { Out.Add(Sig); if (OutNames) { OutNames->Add(Skill); } }
		for (const FDLCardPick& Pick : Picks)
		{
			if (Pick.Skill != Skill || !Pick.CardRow.ToString().StartsWith(TEXT("UPG_"))) { continue; }
			if (const FDLRedUltEffectRow* R = FDLRedUltRuntime::FindEffect(Pick.CardRow))
			{
				Out.Add(R);
				if (OutNames) { OutNames->Add(Pick.CardRow); }
			}
		}
	}

	FName ElementOf(const FGameplayEffectSpec& Spec)
	{
		static const FName Elements[] = { TEXT("fire"), TEXT("frost"), TEXT("storm"), TEXT("poison"), TEXT("blood"), TEXT("shadow"),
			TEXT("holy"), TEXT("nature"), TEXT("earth"), TEXT("water"), TEXT("sand"), TEXT("arcane"), TEXT("love"), TEXT("guard") };
		const FGameplayTagContainer& Tags = Spec.GetDynamicAssetTags();
		for (const FName& E : Elements) { if (Tags.HasTag(DLAbilityTags::ElementTag(E))) { return E; } }
		return TEXT("phys");
	}

	int32 GReentry = 0;
	struct FReentryGuard { FReentryGuard() { ++GReentry; } ~FReentryGuard() { --GReentry; } };
}

// ================================================================================================ data

bool FDLRedUltRuntime::IsRedUltimate(FName Skill)
{
	return !Skill.IsNone() && Skill.ToString().StartsWith(TEXT("ULT_"));
}

FName FDLRedUltRuntime::ThemeKeyOf(FName Row)
{
	TArray<FString> Parts;
	Row.ToString().ParseIntoArray(Parts, TEXT("_"));
	return Parts.Num() >= 2 ? FName(*Parts[1]) : NAME_None;
}

const FDLRedUltEffectRow* FDLRedUltRuntime::FindEffect(FName Row)
{
	if (Row.IsNone()) { return nullptr; }
	static TWeakObjectPtr<const UDataTable> Table;
	static bool bTried = false;
	if (!bTried && IsInGameThread())
	{
		bTried = true;
		Table = UDLRedUltimateSettings::Get()->EffectsTable.LoadSynchronous();
		if (Table.IsValid() && Table->GetRowStruct() != FDLRedUltEffectRow::StaticStruct())
		{
			UE_LOG(LogDLRedUlt, Error, TEXT("EffectsTable %s does not use FDLRedUltEffectRow: built-in rows only"), *Table->GetName());
			Table.Reset();
		}
	}
	if (Table.IsValid())
	{
		if (const FDLRedUltEffectRow* R = Table->FindRow<FDLRedUltEffectRow>(Row, TEXT("DLRedUlt"), false)) { return R; }
	}
	return DLRedUltPrivate::BuiltIn().Find(Row);
}

void FDLRedUltRuntime::GetBuiltInRowNames(TArray<FName>& Out)
{
	DLRedUltPrivate::BuiltIn().GetKeys(Out);
}

bool FDLRedUltRuntime::IsRedBoss(FName EnemyId, FName* OutThemeKey, int32* OutTier)
{
	const DLRedUltPrivate::FBossInfo* I = EnemyId.IsNone() ? nullptr : DLRedUltPrivate::Bosses().Find(EnemyId);
	if (!I) { return false; }
	if (OutThemeKey) { *OutThemeKey = I->ThemeKey; }
	if (OutTier) { *OutTier = I->Tier; }
	return true;
}

FText FDLRedUltRuntime::GetBossName(FName BossId)
{
	if (const FText* N = UDLRedUltimateSettings::Get()->BossNames.Find(BossId)) { return *N; }
	if (const DLRedUltPrivate::FBossInfo* I = DLRedUltPrivate::Bosses().Find(BossId); I && !I->Name.IsEmpty()) { return FText::FromString(I->Name); }
	FString S = BossId.ToString();
	S.RemoveFromStart(TEXT("Boss_"));
	return FText::FromString(S);
}

FName FDLRedUltRuntime::GetBossForTheme(FName ThemeKey)
{
	for (const TPair<FName, DLRedUltPrivate::FBossInfo>& P : DLRedUltPrivate::Bosses())
	{
		if (P.Value.ThemeKey == ThemeKey) { return P.Key; }
	}
	return NAME_None;
}

// ================================================================================================ params

void FDLRedUltRuntime::AdjustParams(FName Skill, const TArray<FDLCardPick>& Picks, const UAbilitySystemComponent* ASC, FDLSkillParams& P)
{
	if (!IsRedUltimate(Skill)) { return; }
	TArray<const FDLRedUltEffectRow*> Rows;
	DLRedUltPrivate::RowsFor(Skill, Picks, Rows);
	for (const FDLRedUltEffectRow* R : Rows)
	{
		switch (R->Effect)
		{
		case EDLRedUltEffect::Sig_Undertow:
			P.RadiusCm = FMath::Max(P.RadiusCm, R->V1 * 100.f);
			for (const TCHAR* St : { TEXT("Root") }) { P.Statuses.FindOrAdd(FName(St)) = R->V2; }
			P.Extra.FindOrAdd(EDLSkillStat::StatusDuration) += 0.f; // duration: Root row default is 2 s
			break;
		case EDLRedUltEffect::Sig_Typhoon:
			P.bMobileWhileCasting = true;
			break;
		case EDLRedUltEffect::Sig_SummonCount:
		{
			const float Base = float(FMath::Max(1, P.ProjectileCount));
			P.Extra.FindOrAdd(EDLSkillStat::SummonCount) = FMath::Max(P.GetExtra(EDLSkillStat::SummonCount), R->V1 - Base);
			if (R->V2 > 0.f) { P.DurationSec = R->V2; }
			break;
		}
		case EDLRedUltEffect::Param_AlwaysCrit: P.Extra.FindOrAdd(EDLSkillStat::CritChance) += 1000.f; break;
		case EDLRedUltEffect::Param_CastTimeMult: P.CastTimeSec *= FMath::Max(0.f, R->V1); break;
		case EDLRedUltEffect::Param_RangeMult: P.RangeCm *= FMath::Max(0.1f, R->V1); break;
		case EDLRedUltEffect::Param_AreaMult:
		case EDLRedUltEffect::Param_AreaPerSecond:
		{
			const float Mult = R->Effect == EDLRedUltEffect::Param_AreaMult ? FMath::Max(0.1f, R->V1)
				: 1.f + FMath::Min(R->V2, R->V1 * (P.ChannelSec + P.DurationSec));
			P.RadiusCm *= Mult;
			if (P.Kind == EDLSkillKind::MeleeArc || P.Kind == EDLSkillKind::MeleeStrike) { P.RangeCm *= Mult; }
			P.VisualScale *= Mult;
			if (R->Effect == EDLRedUltEffect::Param_AreaMult && R->V2 > 0.f && !FMath::IsNearlyEqual(R->V2, 1.f))
			{
				P.WeaponDamagePct *= R->V2;
				P.FlatDamage *= R->V2;
			}
			break;
		}
		case EDLRedUltEffect::Param_DurationMult: P.DurationSec *= R->V1; P.ChannelSec *= R->V1; break;
		case EDLRedUltEffect::Param_PierceAll: P.Pierce += FMath::RoundToInt(R->V1); break;
		case EDLRedUltEffect::Param_AddLifesteal: P.Extra.FindOrAdd(EDLSkillStat::Lifesteal) += R->V1; break;
		case EDLRedUltEffect::After_Volley:
			if (P.ProjectileCount > 0) { P.ProjectileCount += FMath::RoundToInt(R->V1); }
			break;
		case EDLRedUltEffect::Hit_StatusExact:
		{
			// The generic path adds the card's AddStatus at 35%; this pack applies it exactly on each hit instead.
			TArray<FName> Sts;
			SplitStatuses(R->Status, Sts);
			for (const FName& St : Sts) { P.Statuses.Remove(St); }
			break;
		}
		default: break;
		}
	}
}

// ================================================================================================ hooks

void FDLRedUltRuntime::OnSkillCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, const FVector& AimDir)
{
	if (!IsRedUltimate(Ctx.Params.Skill) || !Ctx.SourceAvatar.IsValid() || !Ctx.SourceAvatar->HasAuthority()) { return; }
	if (UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(Ctx.SourceAvatar.Get()))
	{
		C->HandleUltimateCast(Ctx, Target, AimPoint, AimDir);
	}
}

float FDLRedUltRuntime::HitBonusPct(const FDLSkillHitContext& Ctx, AActor* Target)
{
	if (!IsRedUltimate(Ctx.Params.Skill) || !Ctx.SourceAvatar.IsValid()) { return 0.f; }
	UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(Ctx.SourceAvatar.Get());
	return C ? C->GetHitBonusPct(Ctx, Target) : 0.f;
}

void FDLRedUltRuntime::DecorateDamageSpec(const FDLSkillHitContext& Ctx, AActor* Target, FGameplayEffectSpecHandle& Spec)
{
	if (!Spec.IsValid() || !IsRedUltimate(Ctx.Params.Skill)) { return; }
	if (!Ctx.bPrimary) { Spec.Data->AddDynamicAssetTag(DLRedUltTags::Damage_RedUlt_Echo); }
	if (const UDLRedUltimateComponent* C = Ctx.SourceAvatar.IsValid() ? UDLRedUltimateComponent::FindFor(Ctx.SourceAvatar.Get()) : nullptr)
	{
		const float Pen = C->GetArmorPenPct();
		if (Pen > 0.f) { Spec.Data->SetSetByCallerMagnitude(FName(TEXT("RedUlt.ArmorPen")), Pen); }
	}
}

void FDLRedUltRuntime::OnSkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& HitLocation)
{
	if (!Ctx.bPrimary || !Ctx.SourceAvatar.IsValid() || !Ctx.SourceAvatar->HasAuthority() || DLRedUltPrivate::GReentry > 0) { return; }
	UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(Ctx.SourceAvatar.Get());
	if (!C) { return; }
	DLRedUltPrivate::FReentryGuard Guard;
	C->HandleAnySkillHit(Ctx, Target, HitLocation);
	if (IsRedUltimate(Ctx.Params.Skill)) { C->HandleUltimateHit(Ctx, Target, HitLocation); }
}

void FDLRedUltRuntime::PreExecute(FGameplayEffectModCallbackData& Data)
{
	const bool bDamage = Data.EvaluatedData.Attribute == UDLAttributeSet::GetIncomingDamageAttribute();
	const bool bHeal = Data.EvaluatedData.Attribute == UDLAttributeSet::GetIncomingHealAttribute();
	if ((!bDamage && !bHeal) || Data.EvaluatedData.Magnitude <= 0.f) { return; }
	AActor* Victim = Data.Target.GetAvatarActor();
	UDLRedUltimateWorldSubsystem* Sub = Victim ? UDLRedUltimateWorldSubsystem::Get(Victim) : nullptr;
	if (!Victim || !Victim->HasAuthority() || !Sub || Sub->GetAll().Num() == 0) { return; }

	if (bHeal)
	{
		for (const TWeakObjectPtr<UDLRedUltimateComponent>& W : Sub->GetAll())
		{
			if (W.IsValid() && W->BlocksHeal(Victim)) { Data.EvaluatedData.Magnitude = 0.f; return; }
		}
		return;
	}

	const FGameplayEffectSpec& Spec = Data.EffectSpec;
	AActor* Attacker = Spec.GetContext().GetOriginalInstigator();
	if (const UAbilitySystemComponent* SrcASC = Spec.GetContext().GetOriginalInstigatorAbilitySystemComponent())
	{
		if (SrcASC->GetAvatarActor()) { Attacker = SrcASC->GetAvatarActor(); }
	}
	const float Damage = Data.EvaluatedData.Magnitude;
	float Mult = 1.f;

	UDLRedUltimateComponent* VictimComp = UDLRedUltimateComponent::FindFor(Victim);
	if (VictimComp) { Mult *= VictimComp->ModifyIncomingSelf(Attacker, Damage, Spec); }
	for (const TWeakObjectPtr<UDLRedUltimateComponent>& W : Sub->GetAll())
	{
		UDLRedUltimateComponent* C = W.Get();
		if (!C || C == VictimComp) { continue; }
		const AActor* CasterAvatar = C->GetOwner() ? UDLSkillCombat::GetASC(C->GetOwner()) ? UDLSkillCombat::GetASC(C->GetOwner())->GetAvatarActor() : nullptr : nullptr;
		const bool bVictimIsEnemyOfCaster = CasterAvatar && UDLSkillCombat::IsHostile(CasterAvatar, Victim);
		if (bVictimIsEnemyOfCaster)
		{
			if (C->HasEnemyMarks()) { Mult *= C->ModifyIncomingEnemy(Victim, Attacker, Damage * Mult, Spec); }
		}
		else if (C->HasAllyAuras())
		{
			Mult *= C->ModifyIncomingAlly(Victim);
		}
	}
	if (UDLRedUltimateComponent* AttackerComp = Attacker ? UDLRedUltimateComponent::FindFor(Attacker) : nullptr)
	{
		AttackerComp->NoteOutgoing(Victim, Damage * Mult, Spec);
	}
	Data.EvaluatedData.Magnitude = FMath::Max(0.f, Damage * Mult);
}

bool FDLRedUltRuntime::TryCheatDeath(AActor* Avatar, AActor* Instigator, UDLAttributeSet& Set)
{
	if (!Avatar || !Avatar->HasAuthority()) { return false; }
	if (UDLRedUltimateComponent* Own = UDLRedUltimateComponent::FindFor(Avatar))
	{
		if (Own->TrySaveSelf(Avatar, Set)) { return true; }
	}
	if (UDLRedUltimateWorldSubsystem* Sub = UDLRedUltimateWorldSubsystem::Get(Avatar))
	{
		for (const TWeakObjectPtr<UDLRedUltimateComponent>& W : Sub->GetAll())
		{
			if (W.IsValid() && W->TrySaveAlly(Avatar, Set)) { return true; }
		}
	}
	return false;
}

void FDLRedUltRuntime::OnDodge(UAbilitySystemComponent* ASC)
{
	AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	if (!Avatar || !Avatar->HasAuthority()) { return; }
	if (UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(Avatar)) { C->HandleDodge(); }
}

// ================================================================================================ helpers

void FDLRedUltRuntime::SplitStatuses(const FString& Status, TArray<FName>& Out)
{
	TArray<FString> Parts;
	Status.ParseIntoArray(Parts, TEXT("|"));
	for (FString& S : Parts) { S.TrimStartAndEndInline(); if (!S.IsEmpty()) { Out.Add(FName(*S)); } }
}

void FDLRedUltRuntime::HitWithFrac(const FDLSkillHitContext& Base, AActor* Target, const FVector& Location, float Frac,
	const FString& Status, float StatusChance, bool bForceCrit)
{
	if (!Target || Frac <= 0.f) { return; }
	FDLSkillHitContext C = Base;
	C.bPrimary = false;
	C.DamageMult = Base.DamageMult * Frac;
	C.TickIndex = 0;
	C.Params.Statuses.Empty();
	C.Params.Extra.Remove(EDLSkillStat::ExtraHits);
	if (bForceCrit) { C.Params.Extra.FindOrAdd(EDLSkillStat::CritChance) += 1000.f; }
	if (C.SourceAvatar.IsValid()) { C.Origin = C.SourceAvatar->GetActorLocation(); }
	TArray<FName> Sts;
	SplitStatuses(Status, Sts);
	for (const FName& St : Sts) { C.Params.Statuses.Add(St, StatusChance > 0.f ? StatusChance : 100.f); }
	DLRedUltPrivate::FReentryGuard Guard;
	UDLSkillCombat::ApplySkillHit(C, Target, Location);
}

int32 FDLRedUltRuntime::HitArea(const FDLSkillHitContext& Base, const FVector& Center, float RadiusCm, float Frac, const FString& Status,
	float StatusChance, const FVector& Forward, float ConeDeg, bool bAreaCue, TSet<TWeakObjectPtr<AActor>>* Exclude)
{
	AActor* Avatar = Base.SourceAvatar.Get();
	if (!Avatar || RadiusCm <= 0.f) { return 0; }
	TArray<AActor*> Targets;
	UDLSkillCombat::GatherTargets(Avatar, Avatar, Center, RadiusCm, Targets, Forward, ConeDeg);
	int32 N = 0;
	for (AActor* T : Targets)
	{
		if (Exclude)
		{
			if (Exclude->Contains(T)) { continue; }
			Exclude->Add(T);
		}
		HitWithFrac(Base, T, T->GetActorLocation(), Frac, Status, StatusChance);
		++N;
	}
	if (bAreaCue)
	{
		FDLSkillParams P = Base.Params;
		UDLSkillCombat::ExecuteCue(Base.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, P, Center, FVector::UpVector, nullptr,
			FMath::Clamp(RadiusCm / 400.f, 0.4f, 4.f));
	}
	return N;
}

void FDLRedUltRuntime::ApplyStatusExact(const FDLSkillHitContext& Base, AActor* Target, FName Status, float MagnitudeOrMult, float Duration, float ChancePct)
{
	const UDLSkillDataSubsystem* Data = Target ? UDLSkillDataSubsystem::Get(Target) : nullptr;
	const FDLStatusEffectRow* Row = Data ? Data->GetStatus(Status) : nullptr;
	if (!Row) { return; }
	FDLSkillHitContext C = Base;
	C.Params.Extra.Remove(EDLSkillStat::StatusDuration);
	C.Params.Extra.Remove(EDLSkillStat::StatusPotency);
	if (Duration > 0.f && Row->BaseDurationSec > 0.f) { C.Params.Extra.Add(EDLSkillStat::StatusDuration, (Duration / Row->BaseDurationSec - 1.f) * 100.f); }
	if (MagnitudeOrMult > 0.f && Row->BaseMagnitude > 0.f)
	{
		const float Mult = MagnitudeOrMult <= 5.f ? MagnitudeOrMult : MagnitudeOrMult / Row->BaseMagnitude;
		C.Params.Extra.Add(EDLSkillStat::StatusPotency, (Mult - 1.f) * 100.f);
	}
	if (Status == TEXT("Knockback") || Status == TEXT("Knockup") || Status == TEXT("Pull"))
	{
		// Displacement scales with the Knockback stat, not potency.
		if (MagnitudeOrMult > 0.f && MagnitudeOrMult <= 5.f) { C.Params.Extra.Add(EDLSkillStat::Knockback, (MagnitudeOrMult - 1.f) * 100.f); }
	}
	UDLSkillCombat::ApplyStatus(C, Target, Status, ChancePct <= 0.f ? 100.f : ChancePct);
}

void FDLRedUltRuntime::DealFlat(UAbilitySystemComponent* Source, AActor* Target, float Amount, FName Element)
{
	UAbilitySystemComponent* TargetASC = UDLSkillCombat::GetASC(Target);
	if (!Source || !TargetASC || Amount <= 0.f || !UDLSkillCombat::IsAlive(Target)) { return; }
	TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->DamageEffect.LoadSynchronous();
	if (!GE) { return; }
	FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(GE, 1.f, Source->MakeEffectContext());
	if (!Spec.IsValid()) { return; }
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_WeaponPct, 0.f);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Flat, Amount);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Bonus, 0.f);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritChance, 0.f);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritDamage, 0.f);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Lifesteal, 0.f);
	Spec.Data->AddDynamicAssetTag(DLAbilityTags::Damage_DoT);          // no attacker scaling, no crit (the amount is final)
	Spec.Data->AddDynamicAssetTag(DLAbilityTags::ElementTag(Element.IsNone() ? FName(TEXT("phys")) : Element));
	Spec.Data->AddDynamicAssetTag(DLRedUltTags::Damage_RedUlt_Echo);   // never reflected, split or echoed again
	DLRedUltPrivate::FReentryGuard Guard;
	Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
}

bool FDLRedUltRuntime::IsBoss(const AActor* Actor)
{
	if (!Actor) { return false; }
	if (const UDLEnemyBrainComponent* B = Actor->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		if (B->GetRank() == EDLEnemyRank::Boss) { return true; }
	}
	static const FGameplayTag BossTag = FGameplayTag::RequestGameplayTag(TEXT("Enemy.Boss"), false);
	const UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(Actor);
	return ASC && BossTag.IsValid() && ASC->HasMatchingGameplayTag(BossTag);
}

bool FDLRedUltRuntime::IsEliteNotBoss(const AActor* Actor)
{
	if (!Actor || IsBoss(Actor)) { return false; }
	if (const UDLEnemyBrainComponent* B = Actor->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		if (B->GetRank() == EDLEnemyRank::Elite || B->GetRank() == EDLEnemyRank::Named) { return true; }
	}
	return UDLSkillCombat::IsEliteOrBoss(Actor);
}

bool FDLRedUltRuntime::IsBreachOrScar(const AActor* Actor)
{
	if (!Actor) { return false; }
	if (Actor->Tags.Contains(FName(TEXT("BreachMob"))) || Actor->Tags.Contains(FName(TEXT("BreachWarden")))) { return true; }
	if (const UDLEnemyBrainComponent* B = Actor->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		return B->GetSpawnInit().RegionId == FName(TEXT("R_Scar"));
	}
	return false;
}

float FDLRedUltRuntime::HealthFrac(const AActor* Actor)
{
	const UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(Actor);
	const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	return Set ? Set->GetHealth() / FMath::Max(1.f, Set->GetLife()) : 1.f;
}

// ================================================================================================ red boss kill

FDLRedBossKillScope::FDLRedBossKillScope(APlayerState* InKiller, const FDLQuestKillInfo& Kill)
{
	if (!InKiller || !InKiller->HasAuthority()) { return; }
	FName Theme; int32 Tier = 24;
	FName Id = Kill.EnemyId;
	if (!FDLRedUltRuntime::IsRedBoss(Id, &Theme, &Tier))
	{
		Id = Kill.NamedId;
		if (!FDLRedUltRuntime::IsRedBoss(Id, &Theme, &Tier)) { return; }
	}
	bActive = true;
	Killer = InKiller;
	BossId = Id;
	ThemeKey = Theme;
	Location = Kill.Location.IsNearlyZero() && InKiller->GetPawn() ? InKiller->GetPawn()->GetActorLocation() : Kill.Location;
	Level = Kill.Level;
	BossName = FDLRedUltRuntime::GetBossName(Id);

	const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
	UWorld* World = InKiller->GetWorld();
	TSet<APlayerState*> Seen;
	if (UDLLootDistributionSubsystem* LD = World ? World->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr)
	{
		for (APlayerState* PS : LD->GetLootGroup(InKiller, Location)) { if (PS && !Seen.Contains(PS)) { Seen.Add(PS); Group.Add(PS); } }
	}
	if (World)
	{
		const float R2 = FMath::Square(S->BonusRadiusM * 100.f);
		for (TActorIterator<APlayerState> It(World); It; ++It)
		{
			APlayerState* PS = *It;
			const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
			if (!Pawn || Seen.Contains(PS) || FVector::DistSquared(Pawn->GetActorLocation(), Location) > R2) { continue; }
			Seen.Add(PS);
			Group.Add(PS);
		}
	}
	if (!Seen.Contains(InKiller)) { Group.Add(InKiller); }
	// Holders: a current DefeatBoss step on this boss BEFORE the fan-out moves it on.
	for (const TWeakObjectPtr<APlayerState>& W : Group)
	{
		const UDLQuestComponent* Q = W.IsValid() ? UDLQuestComponent::FindFor(W.Get()) : nullptr;
		if (!Q) { continue; }
		TArray<FName> Targets, Quests;
		Q->GetActiveKillTargets(Targets, Quests);
		if (Targets.Contains(BossId)) { Holders.Add(W); }
	}
	UE_LOG(LogDLRedUlt, Log, TEXT("Red boss %s (%s, tier %d) down: %d heroes in range, %d omen holders"), *BossId.ToString(), *ThemeKey.ToString(), Tier, Group.Num(), Holders.Num());
}

FDLRedBossKillScope::~FDLRedBossKillScope()
{
	if (!bActive) { return; }
	const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
	APlayerState* KillerPS = Killer.Get();
	UWorld* World = KillerPS ? KillerPS->GetWorld() : nullptr;
	if (!World) { return; }
	UDLLootSubsystem* Roller = World->GetSubsystem<UDLLootSubsystem>();
	UDLLootDistributionSubsystem* LD = World->GetSubsystem<UDLLootDistributionSubsystem>();

	for (const TWeakObjectPtr<APlayerState>& W : Group)
	{
		APlayerState* PS = W.Get();
		if (!PS) { continue; }
		const bool bHolder = Holders.Contains(W);
		// Holders outside the killer's party still get their DefeatBoss step (only DefeatBoss objectives match this event).
		if (bHolder && S->bCreditHoldersInRange)
		{
			if (const UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS))
			{
				TArray<FName> Targets, Quests;
				Q->GetActiveKillTargets(Targets, Quests);
				if (Targets.Contains(BossId)) { UDLQuestEvents::ReportEvent(PS, TEXT("DefeatBoss"), BossId); }
			}
		}
		// Personal red bonus for everyone who fought it ("friends with a different red can join you for loot").
		if (Roller && LD && !S->BonusLootSource.IsNone())
		{
			FDLLootContext Ctx;
			Ctx.LootSource = S->BonusLootSource;
			Ctx.Level = Level;
			Ctx.NearbyPlayers = 1;
			if (const UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(PS))
			{
				if (const UDLAttributeSet* A = ASC->GetSet<UDLAttributeSet>()) { Ctx.MagicFind = A->GetMagicFind() / 100.f; }
			}
			FDLLootResult Result = Roller->RollLoot(Ctx);
			Result.bPersonal = true;
			LD->DistributeResult(PS, Location, Result, BossName);
		}
		if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PS))
		{
			if (!S->BonusMaterial.IsNone() && S->BonusMaterialCount > 0) { Inv->AddOrDrop(FDLInventoryEntry::MakeStack(S->BonusMaterial, S->BonusMaterialCount)); }
		}
		if (S->BonusRerollCrystals > 0)
		{
			if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PS)) { Skills->AddRerollCrystals(S->BonusRerollCrystals); }
		}
		if (UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(PS))
		{
			const FText Msg = bHolder
				? FText::Format(NSLOCTEXT("DLRedUlt", "OmenClaimed", "{0} falls. Your Red Omen is answered: choose its power."), BossName)
				: FText::Format(NSLOCTEXT("DLRedUlt", "OmenNotYours", "{0} falls. Not your omen: you keep the loot."), BossName);
			C->Client_RedToast(Msg, bHolder);
		}
	}
}
