#include "Traversal/DLGliderComponent.h"
#include "Traversal/DLTraversalInputContexts.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLTraversalWorld.h"
#include "Traversal/DLFallDamageComponent.h"
#include "Abilities/DLAttributeSet.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "GameplayEffect.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UDLGliderComponent::UDLGliderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLGliderComponent* UDLGliderComponent::FindFor(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UDLGliderComponent>() : nullptr;
}

UDLTraversalMovementComponent* UDLGliderComponent::GetMove() const
{
	const ACharacter* C = Cast<ACharacter>(GetOwner());
	return C ? Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement()) : nullptr;
}

void UDLGliderComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLGliderComponent, bHasGlider);
	DOREPLIFETIME(UDLGliderComponent, SkinId);
	DOREPLIFETIME(UDLGliderComponent, Upgrades);
	DOREPLIFETIME_CONDITION(UDLGliderComponent, DiveStrikeKills, COND_OwnerOnly);
}

void UDLGliderComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UDLTraversalMovementComponent* Move = GetMove())
	{
		Move->OnGlideStateChanged.AddDynamic(this, &UDLGliderComponent::OnGlideStateChanged);
	}
	if (GetOwner()->HasAuthority())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
		{
			DamageEventHandle = ASC->GenericGameplayEventCallbacks.FindOrAdd(DLTraversalTags::Event_DamageTaken)
				.AddUObject(this, &UDLGliderComponent::OnDamageEvent);
			// UDLAttributeSet sends Event.Traversal.DamageTaken on real damage; the Health watcher is a fallback for
			// health loss that skips that path. A hit seen by both folds the glider once (the second ApplyGliderHit only
			// refreshes the deploy lock, since the hero is no longer gliding).
			HealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetHealthAttribute())
				.AddUObject(this, &UDLGliderComponent::OnHealthChanged);
		}
		GetWorld()->GetTimerManager().SetTimer(LightningTickTimer, this, &UDLGliderComponent::LightningTick, 1.f, true, 1.f);
	}
	RecalcUpgrades();
	RefreshVisuals();
	UDLTraversalInputContextComponent::EnsureFor(GetOwner()); // R5: IMC_Glider / IMC_Swim on the local hero
}

void UDLGliderComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LightningTickTimer);
		World->GetTimerManager().ClearTimer(LightningStrikeTimer);
	}
	if (UDLTraversalMovementComponent* Move = GetMove())
	{
		Move->OnGlideStateChanged.RemoveDynamic(this, &UDLGliderComponent::OnGlideStateChanged);
	}
	if (DamageEventHandle.IsValid())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
		{
			if (FGameplayEventMulticastDelegate* D = ASC->GenericGameplayEventCallbacks.Find(DLTraversalTags::Event_DamageTaken))
			{
				D->Remove(DamageEventHandle);
			}
		}
		DamageEventHandle.Reset();
	}
	if (HealthChangedHandle.IsValid())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
		{
			ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetHealthAttribute()).Remove(HealthChangedHandle);
		}
		HealthChangedHandle.Reset();
	}
	ApplyGlidingEffect(false);
	Super::EndPlay(Reason);
}

// ============================================================================ Ownership

void UDLGliderComponent::ServerGrantGlider(FName Skin)
{
	if (!GetOwner()->HasAuthority()) return;
	bHasGlider = true;
	SkinId = Skin.IsNone() ? UDLTraversalSettings::Get()->DefaultGliderSkin : Skin;
	OnRep_Glider();
	OnGliderGranted.Broadcast();
}

void UDLGliderComponent::ServerRemoveGlider()
{
	if (!GetOwner()->HasAuthority()) return;
	bHasGlider = false;
	Upgrades.Reset();
	if (UDLTraversalMovementComponent* Move = GetMove())
	{
		Move->ForceFold(false);
	}
	OnRep_Glider();
}

bool UDLGliderComponent::ServerAddUpgrade(FName UpgradeId)
{
	if (!GetOwner()->HasAuthority() || Upgrades.Contains(UpgradeId)) return false;
	const UDataTable* T = UDLTraversalSettings::Get()->GliderUpgradeTable.LoadSynchronous();
	const FDLGliderUpgradeRow* Row = T ? T->FindRow<FDLGliderUpgradeRow>(UpgradeId, TEXT("GliderUpgrade"), false) : nullptr;
	if (!Row) return false;
	Upgrades.Add(UpgradeId);
	if (!Row->SkinId.IsNone()) SkinId = Row->SkinId;
	OnRep_Glider();
	return true;
}

void UDLGliderComponent::ServerSetSkin(FName InSkin)
{
	if (!GetOwner()->HasAuthority()) return;
	SkinId = InSkin;
	OnRep_Glider();
}

void UDLGliderComponent::ServerAddDiveStrikeKill()
{
	if (GetOwner()->HasAuthority()) ++DiveStrikeKills;
}

FDLGliderSaveData UDLGliderComponent::GetSaveData() const
{
	FDLGliderSaveData D;
	D.bHasGlider = bHasGlider;
	D.Skin = SkinId;
	D.Upgrades = Upgrades;
	D.LaunchSpotsUsed = LaunchSpotsUsed;
	D.DiveStrikeKills = DiveStrikeKills;
	return D;
}

void UDLGliderComponent::LoadSaveData(const FDLGliderSaveData& Data)
{
	if (!GetOwner()->HasAuthority()) return;
	bHasGlider = Data.bHasGlider;
	SkinId = Data.Skin;
	Upgrades = Data.Upgrades;
	LaunchSpotsUsed = Data.LaunchSpotsUsed;
	DiveStrikeKills = Data.DiveStrikeKills;
	OnRep_Glider();
}

void UDLGliderComponent::OnRep_Glider()
{
	RecalcUpgrades();
	RefreshVisuals();
}

void UDLGliderComponent::RecalcUpgrades()
{
	CachedSpeedMult = CachedTurnMult = CachedStaminaMult = 1.f;
	bCachedLightHitsNoFold = false;
	const UDataTable* T = UDLTraversalSettings::Get()->GliderUpgradeTable.LoadSynchronous();
	if (!T) return;
	for (const FName& Id : Upgrades)
	{
		if (const FDLGliderUpgradeRow* Row = T->FindRow<FDLGliderUpgradeRow>(Id, TEXT("GliderUpgrade"), false))
		{
			CachedSpeedMult *= Row->SpeedMult;
			CachedTurnMult *= Row->TurnMult;
			CachedStaminaMult *= Row->StaminaDrainMult;
			bCachedLightHitsNoFold |= Row->LightHitsNoFold;
		}
	}
}

// ============================================================================ Visuals (not on dedicated servers)

void UDLGliderComponent::RefreshVisuals()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	ACharacter* C = Cast<ACharacter>(GetOwner());
	if (!C || !C->GetMesh()) return;
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();

	if (!bHasGlider)
	{
		if (GliderMesh) { GliderMesh->DestroyComponent(); GliderMesh = nullptr; }
		if (GliderExtraMesh) { GliderExtraMesh->DestroyComponent(); GliderExtraMesh = nullptr; }
		return;
	}

	if (!GliderMesh)
	{
		GliderMesh = NewObject<USkeletalMeshComponent>(C, TEXT("GliderMesh"));
		GliderMesh->SetupAttachment(C->GetMesh(), S->GliderBackSocket);
		GliderMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GliderMesh->SetGenerateOverlapEvents(false);
		GliderMesh->bReceivesDecals = false;
		GliderMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		GliderMesh->SetSkeletalMesh(S->GliderMesh.LoadSynchronous());
		GliderMesh->RegisterComponent();
	}

	// Skin: material swap on the M_Silk / M_Wood slots
	if (const UDataTable* SkinT = S->GliderSkinTable.LoadSynchronous())
	{
		if (const FDLGliderSkinRow* Skin = SkinT->FindRow<FDLGliderSkinRow>(SkinId, TEXT("GliderSkin"), false))
		{
			if (UMaterialInterface* Silk = Skin->SilkMaterial.LoadSynchronous())
			{
				const int32 Idx = GliderMesh->GetMaterialIndex(TEXT("M_Silk"));
				if (Idx != INDEX_NONE) GliderMesh->SetMaterial(Idx, Silk);
			}
			if (UMaterialInterface* Wood = Skin->WoodMaterial.LoadSynchronous())
			{
				for (const TCHAR* Slot : { TEXT("M_Wood"), TEXT("M_WoodDark") })
				{
					const int32 Idx = GliderMesh->GetMaterialIndex(Slot);
					if (Idx != INDEX_NONE) GliderMesh->SetMaterial(Idx, Wood);
				}
			}
		}
	}

	// Harpy Vanes add-on: extra mesh following the glider's pose
	USkeletalMesh* Extra = nullptr;
	if (const UDataTable* UpT = S->GliderUpgradeTable.LoadSynchronous())
	{
		for (const FName& Id : Upgrades)
		{
			if (const FDLGliderUpgradeRow* Row = UpT->FindRow<FDLGliderUpgradeRow>(Id, TEXT("GliderUpgrade"), false))
			{
				if (!Row->ExtraMesh.IsNull()) Extra = Row->ExtraMesh.LoadSynchronous();
			}
		}
	}
	if (Extra && !GliderExtraMesh)
	{
		GliderExtraMesh = NewObject<USkeletalMeshComponent>(C, TEXT("GliderExtraMesh"));
		GliderExtraMesh->SetupAttachment(GliderMesh);
		GliderExtraMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GliderExtraMesh->SetSkeletalMesh(Extra);
		GliderExtraMesh->RegisterComponent();
		GliderExtraMesh->SetLeaderPoseComponent(GliderMesh);
	}

	const UDLTraversalMovementComponent* Move = GetMove();
	const bool bGliding = Move && Move->IsGliding();
	GliderMesh->SetVisibility(bGliding || !S->bHideGliderWhenFolded, true);
	if (!bGliding)
	{
		if (UAnimSequenceBase* Folded = S->GliderFoldedAnim.LoadSynchronous())
		{
			GliderMesh->PlayAnimation(Folded, true);
		}
	}
}

void UDLGliderComponent::PlayGliderAnim(bool bOpen)
{
	if (!GliderMesh) return;
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();
	GliderMesh->SetVisibility(bOpen || !S->bHideGliderWhenFolded, true);

	UAnimSequenceBase* First = bOpen ? S->GliderDeployAnim.LoadSynchronous() : S->GliderFoldAnim.LoadSynchronous();
	UAnimSequenceBase* Then = bOpen ? S->GliderFlutterAnim.LoadSynchronous() : S->GliderFoldedAnim.LoadSynchronous();
	if (First)
	{
		GliderMesh->PlayAnimation(First, false);
		if (Then)
		{
			TWeakObjectPtr<USkeletalMeshComponent> WeakMesh = GliderMesh;
			TWeakObjectPtr<UDLGliderComponent> WeakThis = this;
			FTimerHandle H;
			GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WeakMesh, WeakThis, Then, bOpen]()
			{
				const UDLTraversalMovementComponent* Move = WeakThis.IsValid() ? WeakThis->GetMove() : nullptr;
				if (WeakMesh.IsValid() && Move && Move->IsGliding() == bOpen)
				{
					WeakMesh->PlayAnimation(Then, true);
					if (!bOpen && UDLTraversalSettings::Get()->bHideGliderWhenFolded) WeakMesh->SetVisibility(false, true);
				}
			}), FMath::Max(0.05f, First->GetPlayLength()), false);
		}
	}
	else if (Then)
	{
		GliderMesh->PlayAnimation(Then, true);
	}
}

// ============================================================================ Glide events

void UDLGliderComponent::OnGlideStateChanged(bool bGliding)
{
	PlayGliderAnim(bGliding);
	if (GetOwner()->HasAuthority())
	{
		ApplyGlidingEffect(bGliding);
		if (!bGliding)
		{
			NextLightningIn = -1.f;
			GetWorld()->GetTimerManager().ClearTimer(LightningStrikeTimer);
		}
	}
}

void UDLGliderComponent::HandleGlideStarted()
{
	if (!GetOwner()->HasAuthority()) return;
	if (const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this))
	{
		const FName Spot = Sub->FindLaunchSpot(GetOwner()->GetActorLocation());
		if (!Spot.IsNone())
		{
			LaunchSpotsUsed.AddUnique(Spot);
			OnLaunchedFromSpot.Broadcast(Spot);
		}
	}
}

void UDLGliderComponent::HandleGlideEnded(float Distance_m)
{
	if (GetOwner()->HasAuthority())
	{
		OnGlideFinished.Broadcast(Distance_m);
	}
}

void UDLGliderComponent::ApplyGlidingEffect(bool bOn)
{
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!ASC) return;
	if (!bOn)
	{
		if (GlidingEffectHandle.IsValid())
		{
			ASC->RemoveActiveGameplayEffect(GlidingEffectHandle);
			GlidingEffectHandle.Invalidate();
		}
		return;
	}
	if (GlidingEffectHandle.IsValid()) return;
	if (TSubclassOf<UGameplayEffect> Cls = UDLTraversalSettings::Get()->GlidingEffect.LoadSynchronous())
	{
		FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Cls, 1.f, Ctx);
		if (Spec.IsValid())
		{
			GlidingEffectHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		}
	}
}

// ============================================================================ Damage folds the glider

void UDLGliderComponent::OnDamageEvent(const FGameplayEventData* Payload)
{
	NotifyDamageTaken(Payload && Payload->EventMagnitude >= 1.f);
}

void UDLGliderComponent::OnHealthChanged(const FOnAttributeChangeData& Data)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Data.NewValue >= Data.OldValue)
	{
		return;
	}
	const UDLTraversalMovementComponent* Move = GetMove();
	if (!Move || !Move->IsGliding())
	{
		return; // only a hit in flight folds it (fall damage on landing must not lock the next deploy)
	}
	// Heavy (folded until landing) when one hit takes a quarter of max life or more (guess; knockback is not visible here).
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	const float MaxLife = ASC ? ASC->GetNumericAttribute(UDLAttributeSet::GetLifeAttribute()) : 0.f;
	const bool bHeavy = MaxLife > 0.f && (Data.OldValue - Data.NewValue) >= MaxLife * 0.25f;
	NotifyDamageTaken(bHeavy);
}

void UDLGliderComponent::NotifyDamageTaken(bool bHeavy)
{
	if (!GetOwner()->HasAuthority()) return;
	if (UDLTraversalMovementComponent* Move = GetMove())
	{
		Move->ApplyGliderHit(bHeavy, bCachedLightHitsNoFold);
	}
}

// ============================================================================ Storm lightning (server)

void UDLGliderComponent::QuestTick()
{
	const FName QuestId = UDLTraversalSettings::Get()->GliderUnlockQuest;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerState* PS = Pawn ? Pawn->GetPlayerState() : nullptr;
	UDLQuestComponent* Quests = PS ? UDLQuestComponent::FindFor(PS) : nullptr;
	if (QuestId.IsNone() || !Quests)
	{
		return;
	}
	UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(GetOwner());

	// Completed: the glider is yours (quest reward Feature_Glider).
	if (Quests->IsQuestCompleted(QuestId))
	{
		bQuestLoan = false;
		if (!bHasGlider)
		{
			ServerGrantGlider(NAME_None);
		}
		if (bQuestCharmGiven)
		{
			bQuestCharmGiven = false;
			if (Fall) { Fall->SetLethalFallCharges(0); }
		}
		return;
	}

	const FDLQuestProgress* Prog = Quests->FindProgress(QuestId);
	const bool bActive = Prog && (Prog->State == EDLQuestState::Active || Prog->State == EDLQuestState::ReadyToTurnIn);

	// Featherfall Charm: one lethal fall forgiven while the quest runs (quest text), removed when it ends.
	if (bActive && !bQuestCharmGiven)
	{
		bQuestCharmGiven = true;
		if (Fall) { Fall->SetLethalFallCharges(1); }
	}
	else if (!bActive && bQuestCharmGiven)
	{
		bQuestCharmGiven = false;
		if (Fall) { Fall->SetLethalFallCharges(0); }
	}

	// The quest itself asks for a glide and Dive Strike kills, so Pell lends the glider from its first Glide objective.
	bool bFlightStep = false;
	if (bActive)
	{
		if (const UDLQuestDatabase* QuestDB = UDLQuestDatabase::Get(this))
		{
			for (int32 StepIdx = 0; StepIdx <= Prog->Step; ++StepIdx)
			{
				const FQuestObjective* Obj = QuestDB->FindObjective(QuestId, StepIdx);
				if (Obj && Obj->Type == FName(TEXT("Glide")))
				{
					bFlightStep = true;
					break;
				}
			}
		}
	}
	if (bFlightStep && !bHasGlider)
	{
		bQuestLoan = true;
		ServerGrantGlider(NAME_None);
	}
	else if (!bActive && bQuestLoan)
	{
		bQuestLoan = false; // abandoned (or reset) before the end: the loan goes back to Pell
		if (bHasGlider)
		{
			ServerRemoveGlider();
		}
	}
}

void UDLGliderComponent::LightningTick()
{
	QuestTick();

	UDLTraversalMovementComponent* Move = GetMove();
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!Move || !Env || !Move->IsGliding())
	{
		NextLightningIn = -1.f;
		return;
	}
	const FDLGliderFlightRow* F = nullptr;
	if (const UDataTable* T = UDLTraversalSettings::Get()->GliderFlightTable.LoadSynchronous())
	{
		F = T->FindRow<FDLGliderFlightRow>(UDLTraversalSettings::Get()->GliderFlightRow, TEXT("Lightning"), false);
	}
	static const FDLGliderFlightRow Default;
	if (!F) F = &Default;

	const bool bStorm = FDLTraversalUtil::ListContains(F->StormWeathers, Env->GetWeatherAt(GetOwner()->GetActorLocation()));
	const bool bHigh = Move->GetHeightAboveGround_m() >= F->LightningMinHeight_m && Move->GetHeightAboveGround_m() < 999.f;
	if (!bStorm || !bHigh)
	{
		NextLightningIn = -1.f;
		return;
	}
	if (NextLightningIn < 0.f)
	{
		NextLightningIn = FMath::FRandRange(F->LightningMinInterval_s, F->LightningMaxInterval_s);
	}
	NextLightningIn -= 1.f;
	if (NextLightningIn <= 0.f && !GetWorld()->GetTimerManager().IsTimerActive(LightningStrikeTimer))
	{
		MulticastLightningWarning();
		GetWorld()->GetTimerManager().SetTimer(LightningStrikeTimer, this, &UDLGliderComponent::LightningStrike, F->LightningWarning_s, false);
	}
}

void UDLGliderComponent::LightningStrike()
{
	NextLightningIn = -1.f;
	UDLTraversalMovementComponent* Move = GetMove();
	const UDataTable* T = UDLTraversalSettings::Get()->GliderFlightTable.LoadSynchronous();
	const FDLGliderFlightRow* F = T ? T->FindRow<FDLGliderFlightRow>(UDLTraversalSettings::Get()->GliderFlightRow, TEXT("Lightning"), false) : nullptr;
	const float MinH = F ? F->LightningMinHeight_m : 40.f;
	const float Pct = (F ? F->LightningMaxHPPct : 60.f) / 100.f;
	if (!Move || !Move->IsGliding() || Move->GetHeightAboveGround_m() < MinH)
	{
		return; // dived below 40 m in time: dodged it
	}
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
	{
		if (TSubclassOf<UGameplayEffect> Cls = UDLTraversalSettings::Get()->LightningEffect.LoadSynchronous())
		{
			FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Cls, 1.f, Ctx);
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DLTraversalTags::Data_LightningPct, Pct);
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
		}
	}
	MulticastLightningStrike(GetOwner()->GetActorLocation());
	Move->ForceFold(true); // heavy hit: folded until you land
}

void UDLGliderComponent::MulticastLightningWarning_Implementation()
{
	OnLightningWarning.Broadcast();
	if (GetNetMode() == NM_DedicatedServer || !GliderMesh) return;
	if (UNiagaraSystem* FX = UDLTraversalSettings::Get()->LightningWarningFX.LoadSynchronous())
	{
		if (WarningFX) WarningFX->DestroyComponent();
		WarningFX = UNiagaraFunctionLibrary::SpawnSystemAttached(FX, GliderMesh, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, true);
	}
}

void UDLGliderComponent::MulticastLightningStrike_Implementation(FVector Location)
{
	if (WarningFX) { WarningFX->DestroyComponent(); WarningFX = nullptr; }
	if (GetNetMode() == NM_DedicatedServer) return;
	if (UNiagaraSystem* FX = UDLTraversalSettings::Get()->LightningStrikeFX.LoadSynchronous())
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FX, Location);
	}
}
