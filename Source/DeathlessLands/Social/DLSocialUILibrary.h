// Blueprint helpers for the Leaderboards window, the Hall of the Fallen, the Titles tab, nameplates and the duel HUD.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Social/DLSocialTypes.h"
#include "DLSocialUILibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLSocialUILibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 1,234,567 / 12h 04m / 52.3% / 87 m / 12,000 g */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText FormatStatValue(EDLStatFormat Format, int64 Value) { return DLSocial::FormatValue(Format, Value); }
	/** Uses the board's Format column. */
	UFUNCTION(BlueprintPure, Category = "Social|UI", meta = (WorldContext = "WorldContext")) static FText FormatBoardValue(const UObject* WorldContext, FName BoardId, int64 Value);
	/** Uses DT_SocialStats Format. */
	UFUNCTION(BlueprintPure, Category = "Social|UI", meta = (WorldContext = "WorldContext")) static FText FormatStat(const UObject* WorldContext, FName Stat, int64 Value);
	/** "4 Dec 2026" (local time). */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText FormatUtcDate(int64 UtcTicks);
	/** "3 hours ago", "2 days ago" (Tidings, Hall of the Fallen, cache age). */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText FormatAgo(int64 UtcTicks);
	/** Days between creation and death in real time ("lived 6 days"). */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static int32 RealDaysBetween(int64 FromUtcTicks, int64 ToUtcTicks);
	UFUNCTION(BlueprintPure, Category = "Social|UI", meta = (WorldContext = "WorldContext")) static FText GetTitleText(const UObject* WorldContext, FName TitleId);
	UFUNCTION(BlueprintPure, Category = "Social|UI", meta = (WorldContext = "WorldContext")) static FLinearColor GetTitleColor(const UObject* WorldContext, FName TitleId);
	/** Rank badge colour: 1 gold, 2 silver, 3 bronze, others default text colour. */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FLinearColor GetRankColor(int32 Rank);
	/** "Isolde defeats Brannoc!" / "Isolde and Brannoc draw (time up)." / "The duel was interrupted." */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText DescribeDuelResult(const FDLDuelResult& Result);
	/** Hall of the Fallen line: "Slain by Gravemaw (lvl 41) in Mirewood". */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText DescribeDeath(const FDLFallenRecord& Record);
	/** "Epic Games", "Steam" or empty, for the small platform badge next to an account name. */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText GetPlatformText(FName Platform);
	/** Board/Hall second line: "Whitie (Epic Games)". Empty account name = empty text. */
	UFUNCTION(BlueprintPure, Category = "Social|UI") static FText FormatAccount(const FString& AccountName, FName Platform);
};
