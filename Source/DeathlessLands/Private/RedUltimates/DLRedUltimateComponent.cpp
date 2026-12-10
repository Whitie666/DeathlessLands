#include "RedUltimates/DLRedUltimateComponent.h"
#include "RedUltimates/DLRedUltimateRuntime.h"
#include "RedUltimates/DLRedUltimateSettings.h"
#include "RedUltimates/DLRedUltimateTags.h"
#include "RedUltimates/DLRedUltimateEffect.h"
#include "RedUltimates/DLRedOmenWidget.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLRedUltComp, Log, All);

namespace DLRedUltCompPrivate
{
	FName ElementOfSpec(const FGameplayEffectSpec& Spec)
	{
		static const FName Elements[] = { TEXT("fire"), TEXT("frost"), TEXT("storm"), TEXT("poison"), TEXT("blood"), TEXT("shadow"),
			TEXT("holy"), TEXT("nature"), TEXT("earth"), TEXT("water"), TEXT("sand"), TEXT("arcane"), TEXT("love"), TEXT("guard") };
		const FGameplayTagContainer& Tags = Spec.GetDynamicAssetTags();
		for (const FName& El : Elements) { if (Tags.HasTag(DLAbilityTags::ElementTag(El))) { return El; } }
		return TEXT("phys");
	}

	bool IsEcho(const FGameplayEffectSpec& Spec)
	{
		return Spec.GetDynamicAssetTags().HasTag(DLRedUltTags::Damage_RedUlt_Echo);
	}

	UDLAttributeSet* SetOf(const AActor* Actor)
	{
		UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(Actor);
		return ASC ? const_cast<UDLAttributeSet*>(ASC->GetSet<UDLAttributeSet>()) : nullptr;
	}

	float LifeOf(const AActor* Actor)
	{
		const UDLAttributeSet* S = SetOf(Actor);
		return S ? FMath::Max(1.f, S->GetLife()) : 1.f;
	}

	/** Statuses whose granted tag we look for (spread, cleanse, explode-if). */
	const TArray<FName>& KnownStatuses()
	{
		static TArray<FName> L;
		if (L.Num() == 0)
		{
			for (const TCHAR* S : { TEXT("Burn"), TEXT("Bleed"), TEXT("Poison"), TEXT("Chill"), TEXT("Freeze"), TEXT("Shock"), TEXT("Stun"),
				TEXT("Root"), TEXT("Slow"), TEXT("Knockback"), TEXT("Knockup"), TEXT("Pull"), TEXT("Blind"), TEXT("Weaken"), TEXT("Vulnerable"),
				TEXT("Silence"), TEXT("Stagger"), TEXT("Sunder"), TEXT("Charm"), TEXT("Fear"), TEXT("Taunt") }) { L.Add(FName(S)); }
		}
		return L;
	}

	FGameplayTag StatusTag(const UObject* Ctx, FName Status)
	{
		const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Ctx);
		const FDLStatusEffectRow* Row = Data ? Data->GetStatus(Status) : nullptr;
		const FName TagName = Row && !Row->GrantedTag.IsNone() ? Row->GrantedTag : FName(*(TEXT("Status.") + Status.ToString()));
		return FGameplayTag::RequestGameplayTag(TagName, false);
	}

	bool HasStatus(const AActor* Actor, FName Status)
	{
		const UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(Actor);
		const FGameplayTag T = StatusTag(Actor, Status);
		return ASC && T.IsValid() && ASC->HasMatchingGameplayTag(T);
	}

	bool IsRangedKind(EDLSkillKind K) { return K == EDLSkillKind::Projectile || K == EDLSkillKind::Beam; }
	bool IsPointKind(EDLSkillKind K) { return K == EDLSkillKind::GroundAoE || K == EDLSkillKind::Trap || K == EDLSkillKind::Wall || K == EDLSkillKind::Leap; }

	FName SpecialNameFor(FName Source, EDLRedUltEffect Effect)
	{
		const FString S = Source.ToString();
		switch (Effect)
		{
		case EDLRedUltEffect::After_PulseAllies:
			if (S.StartsWith(TEXT("UPG_Wolf"))) { return TEXT("Wolves"); }
			if (S.StartsWith(TEXT("UPG_Star"))) { return TEXT("Stars"); }
			return TEXT("Mercenary");
		case EDLRedUltEffect::After_Turret: return TEXT("Turret");
		case EDLRedUltEffect::After_RepairKit: return TEXT("RepairKit");
		case EDLRedUltEffect::Kill_RaiseThrall: return TEXT("Thrall");
		case EDLRedUltEffect::Hit_Decoy: return TEXT("Decoy");
		default: return NAME_None;
		}
	}
}


// ================================================================================================ world subsystem

UDLRedUltimateWorldSubsystem* UDLRedUltimateWorldSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UDLRedUltimateWorldSubsystem>() : nullptr;
}

// ================================================================================================ basics

UDLRedUltimateComponent::UDLRedUltimateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLRedUltimateComponent* UDLRedUltimateComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLRedUltimateComponent* C = Actor->FindComponentByClass<UDLRedUltimateComponent>()) { return C; }
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) { PS = Pawn->GetPlayerState(); }
		else if (const AController* C = Cast<AController>(Actor)) { PS = C->PlayerState; }
		else if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner())) { PS = OwnerPawn->GetPlayerState(); }
	}
	return PS ? PS->FindComponentByClass<UDLRedUltimateComponent>() : nullptr;
}

void UDLRedUltimateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLRedUltimateComponent, Windows, COND_OwnerOnly);
}

void UDLRedUltimateComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UDLRedUltimateWorldSubsystem* Sub = UDLRedUltimateWorldSubsystem::Get(this)) { Sub->Register(this); }
	if (UDLSkillComponent* Skills = GetSkills())
	{
		Skills->OnSkillsChanged.AddUniqueDynamic(this, &UDLRedUltimateComponent::OnSkillsChanged);
		Skills->OnCardPicked.AddUniqueDynamic(this, &UDLRedUltimateComponent::OnCardPicked);
	}
	if (APlayerState* PS = Cast<APlayerState>(GetOwner())) { PS->OnPawnSet.AddUniqueDynamic(this, &UDLRedUltimateComponent::HandlePawnSet); }
	if (GetOwner()->HasAuthority()) { BindServerEvents(); }
}

void UDLRedUltimateComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLRedUltimateWorldSubsystem* Sub = UDLRedUltimateWorldSubsystem::Get(this)) { Sub->Unregister(this); }
	UnbindServerEvents();
	ClearReveal();
	if (UWorld* W = GetWorld())
	{
		FTimerManager& TM = W->GetTimerManager();
		for (FTimerHandle& H : Timers) { TM.ClearTimer(H); }
		TM.ClearTimer(PruneTimer);
		TM.ClearTimer(RewindTimer);
		TM.ClearTimer(RevealTimer);
		TM.ClearTimer(ScaleTimer);
	}
	if (OmenPanel) { OmenPanel->RemoveFromParent(); OmenPanel = nullptr; }
	Super::EndPlay(Reason);
}

void UDLRedUltimateComponent::HandlePawnSet(APlayerState* InPlayerState, APawn* NewPawn, APawn* OldPawn)
{
	if (GetOwner()->HasAuthority())
	{
		// A new hero (permadeath) starts clean; a re-possess of the same hero keeps its windows.
		if (OldPawn && NewPawn != OldPawn) { ResetAll(); }
		BindServerEvents();
	}
}

AActor* UDLRedUltimateComponent::GetAvatar() const
{
	if (const APlayerState* PS = Cast<APlayerState>(GetOwner())) { return PS->GetPawn(); }
	UAbilitySystemComponent* ASC = GetASC();
	return ASC ? ASC->GetAvatarActor() : nullptr;
}

UAbilitySystemComponent* UDLRedUltimateComponent::GetASC() const
{
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner())) { return ASC; }
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	return PS ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()) : nullptr;
}

UDLSkillComponent* UDLRedUltimateComponent::GetSkills() const
{
	return UDLSkillComponent::FindFor(GetOwner());
}

float UDLRedUltimateComponent::Now() const
{
	const UWorld* W = GetWorld();
	return W ? W->GetTimeSeconds() : 0.f;
}

float UDLRedUltimateComponent::ServerNow() const
{
	const UWorld* W = GetWorld();
	if (!W) { return 0.f; }
	const AGameStateBase* GS = W->GetGameState();
	return GS ? float(GS->GetServerWorldTimeSeconds()) : W->GetTimeSeconds();
}

void UDLRedUltimateComponent::BindServerEvents()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || BoundASC.Get() == ASC) { return; }
	UnbindServerEvents();
	BoundASC = ASC;
	KillEventHandle = ASC->GenericGameplayEventCallbacks.FindOrAdd(DLAbilityTags::Event_Skill_Kill)
		.AddUObject(this, &UDLRedUltimateComponent::HandleKillEvent);
}

void UDLRedUltimateComponent::UnbindServerEvents()
{
	if (UAbilitySystemComponent* Old = BoundASC.Get())
	{
		if (auto* D = Old->GenericGameplayEventCallbacks.Find(DLAbilityTags::Event_Skill_Kill)) { D->Remove(KillEventHandle); }
	}
	BoundASC.Reset();
	KillEventHandle.Reset();
}

void UDLRedUltimateComponent::OnSkillsChanged()
{
	OwnedPickCount = -1; // rebuilt on next use
	OnWindowsChanged.Broadcast(); // the HUD re-reads the slot view
}

void UDLRedUltimateComponent::OnCardPicked(const FDLCardPick& Pick, bool bRerolled)
{
	OwnedPickCount = -1;
	OnWindowsChanged.Broadcast();
}

// ================================================================================================ owned rows

FName UDLRedUltimateComponent::GetUltimate() const
{
	const UDLSkillComponent* Skills = GetSkills();
	const FName Ult = Skills ? Skills->GetSkillInSlot(UDLSkillComponent::UltimateInput) : NAME_None;
	return FDLRedUltRuntime::IsRedUltimate(Ult) ? Ult : NAME_None;
}

TArray<FName> UDLRedUltimateComponent::GetOwnedEffectRows() const
{
	TArray<FName> Out;
	const FName Ult = GetUltimate();
	const UDLSkillComponent* Skills = GetSkills();
	if (Ult.IsNone() || !Skills) { return Out; }
	if (FDLRedUltRuntime::FindEffect(Ult)) { Out.Add(Ult); }
	for (const FDLCardPick& P : Skills->GetPicks())
	{
		if (P.Skill == Ult && P.CardRow.ToString().StartsWith(TEXT("UPG_")) && FDLRedUltRuntime::FindEffect(P.CardRow)) { Out.AddUnique(P.CardRow); }
	}
	return Out;
}

void UDLRedUltimateComponent::RefreshOwned(FName Skill)
{
	const UDLSkillComponent* Skills = GetSkills();
	if (Skill.IsNone()) { Skill = GetUltimate(); }
	const int32 PickCount = Skills ? Skills->GetPicks().Num() : 0;
	if (Skill == OwnedFor && PickCount == OwnedPickCount) { return; }
	if (!OwnedFor.IsNone() && Skill != OwnedFor && GetOwner()->HasAuthority())
	{
		// The ultimate was replaced (trainer swap, new life): nothing of the old one keeps running.
		Active.Reset();
		Marks.Reset();
		PushWindows();
	}
	OwnedFor = Skill;
	OwnedPickCount = PickCount;
	Owned.Reset();
	if (Skill.IsNone() || !Skills) { return; }
	if (const FDLRedUltEffectRow* Sig = FDLRedUltRuntime::FindEffect(Skill)) { Owned.Add({ Skill, *Sig }); }
	TSet<FName> Seen;
	for (const FDLCardPick& P : Skills->GetPicks())
	{
		if (P.Skill != Skill || Seen.Contains(P.CardRow) || !P.CardRow.ToString().StartsWith(TEXT("UPG_"))) { continue; }
		if (const FDLRedUltEffectRow* R = FDLRedUltRuntime::FindEffect(P.CardRow))
		{
			Seen.Add(P.CardRow);
			Owned.Add({ P.CardRow, *R });
		}
	}
}

const UDLRedUltimateComponent::FOwnedRow* UDLRedUltimateComponent::FindOwned(EDLRedUltEffect Effect) const
{
	for (const FOwnedRow& O : Owned) { if (O.Row.Effect == Effect) { return &O; } }
	return nullptr;
}

UDLRedUltimateComponent::FActive* UDLRedUltimateComponent::FindActive(EDLRedUltEffect Effect)
{
	const float T = Now();
	for (FActive& A : Active) { if (A.Effect == Effect && A.Until > T) { return &A; } }
	return nullptr;
}

const UDLRedUltimateComponent::FActive* UDLRedUltimateComponent::FindActive(EDLRedUltEffect Effect) const
{
	const float T = Now();
	for (const FActive& A : Active) { if (A.Effect == Effect && A.Until > T) { return &A; } }
	return nullptr;
}

UDLRedUltimateComponent::FActive& UDLRedUltimateComponent::StartWindow(const FOwnedRow& O, float Seconds, bool bShowOnHUD)
{
	Active.RemoveAll([&O](const FActive& A) { return A.Effect == O.Row.Effect; });
	FActive& A = Active.AddDefaulted_GetRef();
	A.Source = O.Source;
	A.Effect = O.Row.Effect;
	A.Start = Now();
	A.Until = A.Start + FMath::Max(0.1f, Seconds);
	A.bShow = bShowOnHUD;
	A.V1 = O.Row.V1; A.V2 = O.Row.V2; A.V3 = O.Row.V3;
	A.Radius = O.Row.RadiusM * 100.f;
	A.Status = O.Row.Status;
	if (AActor* Av = GetAvatar()) { A.Center = Av->GetActorLocation(); }
	EnsurePruneTimer();
	PushWindows();
	return A;
}

void UDLRedUltimateComponent::EndWindow(EDLRedUltEffect Effect)
{
	if (Active.RemoveAll([Effect](const FActive& A) { return A.Effect == Effect; }) > 0) { PushWindows(); }
}

void UDLRedUltimateComponent::EnsurePruneTimer()
{
	UWorld* W = GetWorld();
	if (W && !W->GetTimerManager().IsTimerActive(PruneTimer))
	{
		W->GetTimerManager().SetTimer(PruneTimer, this, &UDLRedUltimateComponent::PruneTick, 0.25f, true);
	}
}

void UDLRedUltimateComponent::PruneTick()
{
	const float T = Now();
	bool bChanged = false;
	for (int32 i = Active.Num() - 1; i >= 0; --i)
	{
		if (Active[i].Until > T) { continue; }
		if (Active[i].Effect == EDLRedUltEffect::Sig_VoidStep)
		{
			// Safety net: the reappear timer normally clears these first.
			if (UAbilitySystemComponent* ASC = GetASC())
			{
				ASC->SetLooseGameplayTagCount(DLRedUltTags::State_RedUlt_Vanished, 0, EGameplayTagReplicationState::TagAndCountToAll);
			}
			Multicast_SetVanished(false);
		}
		Active.RemoveAt(i);
		bChanged = true;
	}
	Marks.RemoveAll([T](const FMark& M) { return M.Until <= T || !M.Enemy.IsValid() || !UDLSkillCombat::IsAlive(M.Enemy.Get()); });
	if (BountyMark.IsValid() && !UDLSkillCombat::IsAlive(BountyMark.Get())) { BountyMark.Reset(); }
	if (bChanged) { PushWindows(); }
	if (Active.Num() == 0 && Marks.Num() == 0)
	{
		if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(PruneTimer); W->GetTimerManager().ClearTimer(RewindTimer); }
		RewindHistory.Reset();
	}
	// Drop finished timer handles.
	if (UWorld* W = GetWorld())
	{
		Timers.RemoveAll([W](const FTimerHandle& H) { return !W->GetTimerManager().TimerExists(H); });
	}
}

void UDLRedUltimateComponent::PushWindows()
{
	if (!GetOwner()->HasAuthority()) { return; }
	const float SNow = ServerNow();
	const float T = Now();
	Windows.Reset();
	for (const FActive& A : Active)
	{
		if (!A.bShow || A.Until <= T) { continue; }
		FDLRedUltWindow& W = Windows.AddDefaulted_GetRef();
		W.Source = A.Source;
		W.Effect = A.Effect;
		W.EndServerTime = SNow + (A.Until - T);
		W.Duration = A.Until - A.Start;
	}
	OnWindowsChanged.Broadcast(); // listen server / standalone
}

void UDLRedUltimateComponent::OnRep_Windows()
{
	OnWindowsChanged.Broadcast();
}

void UDLRedUltimateComponent::AddMark(AActor* Enemy, EDLRedUltEffect Effect, float Seconds, float V1, float V2, int32 Group, const FString& Status)
{
	if (!Enemy) { return; }
	const float T = Now();
	for (FMark& M : Marks)
	{
		if (M.Enemy.Get() == Enemy && M.Effect == Effect)
		{
			M.Until = FMath::Max(M.Until, T + Seconds);
			M.V1 = V1; M.V2 = V2; M.Status = Status;
			if (Group != 0) { M.Group = Group; }
			return;
		}
	}
	FMark& M = Marks.AddDefaulted_GetRef();
	M.Enemy = Enemy;
	M.Effect = Effect;
	M.Until = T + Seconds;
	M.V1 = V1; M.V2 = V2;
	M.Group = Group;
	M.Status = Status;
	EnsurePruneTimer();
}

void UDLRedUltimateComponent::Later(float Delay, TFunction<void()> Fn)
{
	UWorld* W = GetWorld();
	if (!W) { return; }
	TWeakObjectPtr<UDLRedUltimateComponent> Weak(this);
	FTimerDelegate D = FTimerDelegate::CreateWeakLambda(this, [Weak, Fn = MoveTemp(Fn)]()
	{
		if (Weak.IsValid() && Weak->GetAvatar()) { Fn(); }
	});
	if (Delay <= 0.f)
	{
		W->GetTimerManager().SetTimerForNextTick(D);
		return;
	}
	FTimerHandle& H = Timers.AddDefaulted_GetRef();
	W->GetTimerManager().SetTimer(H, D, Delay, false);
}

void UDLRedUltimateComponent::Repeating(float Interval, int32 Count, float FirstDelay, TFunction<void(int32)> Fn)
{
	if (Count <= 0) { return; }
	Interval = FMath::Max(0.05f, Interval);
	TSharedRef<TFunction<void(int32)>> Body = MakeShared<TFunction<void(int32)>>(MoveTemp(Fn));
	TSharedRef<TFunction<void(int32)>> Step = MakeShared<TFunction<void(int32)>>();
	TWeakPtr<TFunction<void(int32)>> WeakStep = Step;
	*Step = [this, Body, WeakStep, Interval, Count](int32 i)
	{
		(*Body)(i);
		if (i + 1 < Count)
		{
			if (TSharedPtr<TFunction<void(int32)>> S = WeakStep.Pin()) { Later(Interval, [S, i]() { (*S)(i + 1); }); }
		}
	};
	Later(FirstDelay, [Step]() { (*Step)(0); });
}

void UDLRedUltimateComponent::Special(FName Effect, const FVector& Location, float Duration, int32 Count)
{
	if (Effect.IsNone()) { return; }
	Multicast_Special(Effect, Location, Duration, Count);
}

void UDLRedUltimateComponent::Multicast_Special_Implementation(FName Effect, FVector_NetQuantize Location, float Duration, int32 Count)
{
	OnRedUltSpecial.Broadcast(Effect, Location, Duration, Count);
}

void UDLRedUltimateComponent::TimedTag(const FGameplayTag& Tag, float Seconds)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || !Tag.IsValid() || Seconds <= 0.f) { return; }
	ASC->AddLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
	TWeakObjectPtr<UAbilitySystemComponent> Weak = ASC;
	FTimerHandle& H = Timers.AddDefaulted_GetRef();
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(ASC, [Weak, Tag]()
	{
		if (Weak.IsValid()) { Weak->RemoveLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	}), Seconds, false);
}

void UDLRedUltimateComponent::ResetAll()
{
	if (UWorld* W = GetWorld())
	{
		for (FTimerHandle& H : Timers) { W->GetTimerManager().ClearTimer(H); }
		W->GetTimerManager().ClearTimer(RewindTimer);
	}
	Timers.Reset();
	if (FindActive(EDLRedUltEffect::Sig_VoidStep))
	{
		if (UAbilitySystemComponent* ASC = GetASC())
		{
			ASC->SetLooseGameplayTagCount(DLRedUltTags::State_RedUlt_Vanished, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}
		Multicast_SetVanished(false);
	}
	Active.Reset();
	Marks.Reset();
	RewindHistory.Reset();
	PreHitFrac.Reset();
	CastHits.Reset();
	bHasLastCtx = false;
	CastBonusPct = 0.f;
	BountyMark.Reset();
	OwnedFor = NAME_None;
	OwnedPickCount = -1;
	PushWindows();
}

// ================================================================================================ helpers

bool UDLRedUltimateComponent::MakeCtx(FDLSkillHitContext& Out) const
{
	if (bHasLastCtx && LastCtx.SourceAvatar.Get() == GetAvatar() && LastCtx.SourceAvatar.IsValid())
	{
		Out = LastCtx;
		Out.bPrimary = false;
		Out.Origin = LastCtx.SourceAvatar->GetActorLocation();
		return true;
	}
	const UDLSkillComponent* Skills = GetSkills();
	UAbilitySystemComponent* ASC = GetASC();
	const FName Ult = GetUltimate();
	if (!Skills || !ASC || Ult.IsNone()) { return false; }
	Out = FDLSkillHitContext();
	Out.SourceASC = ASC;
	Out.SourceAvatar = ASC->GetAvatarActor();
	Out.Params = Skills->GetResolvedParams(Ult);
	Out.bPrimary = false;
	Out.Origin = Out.SourceAvatar.IsValid() ? Out.SourceAvatar->GetActorLocation() : FVector::ZeroVector;
	return Out.SourceAvatar.IsValid();
}

FVector UDLRedUltimateComponent::DeliveryCenter(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint) const
{
	const EDLSkillKind K = Ctx.Params.Kind;
	if (DLRedUltCompPrivate::IsPointKind(K)) { return AimPoint; }
	if (DLRedUltCompPrivate::IsRangedKind(K) || K == EDLSkillKind::Debuff || K == EDLSkillKind::Pull) { return Target ? Target->GetActorLocation() : AimPoint; }
	const AActor* Av = GetAvatar();
	return Av ? Av->GetActorLocation() : AimPoint;
}

void UDLRedUltimateComponent::AlliesInRadius(const FVector& Center, float RadiusCm, bool bIncludeSelf, TArray<AActor*>& Out) const
{
	AActor* Me = GetAvatar();
	if (!Me) { return; }
	UDLSkillCombat::GatherTargets(Me, Me, Center, RadiusCm, Out, FVector::ZeroVector, 360.f, true);
	Out.Remove(Me);
	if (bIncludeSelf && UDLSkillCombat::IsAlive(Me)) { Out.Insert(Me, 0); }
}

AActor* UDLRedUltimateComponent::NearestEnemy(const FVector& Center, float RadiusCm, const TSet<TWeakObjectPtr<AActor>>* Skip) const
{
	AActor* Me = GetAvatar();
	if (!Me) { return nullptr; }
	TArray<AActor*> Found;
	UDLSkillCombat::GatherTargets(Me, Me, Center, RadiusCm, Found);
	AActor* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (AActor* A : Found)
	{
		if (Skip && Skip->Contains(A)) { continue; }
		const float D = FVector::DistSquared(A->GetActorLocation(), Center);
		if (D < BestD) { BestD = D; Best = A; }
	}
	return Best;
}

void UDLRedUltimateComponent::DropThreatOnMe(float RadiusCm)
{
	AActor* Me = GetAvatar();
	if (!Me) { return; }
	TArray<AActor*> Found;
	UDLSkillCombat::GatherTargets(Me, Me, Me->GetActorLocation(), RadiusCm, Found);
	for (AActor* A : Found)
	{
		UDLEnemyBrainComponent* B = A->FindComponentByClass<UDLEnemyBrainComponent>();
		if (B && B->GetCurrentTarget() == Me) { B->AddThreat(Me, -1.0e6f); }
	}
}

int32 UDLRedUltimateComponent::AreaExact(const FDLSkillHitContext& Ctx, const FVector& Center, float RadiusCm, float Frac, const FString& Status,
	float Duration, const FVector& Forward, float ConeDeg)
{
	AActor* Me = Ctx.SourceAvatar.Get();
	if (!Me || RadiusCm <= 0.f) { return 0; }
	TArray<AActor*> Found;
	UDLSkillCombat::GatherTargets(Me, Me, Center, RadiusCm, Found, Forward, ConeDeg);
	TArray<FName> Sts;
	FDLRedUltRuntime::SplitStatuses(Status, Sts);
	for (AActor* T : Found)
	{
		FDLRedUltRuntime::HitWithFrac(Ctx, T, T->GetActorLocation(), Frac);
		for (const FName& St : Sts) { FDLRedUltRuntime::ApplyStatusExact(Ctx, T, St, 0.f, Duration, 100.f); }
	}
	FDLSkillParams P = Ctx.Params;
	UDLSkillCombat::ExecuteCue(Ctx.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, P, Center, FVector::UpVector, nullptr,
		FMath::Clamp(RadiusCm / 400.f, 0.4f, 4.f));
	return Found.Num();
}

void UDLRedUltimateComponent::RefundUltimate(float Fraction)
{
	UDLSkillComponent* Skills = GetSkills();
	const FName Ult = GetUltimate();
	if (!Skills || Ult.IsNone() || Fraction == 0.f) { return; }
	Skills->AddUltimateCharge(Fraction * 100.f);
	Skills->ReduceCooldownsByFraction(Ult, Fraction);
}

// ================================================================================================ cast

void UDLRedUltimateComponent::HandleUltimateCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, const FVector& AimDir)
{
	if (!GetOwner()->HasAuthority()) { return; }
	BindServerEvents();
	RefreshOwned(Ctx.Params.Skill);
	const float T = Now();
	LastCtx = Ctx;
	bHasLastCtx = true;
	LastAim = AimPoint;
	PrevCastHitCount = CastHits.Num();
	CastHits.Reset();
	PreHitFrac.Reset();

	ApplyCastBonusRows(Ctx, T);
	LastCastTime = T;
	ApplyMeterAfterCast(Ctx);

	const float EndDelay = FMath::Max(0.f, Ctx.Params.CastTimeSec) + FMath::Max(0.f, Ctx.Params.ChannelSec);
	const float RunTime = FMath::Max(Ctx.Params.DurationSec, Ctx.Params.ChannelSec);
	const TArray<FOwnedRow> Rows = Owned; // a row may start windows that touch Owned (refresh)
	for (const FOwnedRow& O : Rows)
	{
		RunCastRow(O, Ctx, Target, AimPoint, AimDir.GetSafeNormal(), EndDelay, RunTime);
	}
	UE_LOG(LogDLRedUltComp, Verbose, TEXT("%s cast with %d red rows"), *Ctx.Params.Skill.ToString(), Rows.Num());
}

void UDLRedUltimateComponent::ApplyCastBonusRows(const FDLSkillHitContext& Ctx, float InNow)
{
	CastBonusPct = 0.f;
	AActor* Me = Ctx.SourceAvatar.Get();
	for (const FOwnedRow& O : Owned)
	{
		const FDLRedUltEffectRow& R = O.Row;
		switch (R.Effect)
		{
		case EDLRedUltEffect::Cast_BonusPerStatusNearby:
		{
			if (!Me) { break; }
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Me, Me, Me->GetActorLocation(), R.RadiusM * 100.f, Found);
			TArray<FName> Sts;
			FDLRedUltRuntime::SplitStatuses(R.Status, Sts);
			int32 N = 0;
			for (AActor* A : Found)
			{
				for (const FName& St : Sts) { if (DLRedUltCompPrivate::HasStatus(A, St)) { ++N; break; } }
			}
			CastBonusPct += FMath::Min(R.V2 > 0.f ? R.V2 : 1000.f, R.V1 * N);
			break;
		}
		case EDLRedUltEffect::Cast_BonusFromLastHits:
			CastBonusPct += FMath::Min(R.V2 > 0.f ? R.V2 : 1000.f, R.V1 * PrevCastHitCount);
			break;
		case EDLRedUltEffect::Cast_BonusSinceLastUse:
		{
			const float Since = LastCastTime < -999.f ? R.V2 : InNow - LastCastTime;
			CastBonusPct += R.V1 * FMath::Clamp(Since / FMath::Max(1.f, R.V2), 0.f, 1.f);
			break;
		}
		default: break;
		}
	}
	const float EndDelay = Ctx.Params.CastTimeSec + Ctx.Params.ChannelSec;
	CastBonusUntil = InNow + EndDelay + FMath::Max(Ctx.Params.DurationSec, Ctx.Params.ChannelSec) + 2.f;
}

void UDLRedUltimateComponent::ApplyMeterAfterCast(const FDLSkillHitContext& Ctx)
{
	UDLSkillComponent* Skills = GetSkills();
	if (!Skills) { return; }
	const FName Skill = Ctx.Params.Skill;
	const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
	float CooldownMult = 1.f;
	float Refund = 0.f;
	bool bFree = false;
	for (const FOwnedRow& O : Owned)
	{
		const FDLRedUltEffectRow& R = O.Row;
		switch (R.Effect)
		{
		case EDLRedUltEffect::Cast_RefundUlt: Refund += R.V1; break;
		case EDLRedUltEffect::Cast_RandomCooldown:
		{
			// Skewed towards the low end: u^V3 (V3 > 1 favours short cooldowns).
			const float U = FMath::Pow(FMath::FRand(), FMath::Max(0.1f, R.V3 > 0.f ? R.V3 : 1.f));
			CooldownMult *= FMath::Lerp(R.V1, R.V2 > 0.f ? R.V2 : 1.f, U);
			break;
		}
		case EDLRedUltEffect::Cast_ChanceFreeCooldown:
			if (FMath::FRand() * 100.f < R.V1) { bFree = true; }
			break;
		default: break;
		}
	}
	if (bFree)
	{
		Skills->ResetCooldown(Skill);
		Skills->AddUltimateCharge(100.f);
		Client_RedToast(NSLOCTEXT("DLRedUlt", "FreeCast", "The dream holds: ultimate ready again."), true);
		return;
	}
	const float Fill = FMath::Max(1.f, Skills->UltimateFillSeconds);
	float Head = 0.f;
	if (S->bMeterFollowsCooldown && Ctx.Params.CooldownSec > 0.f)
	{
		Head = FMath::Clamp(1.f - Ctx.Params.CooldownSec * CooldownMult / Fill, 0.f, S->MaxMeterHeadStart);
	}
	else if (!FMath::IsNearlyEqual(CooldownMult, 1.f))
	{
		Head = FMath::Clamp(1.f - CooldownMult, 0.f, S->MaxMeterHeadStart);
	}
	Head = FMath::Clamp(Head + Refund, 0.f, 0.95f);
	if (Head > 0.f) { Skills->AddUltimateCharge(Head * 100.f); }
	const float CdCut = 1.f - CooldownMult * (1.f - Refund);
	if (!FMath::IsNearlyZero(CdCut)) { Skills->ReduceCooldownsByFraction(Skill, CdCut); }
}

void UDLRedUltimateComponent::RunCastRow(const FOwnedRow& O, const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint,
	const FVector& AimDir, float EndDelay, float RunTime)
{
	const FDLRedUltEffectRow& R = O.Row;
	AActor* Me = Ctx.SourceAvatar.Get();
	UAbilitySystemComponent* ASC = Ctx.SourceASC.Get();
	if (!Me || !ASC) { return; }
	const float RadiusCm = R.RadiusM * 100.f;
	const float BaseRadius = Ctx.Params.RadiusCm > 0.f ? Ctx.Params.RadiusCm : 400.f;
	const FVector Center = DeliveryCenter(Ctx, Target, AimPoint);
	TWeakObjectPtr<AActor> WeakTarget(Target);
	const FDLSkillHitContext C = Ctx;

	switch (R.Effect)
	{
	// ------------------------------------------------------------------ signatures
	case EDLRedUltEffect::Sig_BurningGround:
	{
		const FVector At = Center;
		const float Rad = RadiusCm > 0.f ? RadiusCm : BaseRadius;
		Special(TEXT("BurningGround"), At, R.DurationSec);
		Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), EndDelay + 0.5f, [this, C, At, Rad, R](int32 i)
		{
			FDLRedUltRuntime::HitArea(C, At, Rad, R.V1, R.Status, 35.f, FVector::ZeroVector, 360.f, i == 0);
		});
		break;
	}
	case EDLRedUltEffect::Sig_PhoenixRebirth:
		StartWindow(O, R.DurationSec + EndDelay);
		break;
	case EDLRedUltEffect::Sig_MeteorScatter:
	{
		const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
		const float Spread = FMath::Max(BaseRadius, 600.f);
		const float Rad = RadiusCm > 0.f ? RadiusCm : 300.f;
		Repeating(R.DurationSec / N, N, EndDelay, [this, C, AimPoint, Spread, Rad, R](int32 i)
		{
			const FVector2D Off = FMath::RandPointInCircle(Spread);
			const FVector P = AimPoint + FVector(Off.X, Off.Y, 0.f);
			Special(TEXT("Meteor"), P, 0.f);
			FDLRedUltRuntime::HitArea(C, P, Rad, R.V2, R.Status, 100.f);
		});
		break;
	}
	case EDLRedUltEffect::Sig_Avatar:
	{
		StartWindow(O, R.DurationSec + EndDelay);
		Multicast_AvatarScale(R.V1 > 0.f ? R.V1 : 1.3f, R.DurationSec + EndDelay);
		Special(TEXT("Avatar"), Me->GetActorLocation(), R.DurationSec + EndDelay);
		break;
	}
	case EDLRedUltEffect::Sig_TsunamiCarry:
	{
		const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
		const float HalfWidth = RadiusCm > 0.f ? RadiusCm : 400.f;
		const float Len = FMath::Max(Ctx.Params.RangeCm, 1200.f);
		const FVector Dir = AimDir.IsNearlyZero() ? Me->GetActorForwardVector() : AimDir;
		Special(TEXT("Tsunami"), Me->GetActorLocation(), R.DurationSec, N);
		Repeating(R.DurationSec / N, N, EndDelay, [this, Dir, Len, HalfWidth, R](int32)
		{
			AActor* Av = GetAvatar();
			if (!Av) { return; }
			TArray<AActor*> Hit;
			const FVector Start = Av->GetActorLocation();
			UDLSkillCombat::GatherTargetsAlongLine(Av, Av, Start, Start + Dir * Len, HalfWidth, Hit);
			for (AActor* T : Hit) { UDLSkillCombat::Displace(T, T->GetActorLocation() - Dir * 100.f, R.V2, 0.f, false); }
		});
		break;
	}
	case EDLRedUltEffect::Sig_ThousandCuts:
	{
		Later(EndDelay + 0.3f, [this, C, R]()
		{
			AActor* Av = GetAvatar();
			if (!Av) { return; }
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), R.RadiusM * 100.f, Found);
			const FVector From = Av->GetActorLocation();
			Found.Sort([From](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From); });
			const int32 N = FMath::Min(Found.Num(), FMath::Max(1, FMath::RoundToInt(R.V1)));
			if (N == 0) { return; }
			Special(TEXT("ThousandCuts"), From, 0.08f * N, N);
			for (int32 i = 0; i < N; ++i)
			{
				TWeakObjectPtr<AActor> WT(Found[i]);
				const bool bLast = i == N - 1;
				Later(0.08f * i, [this, C, WT, R, bLast]()
				{
					AActor* T = WT.Get();
					if (!T) { return; }
					FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V2);
					if (bLast)
					{
						if (AActor* A = GetAvatar())
						{
							const FVector Behind = T->GetActorLocation() - T->GetActorForwardVector() * 150.f + FVector(0, 0, 50);
							A->TeleportTo(Behind, (T->GetActorLocation() - Behind).GetSafeNormal2D().Rotation());
						}
					}
				});
			}
		});
		break;
	}
	case EDLRedUltEffect::Sig_Typhoon:
	{
		StartWindow(O, R.DurationSec + EndDelay);
		const float Rad = RadiusCm > 0.f ? RadiusCm : BaseRadius;
		Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), EndDelay, [this, C, Rad, R](int32 i)
		{
			if (AActor* Av = GetAvatar()) { FDLRedUltRuntime::HitArea(C, Av->GetActorLocation(), Rad, R.V1, FString(), 0.f, FVector::ZeroVector, 360.f, true); }
		});
		break;
	}
	case EDLRedUltEffect::Sig_QuakeRings:
	{
		const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
		const FVector At = Me->GetActorLocation();
		Special(TEXT("Quake"), At, R.DurationSec, N);
		Repeating(R.DurationSec / N, N, EndDelay, [this, C, At, R](int32 i)
		{
			AActor* Av = GetAvatar();
			if (!Av) { return; }
			const float Outer = (R.RadiusM + R.V2 * i) * 100.f;
			const float Inner = i == 0 ? 0.f : FMath::Max(0.f, (R.RadiusM + R.V2 * (i - 1)) * 100.f - 100.f);
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Av, Av, At, Outer, Found);
			TArray<FName> Sts;
			FDLRedUltRuntime::SplitStatuses(R.Status, Sts);
			for (AActor* T : Found)
			{
				if (FVector::Dist2D(T->GetActorLocation(), At) < Inner) { continue; }
				FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V3);
				for (const FName& St : Sts) { FDLRedUltRuntime::ApplyStatusExact(C, T, St, 0.f, 0.f, 100.f); }
			}
			FDLSkillParams P = C.Params;
			UDLSkillCombat::ExecuteCue(C.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, P, At, FVector::UpVector, nullptr, FMath::Clamp(Outer / 400.f, 0.4f, 4.f));
		});
		break;
	}
	case EDLRedUltEffect::Sig_Bastion:
	{
		FActive& A = StartWindow(O, R.DurationSec + EndDelay);
		A.Center = Center;
		Special(TEXT("Bastion"), Center, R.DurationSec + EndDelay);
		break;
	}
	case EDLRedUltEffect::Sig_Chains:
	{
		const int32 Group = NextMarkGroup++;
		Later(EndDelay, [this, O, R, Group]()
		{
			AActor* Av = GetAvatar();
			if (!Av) { return; }
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), R.RadiusM * 100.f, Found);
			const FVector From = Av->GetActorLocation();
			Found.Sort([From](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From); });
			const int32 N = FMath::Min(Found.Num(), FMath::Max(1, FMath::RoundToInt(R.V1)));
			if (N == 0) { return; }
			FActive& W = StartWindow(O, R.DurationSec);
			W.Charges = Group;
			for (int32 i = 0; i < N; ++i) { AddMark(Found[i], EDLRedUltEffect::Sig_Chains, R.DurationSec, R.V2, 0.f, Group); }
			Special(TEXT("Chains"), From, R.DurationSec, N);
		});
		break;
	}
	case EDLRedUltEffect::Sig_ColossusFist:
	{
		Later(EndDelay + FMath::Max(0.f, R.V2), [this, C, WeakTarget, AimPoint, R]()
		{
			AActor* T = WeakTarget.Get();
			if (!T || !UDLSkillCombat::IsAlive(T)) { T = NearestEnemy(AimPoint, 600.f); }
			const FVector At = T ? T->GetActorLocation() : AimPoint;
			Special(TEXT("Fist"), At, 0.f);
			AreaExact(C, At, R.RadiusM * 100.f, R.V1, R.Status, R.DurationSec);
		});
		break;
	}
	case EDLRedUltEffect::Sig_MoltenArmor:
		StartWindow(O, R.DurationSec + EndDelay);
		break;
	case EDLRedUltEffect::Sig_PaleTwin:
		StartWindow(O, R.DurationSec + EndDelay);
		Special(TEXT("PaleTwin"), Me->GetActorLocation(), R.DurationSec + EndDelay);
		break;
	case EDLRedUltEffect::Sig_SwapReflect:
	{
		if (Target && UDLSkillCombat::IsAlive(Target))
		{
			const FVector MyLoc = Me->GetActorLocation();
			const FVector TheirLoc = Target->GetActorLocation();
			Me->TeleportTo(TheirLoc + FVector(0, 0, 30), Me->GetActorRotation());
			if (!FDLRedUltRuntime::IsBoss(Target)) { Target->TeleportTo(MyLoc + FVector(0, 0, 30), Target->GetActorRotation()); }
			Special(TEXT("Swap"), TheirLoc, 0.f);
		}
		FActive& A = StartWindow(O, R.DurationSec + EndDelay);
		A.Charges = FMath::Max(1, FMath::RoundToInt(R.V1));
		break;
	}
	case EDLRedUltEffect::Sig_Hex:
	{
		const int32 Group = NextMarkGroup++;
		Later(EndDelay, [this, C, O, R, Group]()
		{
			AActor* Av = GetAvatar();
			if (!Av) { return; }
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), R.RadiusM * 100.f, Found);
			for (AActor* T : Found)
			{
				const bool bBoss = FDLRedUltRuntime::IsBoss(T);
				const float Dur = bBoss ? R.V1 : R.DurationSec;
				FDLRedUltRuntime::ApplyStatusExact(C, T, FName(*R.Status), 0.f, Dur, 100.f);
				AddMark(T, EDLRedUltEffect::Sig_Hex, Dur, 0.f, 0.f, Group);
			}
			StartWindow(O, R.DurationSec);
			// Charmed enemies strike the nearest other charmed enemy once a second (4% of that enemy's max HP, from the charmed one).
			Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), 0.5f, [this, Group](int32)
			{
				const float T0 = Now();
				TArray<AActor*> Charmed;
				for (const FMark& M : Marks)
				{
					if (M.Effect == EDLRedUltEffect::Sig_Hex && M.Group == Group && M.Until > T0 && M.Enemy.IsValid() && UDLSkillCombat::IsAlive(M.Enemy.Get())) { Charmed.Add(M.Enemy.Get()); }
				}
				for (AActor* A : Charmed)
				{
					AActor* Best = nullptr;
					float BestD = FMath::Square(800.f);
					for (AActor* B : Charmed)
					{
						if (B == A) { continue; }
						const float D = FVector::DistSquared(A->GetActorLocation(), B->GetActorLocation());
						if (D < BestD) { BestD = D; Best = B; }
					}
					if (Best) { FDLRedUltRuntime::DealFlat(UDLSkillCombat::GetASC(A), Best, 0.04f * DLRedUltCompPrivate::LifeOf(Best), TEXT("love")); }
				}
			});
		});
		break;
	}
	case EDLRedUltEffect::Sig_Shatterstorm:
		Special(TEXT("Shatter"), Me->GetActorLocation(), R.V1);
		Later(EndDelay + FMath::Max(0.f, R.V1), [this, C, R]()
		{
			if (AActor* Av = GetAvatar()) { FDLRedUltRuntime::HitArea(C, Av->GetActorLocation(), R.RadiusM * 100.f, R.V2); }
		});
		break;
	case EDLRedUltEffect::Sig_VoidStep:
	{
		StartWindow(O, R.DurationSec + 0.2f);
		ASC->AddLooseGameplayTag(DLRedUltTags::State_RedUlt_Vanished, 1, EGameplayTagReplicationState::TagAndCountToAll);
		TimedTag(DLAbilityTags::State_Invulnerable, R.DurationSec);
		Multicast_SetVanished(true);
		DropThreatOnMe(3000.f);
		Special(TEXT("VoidOut"), Me->GetActorLocation(), R.DurationSec);
		Later(R.DurationSec, [this, C, R]()
		{
			AActor* Av = GetAvatar();
			UAbilitySystemComponent* A = GetASC();
			if (!Av || !A) { return; }
			A->SetLooseGameplayTagCount(DLRedUltTags::State_RedUlt_Vanished, 0, EGameplayTagReplicationState::TagAndCountToAll);
			Multicast_SetVanished(false);
			Special(TEXT("VoidIn"), Av->GetActorLocation(), 0.f);
			TArray<AActor*> Found;
			UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), R.RadiusM * 100.f, Found);
			for (AActor* T : Found) { FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V2, FString(), 0.f, true); }
			// Refund part of every OTHER skill's cooldown (the ultimate itself is on its meter).
			if (UDLSkillComponent* Skills = GetSkills())
			{
				for (const FDLLearnedSkill& L : Skills->GetLearnedSkills())
				{
					if (L.Slot != UDLSkillComponent::UltimateInput) { Skills->ReduceCooldownsByFraction(L.Skill, R.V1); }
				}
			}
			EndWindow(EDLRedUltEffect::Sig_VoidStep);
		});
		break;
	}

	// ------------------------------------------------------------------ before the delivery
	case EDLRedUltEffect::Cast_PullTarget:
		if (Target && UDLSkillCombat::IsAlive(Target)) { UDLSkillCombat::Displace(Target, Me->GetActorLocation(), R.V1 > 0.f ? R.V1 : 900.f, 0.f, true); }
		break;
	case EDLRedUltEffect::Cast_PullToPoint:
	{
		TArray<AActor*> Found;
		UDLSkillCombat::GatherTargets(Me, Me, AimPoint, RadiusCm, Found);
		for (AActor* T : Found) { UDLSkillCombat::Displace(T, AimPoint, R.V1 > 0.f ? R.V1 : 900.f, 0.f, true); }
		break;
	}
	case EDLRedUltEffect::Cast_Shotgun:
		FDLRedUltRuntime::HitArea(C, Me->GetActorLocation(), RadiusCm, R.V1, FString(), 0.f, AimDir, R.V2 > 0.f ? R.V2 : 50.f);
		break;
	case EDLRedUltEffect::Cast_ShieldSlam:
		AreaExact(C, Me->GetActorLocation(), RadiusCm, R.V1, R.Status, R.DurationSec, AimDir, R.V2 > 0.f ? R.V2 : 120.f);
		break;
	case EDLRedUltEffect::Cast_MarkTarget:
	{
		AActor* T = Target && UDLSkillCombat::IsAlive(Target) ? Target : NearestEnemy(AimPoint, 800.f);
		if (T) { AddMark(T, EDLRedUltEffect::Cast_MarkTarget, R.DurationSec + EndDelay, R.V1, R.V2); Special(TEXT("Mark"), T->GetActorLocation(), R.DurationSec); }
		break;
	}
	case EDLRedUltEffect::Cast_MarkStrongest:
	{
		TArray<AActor*> Found;
		UDLSkillCombat::GatherTargets(Me, Me, Me->GetActorLocation(), RadiusCm, Found);
		AActor* Best = nullptr;
		float BestHP = -1.f;
		for (AActor* T : Found)
		{
			const UDLAttributeSet* S = DLRedUltCompPrivate::SetOf(T);
			const float HP = S ? S->GetHealth() : 0.f;
			if (HP > BestHP) { BestHP = HP; Best = T; }
		}
		if (Best)
		{
			BountyMark = Best;
			AddMark(Best, EDLRedUltEffect::Cast_MarkStrongest, R.DurationSec, 0.f, 0.f);
			TArray<FName> Sts;
			FDLRedUltRuntime::SplitStatuses(R.Status, Sts);
			for (const FName& St : Sts) { FDLRedUltRuntime::ApplyStatusExact(C, Best, St, 0.f, R.DurationSec, 100.f); }
			Special(TEXT("Bounty"), Best->GetActorLocation(), R.DurationSec);
		}
		break;
	}
	case EDLRedUltEffect::Cast_RefillDodges:
		if (ACharacter* Ch = Cast<ACharacter>(Me))
		{
			if (UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(Ch->GetCharacterMovement())) { Move->RefillDodgeCharges(); }
		}
		Client_RefillDodges();
		break;
	case EDLRedUltEffect::Cast_DodgeIFrames:
		if (Now() - LastDodgeTime <= FMath::Max(0.1f, R.V1)) { TimedTag(DLAbilityTags::State_Invulnerable, R.DurationSec > 0.f ? R.DurationSec : 0.6f); }
		break;
	case EDLRedUltEffect::Cast_CCImmune:
		TimedTag(DLAbilityTags::State_Unstoppable, EndDelay + RunTime + R.V1);
		break;
	case EDLRedUltEffect::Cast_FlightDash:
		if (ACharacter* Ch = Cast<ACharacter>(Me))
		{
			FVector Fwd = AimDir.GetSafeNormal2D();
			if (Fwd.IsNearlyZero()) { Fwd = Ch->GetActorForwardVector(); }
			Ch->LaunchCharacter(Fwd * R.V1 + FVector::UpVector * R.V2, true, true);
		}
		break;
	case EDLRedUltEffect::Cast_HealAllies:
	case EDLRedUltEffect::Cast_ShieldAllies:
	{
		TArray<AActor*> Allies;
		AlliesInRadius(Me->GetActorLocation(), RadiusCm, true, Allies);
		for (AActor* A : Allies)
		{
			const float Amount = R.V1 * DLRedUltCompPrivate::LifeOf(A);
			if (R.Effect == EDLRedUltEffect::Cast_HealAllies) { UDLSkillCombat::ApplyHeal(ASC, A, Amount, Ctx.Params.Flags); }
			else { UDLSkillCombat::ApplyShield(ASC, A, Amount); }
		}
		break;
	}
	case EDLRedUltEffect::Cast_HealSelfCooldown:
		if (Now() >= SelfHealReadyAt)
		{
			UDLSkillCombat::ApplyHeal(ASC, Me, R.V1 * DLRedUltCompPrivate::LifeOf(Me), Ctx.Params.Flags);
			SelfHealReadyAt = Now() + FMath::Max(1.f, R.V2);
		}
		break;
	case EDLRedUltEffect::Cast_PartyAttr:
	{
		TArray<AActor*> Allies;
		AlliesInRadius(Me->GetActorLocation(), RadiusCm, true, Allies);
		for (AActor* A : Allies) { UDLGE_RedUltAttr::Apply(ASC, UDLSkillCombat::GetASC(A), FName(*R.Status), R.V1, R.DurationSec); }
		break;
	}
	case EDLRedUltEffect::Cast_PartyUltCharge:
	{
		TArray<AActor*> Allies;
		AlliesInRadius(Me->GetActorLocation(), RadiusCm, false, Allies);
		for (AActor* A : Allies)
		{
			if (UDLSkillComponent* S = UDLSkillComponent::FindFor(A)) { S->AddUltimateCharge(R.V1); }
		}
		break;
	}
	case EDLRedUltEffect::Cast_PartyCleanse:
	{
		const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Me);
		FGameplayTagContainer CC;
		for (const FName& St : DLRedUltCompPrivate::KnownStatuses())
		{
			const FDLStatusEffectRow* Row = Data ? Data->GetStatus(St) : nullptr;
			if (Row && Row->bIsControl) { const FGameplayTag T = DLRedUltCompPrivate::StatusTag(Me, St); if (T.IsValid()) { CC.AddTag(T); } }
		}
		if (CC.IsEmpty()) { break; }
		TArray<AActor*> Allies;
		AlliesInRadius(Me->GetActorLocation(), RadiusCm, true, Allies);
		for (AActor* A : Allies)
		{
			if (UAbilitySystemComponent* AA = UDLSkillCombat::GetASC(A)) { AA->RemoveActiveEffectsWithGrantedTags(CC); }
		}
		break;
	}
	case EDLRedUltEffect::Cast_SelfAttr:
		UDLGE_RedUltAttr::Apply(ASC, ASC, FName(*R.Status), R.V1, R.DurationSec + EndDelay + RunTime);
		break;
	case EDLRedUltEffect::Cast_SelfAttrPct:
		UDLGE_RedUltAttr::Apply(ASC, ASC, FName(*R.Status), R.V1, R.DurationSec, true);
		break;
	case EDLRedUltEffect::Cast_TauntAndDR:
	{
		TArray<AActor*> Found;
		UDLSkillCombat::GatherTargets(Me, Me, Me->GetActorLocation(), RadiusCm, Found);
		for (AActor* T : Found)
		{
			FDLRedUltRuntime::ApplyStatusExact(C, T, FName(*R.Status), 0.f, R.DurationSec, 100.f);
			if (UDLEnemyBrainComponent* B = T->FindComponentByClass<UDLEnemyBrainComponent>())
			{
				B->Engage(Me, EDLAggroReason::Damaged, 0);
				B->AddThreat(Me, 1.0e5f);
			}
		}
		StartWindow(O, R.DurationSec);
		break;
	}

	// ------------------------------------------------------------------ after the delivery
	case EDLRedUltEffect::After_Repeat:
	{
		const int32 N = FMath::Max(1, FMath::RoundToInt(R.V3));
		const float Rad = BaseRadius * (R.RadiusM > 0.f ? R.RadiusM : 1.f);
		const bool bFollowMe = !DLRedUltCompPrivate::IsPointKind(Ctx.Params.Kind) && !DLRedUltCompPrivate::IsRangedKind(Ctx.Params.Kind);
		for (int32 i = 1; i <= N; ++i)
		{
			Later(EndDelay + R.V1 * i, [this, C, Center, Rad, R, bFollowMe]()
			{
				const AActor* Av = GetAvatar();
				const FVector At = bFollowMe && Av ? Av->GetActorLocation() : Center;
				FDLRedUltRuntime::HitArea(C, At, Rad, R.V2);
			});
		}
		break;
	}
	case EDLRedUltEffect::After_EndShockwave:
		Later(EndDelay + RunTime, [this, C, AimPoint, R]()
		{
			const AActor* Av = GetAvatar();
			const FVector At = R.V2 >= 1.f || !Av ? AimPoint : Av->GetActorLocation();
			Special(TEXT("Shockwave"), At, 0.f);
			AreaExact(C, At, R.RadiusM * 100.f, R.V1, R.Status, R.DurationSec);
		});
		break;
	case EDLRedUltEffect::After_Shells:
		Later(EndDelay + FMath::Max(0.f, R.V3), [this, C, WeakTarget, AimPoint, R]()
		{
			const AActor* T = WeakTarget.Get();
			const FVector At = T ? T->GetActorLocation() : AimPoint;
			const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
			for (int32 i = 0; i < N; ++i)
			{
				const FVector2D Off = FMath::RandPointInCircle(FMath::Max(100.f, R.RadiusM * 100.f));
				FDLRedUltRuntime::HitArea(C, At + FVector(Off.X, Off.Y, 0.f), 250.f, R.V2, FString(), 0.f, FVector::ZeroVector, 360.f, i % 2 == 0);
			}
		});
		break;
	case EDLRedUltEffect::After_Volley:
		if (Ctx.Params.ProjectileCount <= 0)
		{
			Later(EndDelay, [this, C, R]()
			{
				AActor* Av = GetAvatar();
				if (!Av) { return; }
				TArray<AActor*> Found;
				UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), R.RadiusM * 100.f, Found);
				const FVector From = Av->GetActorLocation();
				Found.Sort([From](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From); });
				const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
				for (int32 i = 0; i < N && Found.Num() > 0; ++i)
				{
					AActor* T = Found[i % Found.Num()];
					FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V2);
				}
			});
		}
		break;
	case EDLRedUltEffect::After_GroundPool:
		Special(TEXT("Pool"), AimPoint, R.DurationSec);
		Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), EndDelay + 0.5f, [this, C, AimPoint, R](int32 i)
		{
			FDLRedUltRuntime::HitArea(C, AimPoint, R.RadiusM * 100.f, R.V1, R.Status, 100.f, FVector::ZeroVector, 360.f, i == 0);
		});
		break;
	case EDLRedUltEffect::After_PulseAllies:
	{
		const FName Sp = DLRedUltCompPrivate::SpecialNameFor(O.Source, R.Effect);
		const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
		const bool bAnchored = R.V3 >= 1.f;
		const FVector Anchor = bAnchored ? AimPoint : FVector::ZeroVector;
		Special(Sp, bAnchored ? AimPoint : Me->GetActorLocation(), R.DurationSec, N);
		Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), EndDelay + 0.5f, [this, C, R, N, bAnchored, Anchor](int32)
		{
			const AActor* Av = GetAvatar();
			if (!Av) { return; }
			const FVector At = bAnchored ? Anchor : Av->GetActorLocation();
			TSet<TWeakObjectPtr<AActor>> Taken;
			for (int32 k = 0; k < N; ++k)
			{
				AActor* T = NearestEnemy(At, R.RadiusM * 100.f, &Taken);
				if (!T) { T = NearestEnemy(At, R.RadiusM * 100.f); }
				if (!T) { return; }
				Taken.Add(T);
				FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V2);
			}
		});
		break;
	}
	case EDLRedUltEffect::After_Turret:
	{
		const FVector At = Me->GetActorLocation();
		const float Every = FMath::Max(0.2f, R.V2 > 0.f ? R.V2 : 1.f);
		Special(TEXT("Turret"), At, R.DurationSec);
		Repeating(Every, FMath::Max(1, FMath::FloorToInt(R.DurationSec / Every)), EndDelay + Every, [this, C, At, R](int32)
		{
			if (AActor* T = NearestEnemy(At, R.RadiusM * 100.f)) { FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V1); }
		});
		break;
	}
	case EDLRedUltEffect::After_RepairKit:
	{
		const FVector At = Me->GetActorLocation();
		TSharedRef<bool> bUsed = MakeShared<bool>(false);
		Special(TEXT("RepairKit"), At, R.DurationSec);
		Repeating(0.25f, FMath::Max(1, FMath::RoundToInt(R.DurationSec * 4.f)), EndDelay, [this, At, R, bUsed](int32)
		{
			if (*bUsed) { return; }
			TArray<AActor*> Allies;
			AlliesInRadius(At, FMath::Max(150.f, R.RadiusM * 100.f), true, Allies);
			for (AActor* A : Allies)
			{
				const UDLAttributeSet* S = DLRedUltCompPrivate::SetOf(A);
				if (!S || S->GetHealth() >= S->GetLife()) { continue; }
				FGameplayTagContainer None;
				UDLSkillCombat::ApplyHeal(GetASC(), A, R.V1 * DLRedUltCompPrivate::LifeOf(A), None);
				*bUsed = true;
				Special(TEXT("RepairKitUsed"), At, 0.f);
				return;
			}
		});
		break;
	}
	case EDLRedUltEffect::After_RevealLowHP:
		Client_StartReveal(R.DurationSec + EndDelay, R.V1, R.RadiusM);
		break;
	case EDLRedUltEffect::After_ReflectMelee:
	case EDLRedUltEffect::After_SelfDR:
	case EDLRedUltEffect::After_ElementImmune:
	case EDLRedUltEffect::After_DodgeCounter:
	case EDLRedUltEffect::After_CheatDeath:
		StartWindow(O, R.DurationSec + EndDelay);
		break;
	case EDLRedUltEffect::After_AlliesBehindDR:
		StartWindow(O, R.DurationSec + EndDelay);
		break;
	case EDLRedUltEffect::After_AllyCheatDeath:
		StartWindow(O, FMath::Max(R.DurationSec, EndDelay + RunTime));
		break;
	case EDLRedUltEffect::After_Stealth:
		StartWindow(O, R.DurationSec + EndDelay);
		UDLGE_RedUltAttr::Apply(ASC, ASC, TEXT("Stealth"), R.V1, R.DurationSec + EndDelay);
		Later(EndDelay, [this]() { DropThreatOnMe(3000.f); });
		break;
	case EDLRedUltEffect::After_ArmorFromDamage:
	{
		DamageDealtWindow = 0.f;
		FActive& A = StartWindow(O, EndDelay + FMath::Max(0.5f, R.V2), false);
		A.Charges = 1; // collecting
		Later(EndDelay + FMath::Max(0.5f, R.V2), [this, O, R]()
		{
			UAbilitySystemComponent* A2 = GetASC();
			const float Armor = DamageDealtWindow * R.V1;
			DamageDealtWindow = 0.f;
			if (A2 && Armor > 0.f)
			{
				UDLGE_RedUltAttr::Apply(A2, A2, TEXT("Defense"), Armor, R.DurationSec);
				FOwnedRow Shown = O;
				StartWindow(Shown, R.DurationSec).Charges = 0;
			}
			else { EndWindow(EDLRedUltEffect::After_ArmorFromDamage); }
		});
		break;
	}
	case EDLRedUltEffect::After_Rewind:
	{
		StartWindow(O, R.DurationSec + EndDelay);
		RewindHistory.Reset();
		SampleRewind();
		GetWorld()->GetTimerManager().SetTimer(RewindTimer, this, &UDLRedUltimateComponent::SampleRewind, 0.5f, true);
		break;
	}

	// Params, hits and kills are handled elsewhere.
	default: break;
	}
}

// ================================================================================================ hits

float UDLRedUltimateComponent::GetHitBonusPct(const FDLSkillHitContext& Ctx, AActor* Target)
{
	if (!Target) { return 0.f; }
	RefreshOwned(Ctx.Params.Skill);
	PreHitFrac.Add(Target, FDLRedUltRuntime::HealthFrac(Target));
	float Pct = Now() <= CastBonusUntil ? CastBonusPct : 0.f;
	const AActor* Me = Ctx.SourceAvatar.Get();
	for (const FOwnedRow& O : Owned)
	{
		const FDLRedUltEffectRow& R = O.Row;
		switch (R.Effect)
		{
		case EDLRedUltEffect::Hit_BonusVsBoss: if (FDLRedUltRuntime::IsBoss(Target)) { Pct += R.V1; } break;
		case EDLRedUltEffect::Hit_BonusVsElite: if (FDLRedUltRuntime::IsEliteNotBoss(Target)) { Pct += R.V1; } break;
		case EDLRedUltEffect::Hit_BonusVsBreach: if (FDLRedUltRuntime::IsBreachOrScar(Target)) { Pct += R.V1; } break;
		case EDLRedUltEffect::Hit_BonusMissingHP: Pct += R.V1 * (1.f - FDLRedUltRuntime::HealthFrac(Target)) * 100.f; break;
		case EDLRedUltEffect::Hit_BonusPerMetre:
			if (Me) { Pct += FMath::Min(R.V2 > 0.f ? R.V2 : 1000.f, R.V1 * FVector::Dist(Me->GetActorLocation(), Target->GetActorLocation()) / 100.f); }
			break;
		default: break;
		}
	}
	return Pct;
}

float UDLRedUltimateComponent::GetArmorPenPct() const
{
	float Pen = 0.f;
	for (const FOwnedRow& O : Owned) { if (O.Row.Effect == EDLRedUltEffect::Hit_ArmorPen) { Pen += O.Row.V1; } }
	return Pen;
}

void UDLRedUltimateComponent::HandleAnySkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location)
{
	const FActive* Twin = FindActive(EDLRedUltEffect::Sig_PaleTwin);
	if (!Twin || !Target || !Ctx.bPrimary) { return; }
	const FDLSkillHitContext C = Ctx;
	TWeakObjectPtr<AActor> WT(Target);
	const float Frac = Twin->V1;
	Later(0.15f, [C, WT, Frac]()
	{
		if (AActor* T = WT.Get()) { FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), Frac); }
	});
}

void UDLRedUltimateComponent::HandleUltimateHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location)
{
	if (!Target) { return; }
	RefreshOwned(Ctx.Params.Skill);
	const bool bFirst = CastHits.Num() == 0;
	CastHits.Add(Target);
	const TArray<FOwnedRow> Rows = Owned;
	for (const FOwnedRow& O : Rows) { RunHitRow(O, Ctx, Target, Location, bFirst); }
}

void UDLRedUltimateComponent::RunHitRow(const FOwnedRow& O, const FDLSkillHitContext& Ctx, AActor* Target, const FVector& Location, bool bFirstTarget)
{
	const FDLRedUltEffectRow& R = O.Row;
	UAbilitySystemComponent* ASC = Ctx.SourceASC.Get();
	AActor* Me = Ctx.SourceAvatar.Get();
	if (!ASC || !Me) { return; }
	const bool bAlive = UDLSkillCombat::IsAlive(Target);
	switch (R.Effect)
	{
	case EDLRedUltEffect::Sig_Brand:
		AddMark(Target, EDLRedUltEffect::Sig_Brand, R.DurationSec, R.V1, R.V2, 0, R.Status);
		break;
	case EDLRedUltEffect::Hit_StatusExact:
	{
		if (!bAlive) { break; }
		const int32 Who = FMath::RoundToInt(R.V3);
		const bool bEliteOrBoss = FDLRedUltRuntime::IsBoss(Target) || FDLRedUltRuntime::IsEliteNotBoss(Target);
		if ((Who == 1 && bEliteOrBoss) || (Who == 2 && !bEliteOrBoss)) { break; }
		TArray<FName> Sts;
		FDLRedUltRuntime::SplitStatuses(R.Status, Sts);
		for (const FName& St : Sts) { FDLRedUltRuntime::ApplyStatusExact(Ctx, Target, St, R.V1, R.DurationSec, R.V2 > 0.f ? R.V2 : 100.f); }
		break;
	}
	case EDLRedUltEffect::Hit_HealPerHit:
		UDLSkillCombat::ApplyHeal(ASC, Me, R.V1 * DLRedUltCompPrivate::LifeOf(Me), Ctx.Params.Flags);
		break;
	case EDLRedUltEffect::Hit_Execute:
		if (bAlive && !FDLRedUltRuntime::IsBoss(Target) && FDLRedUltRuntime::HealthFrac(Target) < R.V1)
		{
			TWeakObjectPtr<AActor> WT(Target);
			TWeakObjectPtr<UAbilitySystemComponent> WA(ASC);
			Later(0.f, [WT, WA]()
			{
				if (WT.IsValid() && WA.IsValid()) { FDLRedUltRuntime::DealFlat(WA.Get(), WT.Get(), DLRedUltCompPrivate::LifeOf(WT.Get()) * 20.f, TEXT("blood")); }
			});
			Special(TEXT("Execute"), Target->GetActorLocation(), 0.f);
		}
		break;
	case EDLRedUltEffect::Hit_DoubleBelow:
		if (bAlive && FDLRedUltRuntime::HealthFrac(Target) < R.V1)
		{
			const FDLSkillHitContext C = Ctx;
			TWeakObjectPtr<AActor> WT(Target);
			const float Frac = R.V2 > 0.f ? R.V2 : 1.f;
			Later(0.12f, [C, WT, Frac]() { if (AActor* T = WT.Get()) { FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), Frac); } });
		}
		break;
	case EDLRedUltEffect::Hit_FreezeBelow:
		if (bAlive && FDLRedUltRuntime::HealthFrac(Target) < R.V1)
		{
			FDLRedUltRuntime::ApplyStatusExact(Ctx, Target, R.Status.IsEmpty() ? FName(TEXT("Freeze")) : FName(*R.Status), 0.f, R.DurationSec, 100.f);
		}
		break;
	case EDLRedUltEffect::Hit_NoHeal:
		if (bAlive)
		{
			AddMark(Target, EDLRedUltEffect::Hit_NoHeal, R.DurationSec, 0.f, 0.f);
			if (UAbilitySystemComponent* TA = UDLSkillCombat::GetASC(Target))
			{
				TA->AddLooseGameplayTag(DLRedUltTags::Status_RedUlt_NoHeal);
				TWeakObjectPtr<UAbilitySystemComponent> WTA(TA);
				Later(R.DurationSec, [WTA]() { if (WTA.IsValid()) { WTA->RemoveLooseGameplayTag(DLRedUltTags::Status_RedUlt_NoHeal); } });
			}
		}
		break;
	case EDLRedUltEffect::Hit_SpreadDebuffs:
	{
		TArray<FName> Has;
		for (const FName& St : DLRedUltCompPrivate::KnownStatuses()) { if (DLRedUltCompPrivate::HasStatus(Target, St)) { Has.Add(St); } }
		if (Has.Num() == 0) { break; }
		TArray<AActor*> Found;
		UDLSkillCombat::GatherTargets(Me, Me, Target->GetActorLocation(), R.RadiusM * 100.f, Found);
		Found.Remove(Target);
		const FVector From = Target->GetActorLocation();
		Found.Sort([From](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From); });
		const int32 N = FMath::Min(Found.Num(), FMath::Max(1, FMath::RoundToInt(R.V1)));
		for (int32 i = 0; i < N; ++i)
		{
			for (const FName& St : Has) { UDLSkillCombat::ApplyStatus(Ctx, Found[i], St, 100.f); }
		}
		break;
	}
	case EDLRedUltEffect::Hit_SplitFirst:
		if (bFirstTarget)
		{
			TSet<TWeakObjectPtr<AActor>> Skip;
			Skip.Add(Target);
			const int32 N = FMath::Max(1, FMath::RoundToInt(R.V1));
			for (int32 i = 0; i < N; ++i)
			{
				AActor* T = NearestEnemy(Target->GetActorLocation(), R.RadiusM * 100.f, &Skip);
				if (!T) { break; }
				Skip.Add(T);
				FDLRedUltRuntime::HitWithFrac(Ctx, T, T->GetActorLocation(), R.V2);
			}
		}
		break;
	case EDLRedUltEffect::Hit_LinkShare:
		if (bAlive)
		{
			// One link group per cast.
			int32 Group = 0;
			for (const FMark& M : Marks) { if (M.Effect == EDLRedUltEffect::Hit_LinkShare && M.Until > Now() && CastHits.Contains(M.Enemy)) { Group = M.Group; break; } }
			if (Group == 0) { Group = NextMarkGroup++; }
			AddMark(Target, EDLRedUltEffect::Hit_LinkShare, R.DurationSec, R.V1, 0.f, Group);
		}
		break;
	case EDLRedUltEffect::Hit_Decoy:
		if (bFirstTarget) { Special(TEXT("Decoy"), Me->GetActorLocation(), R.DurationSec); }
		if (bAlive && !(R.V3 >= 1.f && FDLRedUltRuntime::IsBoss(Target)))
		{
			FDLRedUltRuntime::ApplyStatusExact(Ctx, Target, FName(*R.Status), 0.f, R.DurationSec, R.V2 > 0.f ? R.V2 : 100.f);
		}
		break;
	default: break;
	}
}

// ================================================================================================ kills

void UDLRedUltimateComponent::HandleKillEvent(const FGameplayEventData* Payload)
{
	if (!Payload || !GetOwner()->HasAuthority()) { return; }
	AActor* Victim = const_cast<AActor*>(Payload->Target.Get());
	if (!Victim) { return; }
	if (BountyMark.IsValid() && BountyMark.Get() == Victim)
	{
		BountyMark.Reset();
		if (UDLSkillComponent* Skills = GetSkills())
		{
			Skills->AddUltimateCharge(100.f);
			if (!GetUltimate().IsNone()) { Skills->ResetCooldown(GetUltimate()); }
		}
		Client_RedToast(NSLOCTEXT("DLRedUlt", "BountyClaimed", "Bounty claimed: ultimate ready."), true);
	}
	const FName Skill = UDLSkillCombat::SkillFromTags(Payload->InstigatorTags);
	if (!FDLRedUltRuntime::IsRedUltimate(Skill)) { return; }
	RefreshOwned(Skill);
	FDLSkillHitContext C;
	if (!MakeCtx(C)) { return; }
	UAbilitySystemComponent* ASC = C.SourceASC.Get();
	const FVector At = Victim->GetActorLocation();
	const float* Pre = PreHitFrac.Find(Victim);
	const float PreFrac = Pre ? *Pre : 1.f;
	const TArray<FOwnedRow> Rows = Owned;
	for (const FOwnedRow& O : Rows)
	{
		const FDLRedUltEffectRow& R = O.Row;
		switch (R.Effect)
		{
		case EDLRedUltEffect::Kill_RefundUlt: RefundUltimate(R.V1); break;
		case EDLRedUltEffect::Kill_RefundIfExecute: if (PreFrac < R.V2) { RefundUltimate(R.V1); } break;
		case EDLRedUltEffect::Kill_Burst:
			Later(0.f, [this, C, At, R]() { AreaExact(C, At, R.RadiusM * 100.f, R.V1, R.Status, R.DurationSec); });
			break;
		case EDLRedUltEffect::Kill_ExplodeIfStatus:
		{
			TArray<FName> Sts;
			FDLRedUltRuntime::SplitStatuses(R.Status, Sts);
			bool bHad = false;
			for (const FName& St : Sts) { bHad |= DLRedUltCompPrivate::HasStatus(Victim, St); }
			if (bHad) { Later(0.f, [this, C, At, R]() { Special(TEXT("Explode"), At, 0.f); FDLRedUltRuntime::HitArea(C, At, R.RadiusM * 100.f, R.V1); }); }
			break;
		}
		case EDLRedUltEffect::Kill_RaiseThrall:
			Special(TEXT("Thrall"), At, R.DurationSec);
			Repeating(1.f, FMath::Max(1, FMath::RoundToInt(R.DurationSec)), 1.f, [this, C, At, R](int32)
			{
				if (AActor* T = NearestEnemy(At, R.RadiusM * 100.f)) { FDLRedUltRuntime::HitWithFrac(C, T, T->GetActorLocation(), R.V1); }
			});
			break;
		case EDLRedUltEffect::Kill_StackDamage:
			if (ASC)
			{
				UDLGE_RedUltAttr::Apply(ASC, ASC, TEXT("PhysicalDamagePct"), R.V1, R.DurationSec);
				UDLGE_RedUltAttr::Apply(ASC, ASC, TEXT("SpellDamagePct"), R.V1, R.DurationSec);
			}
			break;
		case EDLRedUltEffect::Kill_BonusGold:
			if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(GetOwner()))
			{
				const UDLAttributeSet* VS = DLRedUltCompPrivate::SetOf(Victim);
				const int32 Lvl = VS ? FMath::Max(1, FMath::RoundToInt(VS->GetLevel())) : 1;
				Inv->AddGold(int64(FMath::RoundToInt(R.V1 * (100 + 10 * Lvl))), TEXT("RedUltimate"));
			}
			break;
		case EDLRedUltEffect::Kill_DropConsumable:
		{
			const TArray<FName>& Pool = UDLRedUltimateSettings::Get()->ConsumableDrops;
			if (Pool.Num() > 0 && FMath::FRand() * 100.f < R.V1)
			{
				if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(GetOwner())) { Inv->AddOrDrop(FDLInventoryEntry::MakeStack(Pool[FMath::RandRange(0, Pool.Num() - 1)], 1)); }
			}
			break;
		}
		case EDLRedUltEffect::Kill_DropStone:
			if (FMath::FRand() * 100.f < R.V1)
			{
				if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(GetOwner()))
				{
					Inv->AddOrDrop(FDLInventoryEntry::MakeStack(UDLCraftingSubsystem::GetStoneId(1), FMath::Max(1, FMath::RoundToInt(R.V2))));
				}
			}
			break;
		default: break;
		}
	}
}

// ================================================================================================ damage hooks

float UDLRedUltimateComponent::ModifyIncomingSelf(AActor* Attacker, float Damage, const FGameplayEffectSpec& Spec)
{
	if (Active.Num() == 0) { return 1.f; }
	AActor* Me = GetAvatar();
	UAbilitySystemComponent* ASC = GetASC();
	if (!Me || !ASC) { return 1.f; }
	const bool bEcho = DLRedUltCompPrivate::IsEcho(Spec);
	const float Dist = Attacker ? FVector::Dist(Attacker->GetActorLocation(), Me->GetActorLocation()) : 0.f;
	float Mult = 1.f;

	if (const FActive* A = FindActive(EDLRedUltEffect::After_ElementImmune))
	{
		if (DLRedUltCompPrivate::ElementOfSpec(Spec).ToString().Equals(A->Status, ESearchCase::IgnoreCase)) { return 0.f; }
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_Typhoon))
	{
		if (Attacker && Attacker != Me && Dist > A->V2 * 100.f) { return 0.f; } // deflected
	}
	if (FActive* A = FindActive(EDLRedUltEffect::Sig_SwapReflect); A && A->Charges > 0 && Attacker && Attacker != Me && !bEcho)
	{
		--A->Charges;
		const float Back = Damage * A->V2;
		TWeakObjectPtr<AActor> WAtt(Attacker);
		TWeakObjectPtr<UAbilitySystemComponent> WA(ASC);
		Later(0.f, [WAtt, WA, Back]() { if (WAtt.IsValid() && WA.IsValid()) { FDLRedUltRuntime::DealFlat(WA.Get(), WAtt.Get(), Back, TEXT("arcane")); } });
		if (A->Charges <= 0) { EndWindow(EDLRedUltEffect::Sig_SwapReflect); }
		return 0.f;
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_MoltenArmor))
	{
		Mult *= A->V1 > 0.f ? A->V1 : 1.f;
		if (Attacker && Attacker != Me && Dist <= A->V2 * 100.f && !A->Status.IsEmpty())
		{
			FDLSkillHitContext C;
			if (MakeCtx(C)) { FDLRedUltRuntime::ApplyStatusExact(C, Attacker, FName(*A->Status), 0.f, 0.f, 100.f); }
		}
	}
	for (const EDLRedUltEffect Dr : { EDLRedUltEffect::After_SelfDR, EDLRedUltEffect::Cast_TauntAndDR })
	{
		if (const FActive* A = FindActive(Dr)) { Mult *= FMath::Clamp(1.f - A->V1, 0.f, 1.f); }
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_Bastion))
	{
		if (FVector::Dist(Me->GetActorLocation(), A->Center) <= A->Radius) { Mult *= FMath::Clamp(1.f - A->V1, 0.f, 1.f); }
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::After_ReflectMelee); A && Attacker && Attacker != Me && !bEcho && Dist <= A->V2 * 100.f)
	{
		const float Back = Damage * A->V1;
		TWeakObjectPtr<AActor> WAtt(Attacker);
		TWeakObjectPtr<UAbilitySystemComponent> WA(ASC);
		Later(0.f, [WAtt, WA, Back]() { if (WAtt.IsValid() && WA.IsValid()) { FDLRedUltRuntime::DealFlat(WA.Get(), WAtt.Get(), Back, TEXT("poison")); } });
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_Chains); A && !bEcho)
	{
		TArray<TWeakObjectPtr<AActor>> Chained;
		const float T = Now();
		for (const FMark& M : Marks) { if (M.Effect == EDLRedUltEffect::Sig_Chains && M.Group == A->Charges && M.Until > T && M.Enemy.IsValid() && UDLSkillCombat::IsAlive(M.Enemy.Get())) { Chained.Add(M.Enemy); } }
		if (Chained.Num() > 0)
		{
			const float Moved = Damage * Mult * FMath::Clamp(A->V2, 0.f, 1.f);
			const float Each = Moved / Chained.Num();
			TWeakObjectPtr<UAbilitySystemComponent> WA(ASC);
			Later(0.f, [Chained, WA, Each]()
			{
				for (const TWeakObjectPtr<AActor>& W : Chained) { if (W.IsValid() && WA.IsValid()) { FDLRedUltRuntime::DealFlat(WA.Get(), W.Get(), Each, TEXT("earth")); } }
			});
			Mult *= 1.f - FMath::Clamp(A->V2, 0.f, 1.f);
		}
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::After_Rewind))
	{
		const UDLAttributeSet* S = ASC->GetSet<UDLAttributeSet>();
		if (S && (S->GetHealth() - Damage * Mult) / FMath::Max(1.f, S->GetLife()) < A->V2 && S->GetHealth() - Damage * Mult > 0.f)
		{
			Later(0.f, [this]()
			{
				UAbilitySystemComponent* A2 = GetASC();
				UDLAttributeSet* S2 = A2 ? const_cast<UDLAttributeSet*>(A2->GetSet<UDLAttributeSet>()) : nullptr;
				if (S2 && GetAvatar() && FindActive(EDLRedUltEffect::After_Rewind)) { DoRewind(GetAvatar(), *S2); }
			});
		}
	}
	return Mult;
}

float UDLRedUltimateComponent::ModifyIncomingAlly(AActor* Victim) const
{
	const AActor* Me = GetAvatar();
	if (!Victim || !Me) { return 1.f; }
	float Mult = 1.f;
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_Bastion))
	{
		if (FVector::Dist(Victim->GetActorLocation(), A->Center) <= A->Radius) { Mult *= FMath::Clamp(1.f - A->V1, 0.f, 1.f); }
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::After_AlliesBehindDR))
	{
		const FVector To = Victim->GetActorLocation() - Me->GetActorLocation();
		if (To.Size() <= A->Radius && FVector::DotProduct(Me->GetActorForwardVector(), To.GetSafeNormal2D()) < 0.f)
		{
			Mult *= FMath::Clamp(1.f - A->V1, 0.f, 1.f);
		}
	}
	return Mult;
}

bool UDLRedUltimateComponent::HasAllyAuras() const
{
	return FindActive(EDLRedUltEffect::Sig_Bastion) != nullptr || FindActive(EDLRedUltEffect::After_AlliesBehindDR) != nullptr;
}

float UDLRedUltimateComponent::ModifyIncomingEnemy(AActor* Victim, AActor* Attacker, float Damage, const FGameplayEffectSpec& Spec)
{
	const AActor* Me = GetAvatar();
	UAbilitySystemComponent* ASC = GetASC();
	if (!Victim || !Me || !ASC) { return 1.f; }
	const bool bEcho = DLRedUltCompPrivate::IsEcho(Spec);
	const float T = Now();
	float Mult = 1.f;
	for (const FMark& M : Marks)
	{
		if (M.Enemy.Get() != Victim || M.Until <= T) { continue; }
		switch (M.Effect)
		{
		case EDLRedUltEffect::Sig_Brand:
			if (DLRedUltCompPrivate::ElementOfSpec(Spec) == TEXT("fire")) { Mult *= 1.f + M.V1; }
			break;
		case EDLRedUltEffect::Cast_MarkTarget:
		{
			const bool bAny = M.V2 >= 1.f;
			const bool bFriendly = Attacker && (Attacker == Me || !UDLSkillCombat::IsHostile(Me, Attacker));
			if (bAny || bFriendly) { Mult *= 1.f + M.V1 / 100.f; }
			break;
		}
		default: break;
		}
	}
	// Linked damage (not for damage that is itself a share).
	if (!bEcho)
	{
		for (const FMark& M : Marks)
		{
			if (M.Effect != EDLRedUltEffect::Hit_LinkShare || M.Enemy.Get() != Victim || M.Until <= T) { continue; }
			TArray<TWeakObjectPtr<AActor>> Others;
			for (const FMark& O : Marks)
			{
				if (O.Effect == EDLRedUltEffect::Hit_LinkShare && O.Group == M.Group && O.Enemy.Get() != Victim && O.Until > T && O.Enemy.IsValid() && UDLSkillCombat::IsAlive(O.Enemy.Get())) { Others.Add(O.Enemy); }
			}
			if (Others.Num() > 0)
			{
				const float Each = Damage * Mult * M.V1 / Others.Num();
				TWeakObjectPtr<UAbilitySystemComponent> WA(ASC);
				Later(0.f, [Others, WA, Each]()
				{
					for (const TWeakObjectPtr<AActor>& W : Others) { if (W.IsValid() && WA.IsValid()) { FDLRedUltRuntime::DealFlat(WA.Get(), W.Get(), Each, TEXT("phys")); } }
				});
			}
			break;
		}
	}
	// Brand: a marked enemy that dies spreads its status.
	for (const FMark& M : Marks)
	{
		if (M.Effect != EDLRedUltEffect::Sig_Brand || M.Enemy.Get() != Victim || M.Until <= T) { continue; }
		const UDLAttributeSet* S = DLRedUltCompPrivate::SetOf(Victim);
		if (S && Damage * Mult >= S->GetHealth() + S->GetShield())
		{
			const FVector At = Victim->GetActorLocation();
			const float Rad = M.V2 * 100.f;
			const FString Status = M.Status;
			Later(0.f, [this, At, Rad, Status]()
			{
				FDLSkillHitContext C;
				if (!MakeCtx(C)) { return; }
				AActor* Av = GetAvatar();
				TArray<AActor*> Found;
				UDLSkillCombat::GatherTargets(Av, Av, At, Rad, Found);
				TArray<FName> Sts;
				FDLRedUltRuntime::SplitStatuses(Status, Sts);
				for (AActor* O : Found) { for (const FName& St : Sts) { UDLSkillCombat::ApplyStatus(C, O, St, 100.f); } }
				Special(TEXT("BrandSpread"), At, 0.f);
			});
		}
		break;
	}
	return Mult;
}

void UDLRedUltimateComponent::NoteOutgoing(AActor* Victim, float Damage, const FGameplayEffectSpec& Spec)
{
	if (Active.Num() == 0 || DLRedUltCompPrivate::IsEcho(Spec)) { return; }
	if (FActive* A = FindActive(EDLRedUltEffect::After_ArmorFromDamage); A && A->Charges == 1) { DamageDealtWindow += Damage; }
	const FActive* Av = FindActive(EDLRedUltEffect::Sig_Avatar);
	if (!Av || Spec.GetDynamicAssetTags().HasTag(DLAbilityTags::Damage_DoT)) { return; }
	const float T = Now();
	if (T - LastWaveTime < 0.25f) { return; }
	LastWaveTime = T;
	const float Frac = Av->V2;
	const float Cone = Av->V3 > 0.f ? Av->V3 : 90.f;
	const float Rad = Av->Radius > 0.f ? Av->Radius : 400.f;
	Later(0.f, [this, Frac, Cone, Rad]()
	{
		FDLSkillHitContext C;
		AActor* Me = GetAvatar();
		if (!Me || !MakeCtx(C)) { return; }
		C.Params.Element = TEXT("fire");
		FDLRedUltRuntime::HitArea(C, Me->GetActorLocation(), Rad, Frac, FString(), 0.f, Me->GetActorForwardVector(), Cone, false);
		Special(TEXT("FireWave"), Me->GetActorLocation(), 0.f);
	});
}

bool UDLRedUltimateComponent::BlocksHeal(const AActor* Target) const
{
	const float T = Now();
	for (const FMark& M : Marks) { if (M.Effect == EDLRedUltEffect::Hit_NoHeal && M.Enemy.Get() == Target && M.Until > T) { return true; } }
	return false;
}

// ================================================================================================ saves

bool UDLRedUltimateComponent::TrySaveSelf(AActor* Avatar, UDLAttributeSet& Set)
{
	if (Active.Num() == 0) { return false; }
	if (const FActive* A = FindActive(EDLRedUltEffect::Sig_PhoenixRebirth))
	{
		const float V1 = A->V1, V2 = A->V2, Rad = A->Radius;
		EndWindow(EDLRedUltEffect::Sig_PhoenixRebirth);
		Set.SetHealth(FMath::Max(1.f, Set.GetLife() * FMath::Clamp(V1, 0.01f, 1.f)));
		Special(TEXT("Phoenix"), Avatar->GetActorLocation(), 0.f);
		Client_RedToast(NSLOCTEXT("DLRedUlt", "Phoenix", "Phoenix Rebirth!"), true);
		Later(0.f, [this, V2, Rad]()
		{
			FDLSkillHitContext C;
			if (AActor* Me = GetAvatar(); Me && MakeCtx(C)) { FDLRedUltRuntime::HitArea(C, Me->GetActorLocation(), Rad > 0.f ? Rad : 600.f, V2, TEXT("Burn"), 100.f); }
		});
		return true;
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::After_Rewind))
	{
		if (DoRewind(Avatar, Set)) { return true; }
	}
	if (const FActive* A = FindActive(EDLRedUltEffect::After_CheatDeath); A && Now() >= LastStandReadyAt)
	{
		LastStandReadyAt = Now() + FMath::Max(1.f, A->V1);
		EndWindow(EDLRedUltEffect::After_CheatDeath);
		Set.SetHealth(1.f);
		Special(TEXT("LastStand"), Avatar->GetActorLocation(), 0.f);
		Client_RedToast(NSLOCTEXT("DLRedUlt", "LastStand", "The wall holds: 1 HP."), true);
		return true;
	}
	return false;
}

bool UDLRedUltimateComponent::TrySaveAlly(AActor* Ally, UDLAttributeSet& Set)
{
	FActive* A = FindActive(EDLRedUltEffect::After_AllyCheatDeath);
	const AActor* Me = GetAvatar();
	if (!A || !Me || !Ally || Ally == Me || A->Used.Contains(Ally)) { return false; }
	if (UDLSkillCombat::IsHostile(Me, Ally) || FVector::Dist(Me->GetActorLocation(), Ally->GetActorLocation()) > A->Radius) { return false; }
	A->Used.Add(Ally);
	Set.SetHealth(1.f);
	Special(TEXT("AllySaved"), Ally->GetActorLocation(), 0.f);
	return true;
}

void UDLRedUltimateComponent::SampleRewind()
{
	AActor* Me = GetAvatar();
	const UAbilitySystemComponent* ASC = GetASC();
	const UDLAttributeSet* S = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	if (!Me || !S || !FindActive(EDLRedUltEffect::After_Rewind))
	{
		if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(RewindTimer); }
		return;
	}
	FRewindSample& R = RewindHistory.AddDefaulted_GetRef();
	R.Time = Now();
	R.Location = Me->GetActorLocation();
	R.Rotation = Me->GetActorRotation();
	R.Health = S->GetHealth();
	const float Keep = 12.f;
	RewindHistory.RemoveAll([this, Keep](const FRewindSample& X) { return X.Time < Now() - Keep; });
}

bool UDLRedUltimateComponent::DoRewind(AActor* Avatar, UDLAttributeSet& Set)
{
	const FActive* A = FindActive(EDLRedUltEffect::After_Rewind);
	if (!A || !Avatar || RewindHistory.Num() == 0) { return false; }
	const float Want = Now() - FMath::Max(0.5f, A->V1);
	const FRewindSample* Best = &RewindHistory[0];
	for (const FRewindSample& S : RewindHistory) { if (S.Time <= Want) { Best = &S; } }
	const FVector Loc = Best->Location;
	const FRotator Rot = Best->Rotation;
	const float HP = FMath::Clamp(Best->Health, 1.f, Set.GetLife());
	EndWindow(EDLRedUltEffect::After_Rewind);
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(RewindTimer); }
	RewindHistory.Reset();
	Set.SetHealth(FMath::Max(Set.GetHealth(), HP));
	Special(TEXT("Rewind"), Avatar->GetActorLocation(), 0.f);
	Avatar->TeleportTo(Loc, Rot);
	Client_RedToast(NSLOCTEXT("DLRedUlt", "Rewind", "The dream rewinds."), true);
	return true;
}

void UDLRedUltimateComponent::HandleDodge()
{
	LastDodgeTime = Now();
	if (const FActive* A = FindActive(EDLRedUltEffect::After_DodgeCounter))
	{
		const float Frac = A->V1, Rad = A->Radius > 0.f ? A->Radius : 350.f;
		EndWindow(EDLRedUltEffect::After_DodgeCounter);
		Later(0.f, [this, Frac, Rad]()
		{
			FDLSkillHitContext C;
			if (AActor* Me = GetAvatar(); Me && MakeCtx(C))
			{
				FDLRedUltRuntime::HitArea(C, Me->GetActorLocation(), Rad, Frac);
				Special(TEXT("DodgeCounter"), Me->GetActorLocation(), 0.f);
			}
		});
	}
}

// ================================================================================================ RPCs + client

void UDLRedUltimateComponent::Client_RedToast_Implementation(const FText& Text, bool bHolder)
{
	OnRedUltToast.Broadcast(Text, bHolder);
}

void UDLRedUltimateComponent::Client_RefillDodges_Implementation()
{
	if (GetOwner()->HasAuthority()) { return; } // listen server already did it
	if (ACharacter* Ch = Cast<ACharacter>(GetAvatar()))
	{
		if (UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(Ch->GetCharacterMovement())) { Move->RefillDodgeCharges(); }
	}
}

void UDLRedUltimateComponent::Multicast_SetVanished_Implementation(bool bVanished)
{
	if (AActor* Av = GetAvatar()) { Av->SetActorHiddenInGame(bVanished); }
}

void UDLRedUltimateComponent::Multicast_AvatarScale_Implementation(float Scale, float Seconds)
{
	ACharacter* Ch = Cast<ACharacter>(GetAvatar());
	USkeletalMeshComponent* Mesh = Ch ? Ch->GetMesh() : nullptr;
	UWorld* W = GetWorld();
	if (!Mesh || !W) { return; }
	if (!bScaled) { OriginalMeshScale = Mesh->GetRelativeScale3D(); bScaled = true; }
	Mesh->SetRelativeScale3D(OriginalMeshScale * FMath::Clamp(Scale, 0.5f, 2.f));
	TWeakObjectPtr<USkeletalMeshComponent> WM(Mesh);
	W->GetTimerManager().SetTimer(ScaleTimer, FTimerDelegate::CreateWeakLambda(this, [this, WM]()
	{
		if (WM.IsValid()) { WM->SetRelativeScale3D(OriginalMeshScale); }
		bScaled = false;
	}), FMath::Max(0.1f, Seconds), false);
}

void UDLRedUltimateComponent::Client_StartReveal_Implementation(float Seconds, float Threshold, float RadiusM)
{
	RevealUntil = Now() + Seconds;
	RevealThreshold = Threshold;
	RevealRadiusCm = RadiusM * 100.f;
	if (UWorld* W = GetWorld()) { W->GetTimerManager().SetTimer(RevealTimer, this, &UDLRedUltimateComponent::RevealTick, 0.4f, true, 0.f); }
}

void UDLRedUltimateComponent::RevealTick()
{
	AActor* Me = GetAvatar();
	UWorld* W = GetWorld();
	if (!Me || !W || Now() > RevealUntil) { ClearReveal(); return; }
	const int32 Stencil = UDLRedUltimateSettings::Get()->RevealStencil;
	TSet<UPrimitiveComponent*> Want;
	for (TActorIterator<APawn> It(W); It; ++It)
	{
		APawn* P = *It;
		if (!P || P == Me || FVector::DistSquared(P->GetActorLocation(), Me->GetActorLocation()) > FMath::Square(RevealRadiusCm)) { continue; }
		if (!UDLSkillCombat::IsHostile(Me, P) || !UDLSkillCombat::IsAlive(P) || FDLRedUltRuntime::HealthFrac(P) >= RevealThreshold) { continue; }
		TInlineComponentArray<UPrimitiveComponent*> Prims(P);
		for (UPrimitiveComponent* C : Prims) { if (C && C->IsVisible() && C->IsA<USkeletalMeshComponent>()) { Want.Add(C); } }
	}
	for (int32 i = RevealedPrims.Num() - 1; i >= 0; --i)
	{
		UPrimitiveComponent* C = RevealedPrims[i].Get();
		if (!C) { RevealedPrims.RemoveAt(i); continue; }
		if (!Want.Contains(C)) { C->SetRenderCustomDepth(false); RevealedPrims.RemoveAt(i); }
	}
	for (UPrimitiveComponent* C : Want)
	{
		if (RevealedPrims.Contains(C)) { continue; }
		C->SetRenderCustomDepth(true);
		C->SetCustomDepthStencilValue(Stencil);
		RevealedPrims.Add(C);
	}
}

void UDLRedUltimateComponent::ClearReveal()
{
	for (const TWeakObjectPtr<UPrimitiveComponent>& W : RevealedPrims) { if (W.IsValid()) { W->SetRenderCustomDepth(false); } }
	RevealedPrims.Reset();
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(RevealTimer); }
}

void UDLRedUltimateComponent::ToggleOmenPanel()
{
	if (OmenPanel && OmenPanel->IsInViewport())
	{
		OmenPanel->RemoveFromParent();
		return;
	}
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	if (!OmenPanel) { OmenPanel = CreateWidget<UDLRedOmenWidget>(PC, UDLRedOmenWidget::StaticClass()); }
	if (OmenPanel)
	{
		OmenPanel->Bind(this);
		OmenPanel->AddToViewport(40);
	}
}

bool UDLRedUltimateComponent::IsOmenPanelOpen() const
{
	return OmenPanel && OmenPanel->IsInViewport();
}
