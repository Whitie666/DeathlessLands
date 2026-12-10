#include "Social/DLTitleComponent.h"
#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLHeroStatsComponent.h"

#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Breach/DLTown.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Online/DLPartyComponent.h"

#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialTitles, Log, All);

#define LOCTEXT_NAMESPACE "DLTitles"

namespace DLSocialTitlesPrivate
{
	constexpr float EvalSeconds = 0.5f;

	float TitleServerNow(const UWorld* W)
	{
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? float(GS->GetServerWorldTimeSeconds()) : (W ? W->GetTimeSeconds() : 0.f);
	}
}
using namespace DLSocialTitlesPrivate;

UDLTitleComponent::UDLTitleComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLTitleComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLTitleComponent, EquippedTitle);
	DOREPLIFETIME_CONDITION(UDLTitleComponent, OwnedTitles, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLTitleComponent, bBonusActive, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLTitleComponent, LastSwapServerTime, COND_OwnerOnly);
}

UDLTitleComponent* UDLTitleComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLTitleComponent* C = Actor->FindComponentByClass<UDLTitleComponent>()) { return C; }
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) { PS = Pawn->GetPlayerState(); }
		else if (const AController* C = Cast<AController>(Actor)) { PS = C->PlayerState; }
	}
	return PS ? PS->FindComponentByClass<UDLTitleComponent>() : nullptr;
}

UDLTitleComponent* UDLTitleComponent::GetLocal(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? FindFor(PC) : nullptr;
}

APlayerState* UDLTitleComponent::GetPlayerState() const { return Cast<APlayerState>(GetOwner()); }

UAbilitySystemComponent* UDLTitleComponent::GetASC() const
{
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner())) { return ASC; }
	const APlayerState* PS = GetPlayerState();
	return PS && PS->GetPawn() ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()) : nullptr;
}

void UDLTitleComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(EvalTimer, this, &UDLTitleComponent::EvaluateBonus, EvalSeconds, true);
	}
}

void UDLTitleComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().ClearTimer(EvalTimer);
		RemoveBonus();
	}
	Super::EndPlay(EndPlayReason);
}

// ============================================================================ queries

FText UDLTitleComponent::GetEquippedTitleText() const
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	const FDLTitleRow* R = D && !EquippedTitle.IsNone() ? D->GetTitle(EquippedTitle) : nullptr;
	return R ? R->Title : FText::GetEmpty();
}

FLinearColor UDLTitleComponent::GetEquippedTitleColor() const
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	const FDLTitleRow* R = D && !EquippedTitle.IsNone() ? D->GetTitle(EquippedTitle) : nullptr;
	return R ? DLSocial::TierColor(R->Tier) : FLinearColor::White;
}

float UDLTitleComponent::GetSwapCooldownRemaining() const
{
	const float CD = UDLSocialSettings::Get()->TitleSwapCooldownSeconds;
	return FMath::Max(0.f, LastSwapServerTime + CD - TitleServerNow(GetWorld()));
}

TArray<FDLTitleView> UDLTitleComponent::GetTitleViews(FName Category, bool bOwnedOnly) const
{
	TArray<FDLTitleView> Out;
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	if (!D) { return Out; }
	const UDLHeroStatsComponent* Stats = UDLHeroStatsComponent::FindFor(GetOwner());
	for (const FName& Id : D->GetAllTitleIds())
	{
		const FDLTitleRow* R = D->GetTitle(Id);
		if (!R || (!Category.IsNone() && R->Category != Category)) { continue; }
		const bool bOwned = OwnedTitles.Contains(Id);
		if (bOwnedOnly && !bOwned) { continue; }
		FDLTitleView& V = Out.AddDefaulted_GetRef();
		V.TitleId = Id;
		V.Row = *R;
		V.bOwned = bOwned;
		V.bEquipped = EquippedTitle == Id;
		V.Progress = Stats && !R->ProgressStat.IsNone() ? FMath::Min(Stats->GetStat(R->ProgressStat), R->ProgressTarget) : 0;
	}
	// Equipped first, then owned, then by tier (Legendary first) and name.
	Out.StableSort([](const FDLTitleView& A, const FDLTitleView& B)
	{
		if (A.bEquipped != B.bEquipped) { return A.bEquipped; }
		if (A.bOwned != B.bOwned) { return A.bOwned; }
		if (A.Row.Tier != B.Row.Tier) { return uint8(A.Row.Tier) > uint8(B.Row.Tier); }
		return A.Row.Title.CompareTo(B.Row.Title) < 0;
	});
	return Out;
}

// ============================================================================ grants

bool UDLTitleComponent::GrantTitle(FName TitleId)
{
	if (!GetOwner()->HasAuthority() || TitleId.IsNone() || OwnedTitles.Contains(TitleId)) { return false; }
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	if (!D || !D->GetTitle(TitleId))
	{
		UE_LOG(LogDLSocialTitles, Warning, TEXT("GrantTitle: unknown title %s"), *TitleId.ToString());
		return false;
	}
	OwnedTitles.Add(TitleId);
	Client_TitleGranted(TitleId);
	return true;
}

void UDLTitleComponent::GrantTitlesForAchievement(FName AchievementId)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	if (const TArray<FName>* Titles = D ? D->GetTitlesForAchievement(AchievementId) : nullptr)
	{
		for (const FName& T : *Titles) { GrantTitle(T); }
	}
}

bool UDLTitleComponent::GrantTitleByDisplayName(const FString& TitleText)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	if (!D) { return false; }
	FString Clean = TitleText;
	int32 Paren = INDEX_NONE;
	if (Clean.FindChar(TEXT('('), Paren)) { Clean = Clean.Left(Paren); }
	Clean.TrimStartAndEndInline();
	for (const FName& Id : D->GetAllTitleIds())
	{
		const FDLTitleRow* R = D->GetTitle(Id);
		if (R && R->Title.ToString().Equals(Clean, ESearchCase::IgnoreCase)) { return GrantTitle(Id); }
	}
	return false;
}

void UDLTitleComponent::GrantLegacyTitles(const TArray<FName>& TitleIds)
{
	for (const FName& T : TitleIds) { GrantTitle(T); }
}

void UDLTitleComponent::ResetAll()
{
	if (!GetOwner()->HasAuthority()) { return; }
	RemoveBonus();
	OwnedTitles.Reset();
	SetEquipped(NAME_None);
	LastSwapServerTime = -1000.f;
}

void UDLTitleComponent::Client_TitleGranted_Implementation(FName TitleId)
{
	OnTitleGranted.Broadcast(TitleId);
}

// ============================================================================ equip

void UDLTitleComponent::Server_Equip_Implementation(FName TitleId)
{
	auto Fail = [this, TitleId](const FText& Reason) { Client_EquipFailed(TitleId, Reason); };

	if (TitleId == EquippedTitle) { return; }
	if (!TitleId.IsNone() && !OwnedTitles.Contains(TitleId)) { Fail(LOCTEXT("NotOwned", "You haven't earned that title.")); return; }
	if (GetSwapCooldownRemaining() > 0.f) { Fail(LOCTEXT("Cooldown", "You changed titles a moment ago.")); return; }
	if (const UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat)) { Fail(LOCTEXT("InCombat", "Can't change titles in combat.")); return; }
	}
	LastSwapServerTime = TitleServerNow(GetWorld());
	SetEquipped(TitleId);
}

void UDLTitleComponent::Client_EquipFailed_Implementation(FName TitleId, const FText& Reason)
{
	OnEquipFailed.Broadcast(TitleId, Reason);
}

void UDLTitleComponent::SetEquipped(FName TitleId)
{
	const FName Old = EquippedTitle;
	if (Old == TitleId) { return; }
	RemoveBonus();
	EquippedTitle = TitleId;
	EvaluateBonus();
	OnTitleChanged.Broadcast(EquippedTitle, Old); // server / listen host
}

void UDLTitleComponent::OnRep_Equipped(FName OldTitle)
{
	OnTitleChanged.Broadcast(EquippedTitle, OldTitle);
}

FDLTitleSaveData UDLTitleComponent::ExportSave() const
{
	FDLTitleSaveData D;
	D.Owned = OwnedTitles;
	D.Equipped = EquippedTitle;
	return D;
}

void UDLTitleComponent::ImportSave(const FDLTitleSaveData& Data)
{
	RemoveBonus();
	OwnedTitles = Data.Owned;
	EquippedTitle = NAME_None;
	SetEquipped(OwnedTitles.Contains(Data.Equipped) ? Data.Equipped : NAME_None);
}

// ============================================================================ bonus

bool UDLTitleComponent::IsConditionMet(EDLTitleCondition Condition) const
{
	if (Condition == EDLTitleCondition::Always) { return true; }
	const APlayerState* PS = GetPlayerState();
	const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	const UAbilitySystemComponent* ASC = GetASC();
	if (!Pawn || !ASC) { return false; }
	const UDLSocialSettings* S = UDLSocialSettings::Get();

	switch (Condition)
	{
	case EDLTitleCondition::OutOfCombat: return !ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
	case EDLTitleCondition::InCombat:    return ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
	case EDLTitleCondition::LowLife:
	{
		const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
		return Set && Set->GetLife() > 0.f && Set->GetHealth() / Set->GetLife() < S->LowLifeFraction;
	}
	case EDLTitleCondition::InTown:
	{
		if (const UDLWorldDirectorSubsystem* Dir = UDLWorldDirectorSubsystem::Get(this))
		{
			const FVector Loc = Pawn->GetActorLocation();
			for (const TWeakObjectPtr<ADLTown>& T : Dir->GetTowns())
			{
				if (T.IsValid() && T->IsInside(Loc)) { return true; }
			}
		}
		return false;
	}
	case EDLTitleCondition::AllyNear:
	{
		const UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
		if (!Parties) { return false; }
		const float R2 = FMath::Square(S->AllyNearRadius_m * 100.f);
		for (APlayerState* Other : Parties->GetGroupMembers(const_cast<APlayerState*>(PS), true))
		{
			const APawn* OP = Other && Other != PS ? Other->GetPawn() : nullptr;
			if (OP && FVector::DistSquared(OP->GetActorLocation(), Pawn->GetActorLocation()) <= R2) { return true; }
		}
		return false;
	}
	default: return true;
	}
}

void UDLTitleComponent::EvaluateBonus()
{
	if (!GetOwner()->HasAuthority()) { return; }
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	const FDLTitleRow* Row = D && !EquippedTitle.IsNone() ? D->GetTitle(EquippedTitle) : nullptr;
	const bool bWant = Row && !Row->bLegacy && IsConditionMet(Row->ActiveWhen);

	// The ASC can change when the pawn respawns, so re-apply if it moved.
	if (BonusHandle.IsValid() && BonusASC.Get() != GetASC()) { RemoveBonus(); }
	if (bWant && !BonusHandle.IsValid()) { ApplyBonus(*Row); }
	else if (!bWant && BonusHandle.IsValid()) { RemoveBonus(); }
	bBonusActive = BonusHandle.IsValid();
}

void UDLTitleComponent::ApplyBonus(const FDLTitleRow& Row)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return; }
	TSubclassOf<UGameplayEffect> GE = UDLSocialSettings::Get()->TitleBonusEffect.LoadSynchronous();
	if (!GE) { GE = UDLGE_CardAttributes::StaticClass(); }
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
	if (!Spec.IsValid()) { return; }
	// Same convention as the abilities pack card effect: Life, Mana, ManaRegen, LifeRegen, Defense and WeaponDamage
	// are % of base (Data.AttrPct, a fraction: "+4% Max Life"), everything else is added as points (Data.Attr).
	// FillSpec writes neutral values for every other SetByCaller (Additive 0, MultiplyAdditive 1 + fraction).
	static const TSet<FName> PctOfBaseAttrs = { TEXT("Life"), TEXT("Mana"), TEXT("ManaRegen"), TEXT("LifeRegen"), TEXT("Defense"), TEXT("WeaponDamage") };
	TMap<FName, float> Sum;
	auto Add = [&Sum](FName Attr, float Value)
	{
		if (Attr.IsNone() || FMath::IsNearlyZero(Value)) { return; }
		const bool bPct = PctOfBaseAttrs.Contains(Attr);
		const FName Key(*(FString(bPct ? TEXT("Data.AttrPct.") : TEXT("Data.Attr.")) + Attr.ToString()));
		Sum.FindOrAdd(Key) += bPct ? Value / 100.f : Value;
	};
	Add(Row.BonusAttr1, Row.BonusValue1);
	Add(Row.BonusAttr2, Row.BonusValue2);
	Add(Row.BonusAttr3, Row.BonusValue3);
	UDLGE_CardAttributes::FillSpec(*Spec.Data.Get(), Sum);
	if (Row.BonusTag.IsValid()) { Spec.Data->DynamicGrantedTags.AddTag(Row.BonusTag); }
	BonusHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	BonusASC = ASC;
}

void UDLTitleComponent::RemoveBonus()
{
	if (BonusHandle.IsValid())
	{
		if (UAbilitySystemComponent* ASC = BonusASC.Get()) { ASC->RemoveActiveGameplayEffect(BonusHandle); }
	}
	BonusHandle = FActiveGameplayEffectHandle();
	BonusASC.Reset();
	bBonusActive = false;
}

#undef LOCTEXT_NAMESPACE
