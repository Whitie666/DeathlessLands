#include "Social/DLSocialUILibrary.h"
#include "Social/DLSocialDataSubsystem.h"

#define LOCTEXT_NAMESPACE "DLSocialUI"

FText UDLSocialUILibrary::FormatBoardValue(const UObject* WorldContext, FName BoardId, int64 Value)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(WorldContext);
	const FDLLeaderboardRow* R = D ? D->GetBoard(BoardId) : nullptr;
	return DLSocial::FormatValue(R ? R->Format : EDLStatFormat::Number, Value);
}

FText UDLSocialUILibrary::FormatStat(const UObject* WorldContext, FName Stat, int64 Value)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(WorldContext);
	const FDLSocialStatRow* R = D ? D->GetStat(Stat) : nullptr;
	return DLSocial::FormatValue(R ? R->Format : EDLStatFormat::Number, Value);
}

FText UDLSocialUILibrary::FormatUtcDate(int64 UtcTicks)
{
	if (UtcTicks <= 0) { return FText::GetEmpty(); }
	return FText::AsDate(FDateTime(UtcTicks), EDateTimeStyle::Medium, FString()); // empty time zone = the player's local time
}

FText UDLSocialUILibrary::FormatAgo(int64 UtcTicks)
{
	if (UtcTicks <= 0) { return FText::GetEmpty(); }
	const FTimespan Ago = FDateTime::UtcNow() - FDateTime(UtcTicks);
	if (Ago.GetTotalMinutes() < 1.0) { return LOCTEXT("JustNow", "just now"); }
	if (Ago.GetTotalHours() < 1.0) { return FText::Format(LOCTEXT("Min", "{0} min ago"), FText::AsNumber(int32(Ago.GetTotalMinutes()))); }
	if (Ago.GetTotalDays() < 1.0) { return FText::Format(LOCTEXT("Hours", "{0} h ago"), FText::AsNumber(int32(Ago.GetTotalHours()))); }
	return FText::Format(LOCTEXT("Days", "{0} days ago"), FText::AsNumber(int32(Ago.GetTotalDays())));
}

int32 UDLSocialUILibrary::RealDaysBetween(int64 FromUtcTicks, int64 ToUtcTicks)
{
	if (FromUtcTicks <= 0 || ToUtcTicks <= FromUtcTicks) { return 0; }
	return int32((FDateTime(ToUtcTicks) - FDateTime(FromUtcTicks)).GetTotalDays());
}

FText UDLSocialUILibrary::GetTitleText(const UObject* WorldContext, FName TitleId)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(WorldContext);
	const FDLTitleRow* R = D && !TitleId.IsNone() ? D->GetTitle(TitleId) : nullptr;
	return R ? R->Title : FText::GetEmpty();
}

FLinearColor UDLSocialUILibrary::GetTitleColor(const UObject* WorldContext, FName TitleId)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(WorldContext);
	const FDLTitleRow* R = D && !TitleId.IsNone() ? D->GetTitle(TitleId) : nullptr;
	return R ? DLSocial::TierColor(R->Tier) : FLinearColor::White;
}

FLinearColor UDLSocialUILibrary::GetRankColor(int32 Rank)
{
	switch (Rank)
	{
	case 1: return DLSocial::TierColor(EDLTitleTier::Gold);
	case 2: return DLSocial::TierColor(EDLTitleTier::Silver);
	case 3: return DLSocial::TierColor(EDLTitleTier::Bronze);
	default: return FLinearColor::FromSRGBColor(FColor(0xD8, 0xCF, 0xE6));
	}
}

FText UDLSocialUILibrary::DescribeDuelResult(const FDLDuelResult& R)
{
	const FText W = FText::FromString(R.WinnerName), L = FText::FromString(R.LoserName);
	switch (R.Reason)
	{
	case EDLDuelEndReason::TimeUp:       return FText::Format(LOCTEXT("Draw", "{0} and {1} fought to a standstill."), W, L);
	case EDLDuelEndReason::Interrupted:  return FText::Format(LOCTEXT("Interrupted", "The duel between {0} and {1} was interrupted."), W, L);
	case EDLDuelEndReason::Forfeit:      return FText::Format(LOCTEXT("Forfeit", "{1} yields to {0}."), W, L);
	case EDLDuelEndReason::LeftArena:    return FText::Format(LOCTEXT("Fled", "{1} fled the circle. {0} wins!"), W, L);
	case EDLDuelEndReason::Disconnected: return FText::Format(LOCTEXT("Disc", "{1} vanished. {0} wins!"), W, L);
	default:                             return FText::Format(LOCTEXT("Yield", "{0} defeats {1}!"), W, L);
	}
}

FText UDLSocialUILibrary::DescribeDeath(const FDLFallenRecord& Rec)
{
	const FText Killer = FText::FromString(Rec.KillerName);
	const FText Place = FText::FromString(!Rec.PlaceName.IsEmpty() ? Rec.PlaceName : Rec.RegionId.ToString());
	if (Rec.KillerLevel > 0)
	{
		return Rec.RegionId.IsNone() && Rec.PlaceName.IsEmpty()
			? FText::Format(LOCTEXT("DeathLvl", "Slain by {0} (lvl {1})"), Killer, FText::AsNumber(Rec.KillerLevel))
			: FText::Format(LOCTEXT("DeathLvlPlace", "Slain by {0} (lvl {1}) in {2}"), Killer, FText::AsNumber(Rec.KillerLevel), Place);
	}
	return Rec.RegionId.IsNone() && Rec.PlaceName.IsEmpty()
		? FText::Format(LOCTEXT("Death", "Taken by {0}"), Killer)
		: FText::Format(LOCTEXT("DeathPlace", "Taken by {0} in {1}"), Killer, Place);
}

FText UDLSocialUILibrary::GetPlatformText(FName Platform)
{
	const FString P = Platform.ToString();
	if (P.Equals(TEXT("EOS"), ESearchCase::IgnoreCase) || P.Equals(TEXT("EOSPlus"), ESearchCase::IgnoreCase)) { return LOCTEXT("PlatEpic", "Epic Games"); }
	if (P.Equals(TEXT("Steam"), ESearchCase::IgnoreCase)) { return LOCTEXT("PlatSteam", "Steam"); }
	return FText::GetEmpty();
}

FText UDLSocialUILibrary::FormatAccount(const FString& AccountName, FName Platform)
{
	if (AccountName.IsEmpty()) { return FText::GetEmpty(); }
	const FText Plat = GetPlatformText(Platform);
	if (Plat.IsEmpty()) { return FText::FromString(AccountName); }
	return FText::Format(LOCTEXT("AccountFmt", "{0} ({1})"), FText::FromString(AccountName), Plat);
}

#undef LOCTEXT_NAMESPACE
