#include "Traversal/DLMountLibrary.h"

#include "Traversal/DLTraversalSettings.h"
#include "Engine/DataTable.h"

#define LOCTEXT_NAMESPACE "DLMount"

namespace
{
	const UDataTable* Table(const TSoftObjectPtr<UDataTable>& Ptr) { return Ptr.LoadSynchronous(); }
}

FName UDLMountLibrary::RarityRowName(EDLRarity Rarity)
{
	switch (Rarity)
	{
	case EDLRarity::Common: return TEXT("Common");
	case EDLRarity::Magic: return TEXT("Magic");
	case EDLRarity::Rare: return TEXT("Rare");
	case EDLRarity::Epic: return TEXT("Epic");
	case EDLRarity::Heroic: return TEXT("Heroic");
	case EDLRarity::Legendary: return TEXT("Legendary");
	default: return TEXT("Common");
	}
}

const FDLMountDefRow* UDLMountLibrary::FindMount(FName MountId)
{
	const UDataTable* T = Table(UDLTraversalSettings::Get()->MountTable);
	return (T && !MountId.IsNone()) ? T->FindRow<FDLMountDefRow>(MountId, TEXT("Mount"), false) : nullptr;
}

const FDLMountRarityRow* UDLMountLibrary::FindRarity(EDLRarity Rarity)
{
	const UDataTable* T = Table(UDLTraversalSettings::Get()->MountRarityTable);
	return T ? T->FindRow<FDLMountRarityRow>(RarityRowName(Rarity), TEXT("MountRarity"), false) : nullptr;
}

const FDLPetTraitRow* UDLMountLibrary::FindTrait(FName TraitId)
{
	const UDataTable* T = Table(UDLTraversalSettings::Get()->PetTraitTable);
	return (T && !TraitId.IsNone()) ? T->FindRow<FDLPetTraitRow>(TraitId, TEXT("PetTrait"), false) : nullptr;
}

FDLMountInstance UDLMountLibrary::RollMount(FRandomStream& Rng, TOptional<EDLRarity> ForceRarity)
{
	FDLMountInstance Out;
	const UDataTable* Mounts = Table(UDLTraversalSettings::Get()->MountTable);
	const UDataTable* Rarities = Table(UDLTraversalSettings::Get()->MountRarityTable);
	const UDataTable* TraitsT = Table(UDLTraversalSettings::Get()->PetTraitTable);
	if (!Mounts)
	{
		UE_LOG(LogDLTraversal, Warning, TEXT("RollMount: DT_Mounts not set in Project Settings > DeathlessLands Traversal."));
		return Out;
	}

	// 1) Type: enabled rows by weight
	{
		float Total = 0.f;
		Mounts->ForeachRow<FDLMountDefRow>(TEXT("RollMount"), [&Total](const FName&, const FDLMountDefRow& R) { if (R.Enabled) Total += FMath::Max(0.f, R.DropWeight); });
		float Pick = Rng.FRandRange(0.f, Total);
		Mounts->ForeachRow<FDLMountDefRow>(TEXT("RollMount"), [&](const FName& Name, const FDLMountDefRow& R)
		{
			if (!Out.MountId.IsNone() || !R.Enabled || R.DropWeight <= 0.f) return;
			Pick -= R.DropWeight;
			if (Pick <= 0.f) Out.MountId = Name;
		});
		if (Out.MountId.IsNone()) return Out;
	}

	// 2) Rarity
	if (ForceRarity.IsSet())
	{
		Out.Rarity = ForceRarity.GetValue();
	}
	else if (Rarities)
	{
		float Total = 0.f;
		for (int32 i = 0; i <= static_cast<int32>(EDLRarity::Legendary); ++i)
		{
			if (const FDLMountRarityRow* R = FindRarity(static_cast<EDLRarity>(i))) Total += R->DropWeight;
		}
		float Pick = Rng.FRandRange(0.f, Total);
		for (int32 i = 0; i <= static_cast<int32>(EDLRarity::Legendary); ++i)
		{
			const FDLMountRarityRow* R = FindRarity(static_cast<EDLRarity>(i));
			if (!R) continue;
			Pick -= R->DropWeight;
			if (Pick <= 0.f) { Out.Rarity = static_cast<EDLRarity>(i); break; }
		}
	}

	// 3) Speed and traits
	const FDLMountRarityRow* RR = FindRarity(Out.Rarity);
	Out.SpeedBonus = RR ? RR->SpeedBonus : 0.4f;
	if (RR && TraitsT)
	{
		const float Chances[3] = { RR->TraitChance1, RR->TraitChance2, RR->TraitChance3 };
		for (int32 Slot = 0; Slot < 3; ++Slot)
		{
			// Each later trait needs the previous one (60% -> 40% -> 15% for legendary).
			if (Chances[Slot] <= 0.f || Rng.FRand() >= Chances[Slot]) break;
			float Total = 0.f;
			TraitsT->ForeachRow<FDLPetTraitRow>(TEXT("RollTrait"), [&](const FName& N, const FDLPetTraitRow& R) { if (!Out.Traits.Contains(N)) Total += R.Weight; });
			if (Total <= 0.f) break;
			float Pick = Rng.FRandRange(0.f, Total);
			FName Chosen;
			TraitsT->ForeachRow<FDLPetTraitRow>(TEXT("RollTrait"), [&](const FName& N, const FDLPetTraitRow& R)
			{
				if (!Chosen.IsNone() || Out.Traits.Contains(N)) return;
				Pick -= R.Weight;
				if (Pick <= 0.f) Chosen = N;
			});
			if (Chosen.IsNone()) break;
			Out.Traits.Add(Chosen);
		}
	}

	Out.ItemId = FGuid::NewGuid();
	Out.LookSeed = Rng.RandHelper(MAX_int32);
	return Out;
}

FDLMountInstance UDLMountLibrary::K2_RollMount(int32 Seed, bool bForceRarity, EDLRarity ForcedRarity)
{
	FRandomStream Rng(Seed);
	return RollMount(Rng, bForceRarity ? TOptional<EDLRarity>(ForcedRarity) : TOptional<EDLRarity>());
}

FDLMountInstance UDLMountLibrary::MakeMount(FName MountId, EDLRarity Rarity, const TArray<FName>& Traits, int32 Seed)
{
	FDLMountInstance Out;
	Out.ItemId = FGuid::NewGuid();
	Out.MountId = MountId;
	Out.Rarity = Rarity;
	const FDLMountRarityRow* RR = FindRarity(Rarity);
	Out.SpeedBonus = RR ? RR->SpeedBonus : 0.4f;
	Out.Traits = Traits;
	Out.LookSeed = Seed;
	return Out;
}

FText UDLMountLibrary::GetMountDisplayName(const FDLMountInstance& Mount)
{
	if (!Mount.CustomName.IsEmpty()) return FText::FromString(Mount.CustomName);
	const FDLMountDefRow* Def = FindMount(Mount.MountId);
	const FText Type = Def ? Def->DisplayName : FText::FromName(Mount.MountId);
	return FText::Format(LOCTEXT("MountName", "{0} {1}"), FText::FromName(RarityRowName(Mount.Rarity)), Type);
}

FText UDLMountLibrary::GetTraitDescription(FName TraitId)
{
	const FDLPetTraitRow* R = FindTrait(TraitId);
	if (!R) return FText::FromName(TraitId);
	return FText::Format(R->Description, FText::AsNumber(FMath::RoundToInt(R->Magnitude * 100.f)), FText::AsNumber(R->Interval_s), FText::AsNumber(R->Duration_s));
}

TArray<FText> UDLMountLibrary::GetMountTooltipLines(const FDLMountInstance& Mount)
{
	TArray<FText> Lines;
	const FDLMountDefRow* Def = FindMount(Mount.MountId);
	Lines.Add(FText::Format(LOCTEXT("Speed", "+{0}% movement speed while riding"), FText::AsNumber(FMath::RoundToInt(Mount.SpeedBonus * 100.f))));
	if (Def && Def->CanSwim) Lines.Add(LOCTEXT("Swim", "Crosses water"));
	Lines.Add(Mount.CanFightFromSaddle() ? LOCTEXT("Fight", "You can fight from the saddle") : LOCTEXT("NoFight", "Attacking dismounts you"));
	if (Mount.Traits.Num() == 0)
	{
		Lines.Add(LOCTEXT("Harmless", "Pet: harmless companion"));
	}
	for (const FName& T : Mount.Traits)
	{
		const FDLPetTraitRow* R = FindTrait(T);
		Lines.Add(FText::Format(LOCTEXT("Trait", "{0}: {1}"), R ? R->DisplayName : FText::FromName(T), GetTraitDescription(T)));
	}
	Lines.Add(LOCTEXT("Rules", "Tradable. Lost on death (20% break chance)."));
	return Lines;
}

#undef LOCTEXT_NAMESPACE
