// Titles: earned through achievements, owned by the hero who earned them (lost on permadeath), one equipped at a
// time, and only the equipped title gives its bonus (UMG_spec.md 4b). Legacy titles come from account achievements:
// every new hero of that account owns them, and they are cosmetic only.
// Add ONE to the PlayerState. The equipped title replicates to everyone (nameplates, inspect, boards).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "Social/DLSocialTypes.h"
#include "DLTitleComponent.generated.h"

class APlayerState;
class APawn;
class UAbilitySystemComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnTitleChanged, FName, NewTitle, FName, OldTitle);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnTitleGranted, FName, TitleId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnTitleEquipFailed, FName, TitleId, FText, Reason);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLTitleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLTitleComponent();

	UFUNCTION(BlueprintPure, Category = "Titles") static UDLTitleComponent* FindFor(const AActor* Actor);
	UFUNCTION(BlueprintPure, Category = "Titles", meta = (WorldContext = "WorldContext")) static UDLTitleComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Queries ----------------
	UFUNCTION(BlueprintPure, Category = "Titles") FName GetEquippedTitle() const { return EquippedTitle; }
	/** "Petal-Sworn" (empty when none). Nameplates show it above the name in TierColor. */
	UFUNCTION(BlueprintPure, Category = "Titles") FText GetEquippedTitleText() const;
	UFUNCTION(BlueprintPure, Category = "Titles") FLinearColor GetEquippedTitleColor() const;
	/** Owner + server. */
	UFUNCTION(BlueprintPure, Category = "Titles") bool OwnsTitle(FName TitleId) const { return OwnedTitles.Contains(TitleId); }
	UFUNCTION(BlueprintPure, Category = "Titles") const TArray<FName>& GetOwnedTitles() const { return OwnedTitles; }
	/** Owner: is the conditional bonus (in town, low life, out of combat ...) running right now? */
	UFUNCTION(BlueprintPure, Category = "Titles") bool IsBonusActive() const { return bBonusActive; }
	UFUNCTION(BlueprintPure, Category = "Titles") float GetSwapCooldownRemaining() const;
	/** Owner: every title row for the Titles tab, with owned / equipped / progress. Category NAME_None = all. */
	UFUNCTION(BlueprintCallable, Category = "Titles") TArray<FDLTitleView> GetTitleViews(FName Category, bool bOwnedOnly) const;
	UFUNCTION(BlueprintPure, Category = "Titles") static FLinearColor GetTierColor(EDLTitleTier Tier) { return DLSocial::TierColor(Tier); }

	// ---------------- Client ----------------
	/** Equip a title (NAME_None = take it off). Out of combat only, 5 s between swaps. */
	UFUNCTION(BlueprintCallable, Category = "Titles") void RequestEquip(FName TitleId) { Server_Equip(TitleId); }

	// ---------------- Server ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles") bool GrantTitle(FName TitleId);
	/** Grants every DT_Titles row whose AchievementId matches (called by the stats component on unlock). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles") void GrantTitlesForAchievement(FName AchievementId);
	/** For quest-pack reward text "Title: X": finds the row by its display name. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles") bool GrantTitleByDisplayName(const FString& TitleText);
	/** New hero: the account's legacy titles (cosmetic). */
	void GrantLegacyTitles(const TArray<FName>& TitleIds);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles") void ResetAll();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles|Save") FDLTitleSaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Titles|Save") void ImportSave(const FDLTitleSaveData& Data);

	// ---------------- Events ----------------
	/** Everyone (OnRep): refresh nameplates. */
	UPROPERTY(BlueprintAssignable, Category = "Titles") FDLOnTitleChanged OnTitleChanged;
	/** Owner: "New title: Featherfoot" toast. */
	UPROPERTY(BlueprintAssignable, Category = "Titles") FDLOnTitleGranted OnTitleGranted;
	UPROPERTY(BlueprintAssignable, Category = "Titles") FDLOnTitleEquipFailed OnEquipFailed;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable) void Server_Equip(FName TitleId);
	UFUNCTION(Client, Reliable) void Client_TitleGranted(FName TitleId);
	UFUNCTION(Client, Reliable) void Client_EquipFailed(FName TitleId, const FText& Reason);
	UFUNCTION() void OnRep_Equipped(FName OldTitle);

private:
	APlayerState* GetPlayerState() const;
	UAbilitySystemComponent* GetASC() const;
	void SetEquipped(FName TitleId);
	void EvaluateBonus();
	bool IsConditionMet(EDLTitleCondition Condition) const;
	void ApplyBonus(const FDLTitleRow& Row);
	void RemoveBonus();

	UPROPERTY(ReplicatedUsing = OnRep_Equipped) FName EquippedTitle;
	UPROPERTY(Replicated) TArray<FName> OwnedTitles;
	UPROPERTY(Replicated) bool bBonusActive = false;
	/** Server world time of the last swap (replicated to owner for the cooldown ring). */
	UPROPERTY(Replicated) float LastSwapServerTime = -1000.f;

	FActiveGameplayEffectHandle BonusHandle;
	TWeakObjectPtr<UAbilitySystemComponent> BonusASC;
	FTimerHandle EvalTimer;
};
