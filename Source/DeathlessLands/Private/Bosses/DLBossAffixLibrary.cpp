#include "Bosses/DLBossAffixLibrary.h"
#include "Math/RandomStream.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLBossAffix, Log, All);

namespace DLBossAffix
{
	static UDataTable* Load(const TSoftObjectPtr<UDataTable>& P) { return P.IsNull() ? nullptr : P.LoadSynchronous(); }

	static const FDLBossAffixTierRow* FindTier(UDataTable* Tiers, int32 Index)
	{
		if (!Tiers) return nullptr;
		const FDLBossAffixTierRow* Found = nullptr;
		Tiers->ForeachRow<FDLBossAffixTierRow>(TEXT("BossAffix"), [&](const FName&, const FDLBossAffixTierRow& R) { if (R.TierIndex == Index) Found = &R; });
		return Found;
	}

	static const FDLBossAffixContextRow* FindContext(UDataTable* Ctx, FName Context)
	{
		if (!Ctx) return nullptr;
		const FDLBossAffixContextRow* Found = nullptr;
		Ctx->ForeachRow<FDLBossAffixContextRow>(TEXT("BossAffix"), [&](const FName&, const FDLBossAffixContextRow& R) { if (R.Context == Context) Found = &R; });
		return Found;
	}

	static int32 PickGrade(const FDLBossAffixTierRow& T, FRandomStream& RS)
	{
		TArray<TPair<int32, float>> W; float Sum = 0.f;
		TArray<FString> Parts; T.GradeWeights.ParseIntoArray(Parts, TEXT(";"));
		for (const FString& P : Parts)
		{
			FString G, V; if (!P.Split(TEXT(":"), &G, &V)) continue;
			const int32 Grade = FCString::Atoi(*G); const float Wt = FCString::Atof(*V);
			if (Grade <= T.MaxGrade && Wt > 0.f) { W.Add({Grade, Wt}); Sum += Wt; }
		}
		if (Sum <= 0.f) return 1;
		float R = RS.FRandRange(0.f, Sum);
		for (const auto& E : W) { if ((R -= E.Value) <= 0.f) return E.Key; }
		return W.Last().Key;
	}

	/** Weighted pick from one table: grade = Grade (falls back to lower grades if none), MinTier <= TierIndex, group not used. */
	static FName PickAffix(UDataTable* Table, int32 Grade, int32 TierIndex, const TSet<FName>& UsedGroups, FRandomStream& RS)
	{
		if (!Table) return NAME_None;
		for (int32 G = Grade; G >= 1; --G)
		{
			TArray<TPair<FName, float>> Pool; float Sum = 0.f;
			Table->ForeachRow<FDLBossAffixRow>(TEXT("BossAffix"), [&](const FName& Id, const FDLBossAffixRow& R)
			{
				if (R.Grade != G || R.MinTier > TierIndex || R.Weight <= 0.f) return;
				if (!R.ExclusiveGroup.IsNone() && UsedGroups.Contains(R.ExclusiveGroup)) return;
				Pool.Add({Id, R.Weight}); Sum += R.Weight;
			});
			if (Sum <= 0.f) continue;
			float X = RS.FRandRange(0.f, Sum);
			for (const auto& E : Pool) { if ((X -= E.Value) <= 0.f) return E.Key; }
			return Pool.Last().Key;
		}
		return NAME_None;
	}

	static FText PickName(UDataTable* Pools, FName Theme, FRandomStream& RS)
	{
		if (!Pools) return FText::GetEmpty();
		TArray<FString> Names, Fallback;
		Pools->ForeachRow<FDLBossNamePoolRow>(TEXT("BossAffix"), [&](const FName&, const FDLBossNamePoolRow& R)
		{
			TArray<FString> Parts; R.Names.ParseIntoArray(Parts, TEXT(";"), true);
			if (R.Theme == Theme) Names.Append(Parts);
			else if (R.Theme == FName(TEXT("Any"))) Fallback.Append(Parts);
		});
		// Mostly the theme pool, sometimes the generic one, so themes do not repeat too fast.
		TArray<FString>& Use = (Names.Num() > 0 && RS.FRand() < 0.8f) ? Names : (Fallback.Num() > 0 ? Fallback : Names);
		return Use.Num() ? FText::FromString(Use[RS.RandRange(0, Use.Num() - 1)].TrimStartAndEnd()) : FText::GetEmpty();
	}

	static void Apply(const FDLBossAffixRow& R, FDLBossAffixRoll& Out, int32& MaxGrade)
	{
		Out.HPMult *= R.HPMult; Out.DamageMult *= R.DamageMult; Out.MoveSpeedMult *= R.MoveSpeedMult; Out.ScaleMult *= R.ScaleMult;
		Out.LootRarityBonus += R.LootRarityBonus; Out.LootQuantityBonus += R.LootQuantityBonus; Out.GoldMult *= R.GoldMult;
		if (R.GrantTag.IsValid()) Out.GrantedTags.AddTag(R.GrantTag);
		if (!R.Effect.IsNull()) { if (UClass* C = R.Effect.LoadSynchronous()) Out.Effects.Add(C); else UE_LOG(LogDLBossAffix, Warning, TEXT("Missing GE %s"), *R.Effect.ToString()); }
		Out.Hints.Add(FText::Format(NSLOCTEXT("DLBoss", "Hint", "{0}: {1}"), R.Text, R.PlayerHint));
		MaxGrade = FMath::Max(MaxGrade, R.Grade);
	}

	static void Finish(FDLBossAffixRoll& Out, const FDLBossAffixRow* P, const FDLBossAffixRow* S, const FText& Name, const FText& BaseEnemyName, FName Tier, float HPCap, int32 TierIndex, int32 MaxGrade)
	{
		const UDLBossAffixSettings* Set = GetDefault<UDLBossAffixSettings>();
		FString F = Set->NameFormat;
		F.ReplaceInline(TEXT("{P}"), P ? *P->Text.ToString() : TEXT(""));
		F.ReplaceInline(TEXT("{N}"), *Name.ToString());
		F.ReplaceInline(TEXT("{S}"), S ? *S->Text.ToString() : TEXT(""));
		while (F.ReplaceInline(TEXT("  "), TEXT(" ")) > 0) {}
		Out.DisplayName = FText::FromString(F.TrimStartAndEnd());
		Out.SubTitle = FText::Format(NSLOCTEXT("DLBoss", "Sub", "{0} · Tier {1}"), BaseEnemyName, FText::FromName(Tier));
		const FDLBossAffixRow* ColourFrom = P ? P : S;
		if (ColourFrom && !ColourFrom->NameColour.IsEmpty()) Out.NameColour = FLinearColor(FColor::FromHex(ColourFrom->NameColour));
		Out.HPMult = FMath::Min(Out.HPMult, HPCap);
		static const FGameplayTag TagGrade = FGameplayTag::RequestGameplayTag(TEXT("SetByCaller.Boss.AffixGrade"), false);
		static const FGameplayTag TagTier = FGameplayTag::RequestGameplayTag(TEXT("SetByCaller.Boss.TierIndex"), false);
		if (TagGrade.IsValid()) Out.SetByCaller.Add(TagGrade, (float)MaxGrade);
		if (TagTier.IsValid()) Out.SetByCaller.Add(TagTier, (float)TierIndex);
		Out.bRolled = (P || S);
	}
}

int32 UDLBossAffixLibrary::TierToIndex(FName Tier)
{
	static const FName T[] = { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V"), TEXT("S"), TEXT("SS") };
	for (int32 i = 0; i < 7; ++i) if (T[i] == Tier) return i;
	return -1;
}

FDLBossAffixRoll UDLBossAffixLibrary::RollBossAffixes(FName Context, FName Tier, FName Theme, const FText& BaseName, const FText& BaseEnemyName, int32 Seed)
{
	using namespace DLBossAffix;
	FDLBossAffixRoll Out;
	const UDLBossAffixSettings* Set = GetDefault<UDLBossAffixSettings>();
	UDataTable* Pre = Load(Set->PrefixesTable); UDataTable* Suf = Load(Set->SuffixesTable);
	UDataTable* Tiers = Load(Set->TiersTable); UDataTable* Ctx = Load(Set->ContextsTable); UDataTable* Pools = Load(Set->NamePoolsTable);

	const FDLBossAffixContextRow* C = FindContext(Ctx, Context);
	if (!C || !C->Enabled) { Out.DisplayName = BaseName; return Out; }   // normal/elite/named and disabled contexts
	if (C->TierSource == FName(TEXT("Fixed"))) Tier = C->FixedTier;
	const int32 TI = TierToIndex(Tier);
	const FDLBossAffixTierRow* T = FindTier(Tiers, TI);
	if (!T) { UE_LOG(LogDLBossAffix, Warning, TEXT("No affix tier row for %s"), *Tier.ToString()); Out.DisplayName = BaseName; return Out; }

	FRandomStream RS(Seed);
	if (RS.FRand() < T->ChanceNone) { Out.DisplayName = BaseName; return Out; }

	const float Sum = T->WeightPrefixOnly + T->WeightSuffixOnly + T->WeightBoth;
	// Three-way roll: prefix only | suffix only | both.
	const float R = RS.FRandRange(0.f, FMath::Max(Sum, KINDA_SMALL_NUMBER));
	const bool WantPrefix = R < T->WeightPrefixOnly || R >= T->WeightPrefixOnly + T->WeightSuffixOnly;
	const bool WantSuffix = R >= T->WeightPrefixOnly;

	TSet<FName> Groups; int32 MaxGrade = 1;
	const FDLBossAffixRow* P = nullptr; const FDLBossAffixRow* S = nullptr;
	if (WantPrefix)
	{
		const FName Id = PickAffix(Pre, PickGrade(*T, RS), TI, Groups, RS);
		if ((P = Pre ? Pre->FindRow<FDLBossAffixRow>(Id, TEXT("BossAffix"), false) : nullptr)) { Out.PrefixId = Id; if (!P->ExclusiveGroup.IsNone()) Groups.Add(P->ExclusiveGroup); Apply(*P, Out, MaxGrade); }
	}
	if (WantSuffix)
	{
		const FName Id = PickAffix(Suf, PickGrade(*T, RS), TI, Groups, RS);
		if ((S = Suf ? Suf->FindRow<FDLBossAffixRow>(Id, TEXT("BossAffix"), false) : nullptr)) { Out.SuffixId = Id; Apply(*S, Out, MaxGrade); }
	}
	// "the Crowned": one extra Major prefix power, no extra name.
	if (S && Out.SuffixId == FName(TEXT("BS_Crowned")) && Pre)
	{
		const FName Extra = PickAffix(Pre, 2, TI, Groups, RS);
		if (const FDLBossAffixRow* E = Pre->FindRow<FDLBossAffixRow>(Extra, TEXT("BossAffix"), false)) { if (E != P) Apply(*E, Out, MaxGrade); }
	}

	const bool bRandomName = T->RandomName && Context != FName(TEXT("BreachParagon"));
	Out.GivenName = bRandomName ? PickName(Pools, Theme, RS) : FText::GetEmpty();
	Finish(Out, P, S, Out.GivenName.IsEmpty() ? BaseName : Out.GivenName, BaseEnemyName, Tier, T->HPMultCap, TI, MaxGrade);
	return Out;
}

FDLBossAffixRoll UDLBossAffixLibrary::RebuildRoll(FName PrefixId, FName SuffixId, const FText& GivenName, const FText& BaseName, const FText& BaseEnemyName, FName Tier)
{
	using namespace DLBossAffix;
	FDLBossAffixRoll Out;
	const UDLBossAffixSettings* Set = GetDefault<UDLBossAffixSettings>();
	UDataTable* Pre = Load(Set->PrefixesTable); UDataTable* Suf = Load(Set->SuffixesTable); UDataTable* Tiers = Load(Set->TiersTable);
	const int32 TI = TierToIndex(Tier); const FDLBossAffixTierRow* T = FindTier(Tiers, TI);
	int32 MaxGrade = 1;
	const FDLBossAffixRow* P = (Pre && !PrefixId.IsNone()) ? Pre->FindRow<FDLBossAffixRow>(PrefixId, TEXT("BossAffix"), false) : nullptr;
	const FDLBossAffixRow* S = (Suf && !SuffixId.IsNone()) ? Suf->FindRow<FDLBossAffixRow>(SuffixId, TEXT("BossAffix"), false) : nullptr;
	if (P) { Out.PrefixId = PrefixId; Apply(*P, Out, MaxGrade); }
	if (S) { Out.SuffixId = SuffixId; Apply(*S, Out, MaxGrade); }
	// Note: a Crowned boss's extra power is not rebuilt; save it as a third id if that matters (see README).
	Out.GivenName = GivenName;
	Finish(Out, P, S, GivenName.IsEmpty() ? BaseName : GivenName, BaseEnemyName, Tier, T ? T->HPMultCap : 3.f, FMath::Max(TI, 0), MaxGrade);
	if (!P && !S) Out.DisplayName = BaseName;
	return Out;
}
