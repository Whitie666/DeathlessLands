// DeathlessLands - Skills & Cards UI helpers (UMG spec §4a: UDLSkillLibrary::GetSkillPreviewValues).
// Every number shown comes from UDLSkillComponent::GetResolvedParams / PreviewWithCard, i.e. the same
// UDLSkillDataSubsystem::ResolveParams combat uses, so the tooltip never lies.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Abilities/DLAbilityTypes.h"
#include "DLSkillLibrary.generated.h"

class UDLSkillComponent;

/** One "Current numbers" row: Damage 180% weapon, Area 4.0 m -> 4.8 m ... */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillValueRow
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FText Label;
	UPROPERTY(BlueprintReadOnly) FText Base;
	UPROPERTY(BlueprintReadOnly) FText Current;
	/** +1 better, -1 worse, 0 unchanged (green / red / white in WBP_StatRow). */
	UPROPERTY(BlueprintReadOnly) int32 Direction = 0;
};

/** Everything a holo card face needs. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCardView
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName CardRow;
	UPROPERTY(BlueprintReadOnly) uint8 Table = 0;
	UPROPERTY(BlueprintReadOnly) EDLCardQuality Quality = EDLCardQuality::Magic;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FText Body;
	UPROPERTY(BlueprintReadOnly) FText QualityName;
	UPROPERTY(BlueprintReadOnly) FLinearColor QualityColour = FLinearColor::White;
	/** Cards already owned (the new one would be stack OwnedStacks+1). */
	UPROPERTY(BlueprintReadOnly) int32 OwnedStacks = 0;
	UPROPERTY(BlueprintReadOnly) int32 PickedLevel = 0;
	UPROPERTY(BlueprintReadOnly) bool bRerolled = false;
	/** Cursed card (DT_CursedCards): optional extra pick with a big upside and a real downside; the holo card shows it apart. */
	UPROPERTY(BlueprintReadOnly) bool bCursed = false;
	/** Skill it goes on (None = General). */
	UPROPERTY(BlueprintReadOnly) FName Skill;
	UPROPERTY(BlueprintReadOnly) FText SkillName;
};

UCLASS()
class DEATHLESSLANDS_API UDLSkillLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Base (tuning row only) vs current (cards + gems + gear) numbers for the skill detail panel. */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static TArray<FDLSkillValueRow> GetSkillPreviewValues(UDLSkillComponent* Skills, FName Skill);
	/** Current vs "with this card" for a draft card's hover (shows exactly what the pick changes). */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static TArray<FDLSkillValueRow> GetCardDeltaValues(UDLSkillComponent* Skills, FName Skill, const FDLCardOffer& Offer);

	UFUNCTION(BlueprintPure, Category = "Skills|UI", meta = (WorldContext = "WorldContext")) static FDLCardView MakeOfferView(const UObject* WorldContext, const FDLCardOffer& Offer, FName Skill);
	UFUNCTION(BlueprintPure, Category = "Skills|UI", meta = (WorldContext = "WorldContext")) static FDLCardView MakePickView(const UObject* WorldContext, const FDLCardPick& Pick);
	/** Card history strip: every pick this life in order. */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static TArray<FDLCardView> GetCardHistory(UDLSkillComponent* Skills);

	/** "Fire (was Physical)" badge; empty when no card changed the element. */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static FText GetElementBadge(UDLSkillComponent* Skills, FName Skill);
	/** Level of the next stored-or-upcoming card/skill draft (0 = none scheduled). */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static int32 GetNextDraftLevel(UDLSkillComponent* Skills, int32 CurrentLevel);
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static FText GetQualityName(EDLCardQuality Quality);
	/** Holo shader preset per quality: foil intensity, sparkle, rainbow shift (M_HoloCard params). */
	UFUNCTION(BlueprintPure, Category = "Skills|UI") static void GetHoloPreset(EDLCardQuality Quality, float& Foil, float& Sparkle, float& Rainbow);
};
