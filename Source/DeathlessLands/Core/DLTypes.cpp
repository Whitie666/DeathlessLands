#include "Core/DLTypes.h"
#include "Loot/DLItemRarityLibrary.h"   // g7 R5: rarity colours come from DT_Rarity only
#include "Components/MeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

float FDLItem::GetStatTotal(EDLStat Stat) const
{
	float Total = 0.f;
	for (const FDLAffix& A : Implicits)
	{
		if (A.Stat == Stat) { Total += A.Value; }
	}
	for (const FDLAffix& A : Affixes)
	{
		if (A.Stat == Stat) { Total += A.Value; }
	}
	return Total;
}

namespace DLUtil
{
	void TintMesh(UMeshComponent* Mesh, const FLinearColor& Color)
	{
		if (!Mesh)
		{
			return;
		}
		static TWeakObjectPtr<UMaterialInterface> Cached;
		if (!Cached.IsValid())
		{
			Cached = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		UMaterialInterface* Base = Cached.Get();
		if (!Base)
		{
			return;
		}
		for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Mesh);
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			Mesh->SetMaterial(i, MID);
		}
	}

	FLinearColor RarityColor(EDLRarity Rarity)
	{
		// g7 R5: the loot pack's single source (DT_Rarity.Color; Whitie 4 Dec palette: Common white, Magic blue, Rare green,
		// Epic purple, Heroic yellow, Legendary orange-red). The hard-coded linear colours that stood here are gone.
		return UDLItemRarityLibrary::GetRarityColor(Rarity);
	}

	FString RarityName(EDLRarity Rarity)
	{
		switch (Rarity)
		{
		case EDLRarity::Common:    return TEXT("Common");
		case EDLRarity::Magic:     return TEXT("Magic");
		case EDLRarity::Rare:      return TEXT("Rare");
		case EDLRarity::Epic:      return TEXT("Epic");
		case EDLRarity::Heroic:    return TEXT("Heroic");
		case EDLRarity::Legendary: return TEXT("Legendary");
		}
		return TEXT("?");
	}

	FString StatName(EDLStat Stat)
	{
		switch (Stat)
		{
		case EDLStat::MaxHealth:           return TEXT("Max Life");
		case EDLStat::MaxMana:             return TEXT("Max Mana");
		case EDLStat::ManaRegen:           return TEXT("Mana Regen /s");
		case EDLStat::LifeRegen:           return TEXT("Life Regen /s");
		case EDLStat::AttackPower:         return TEXT("Attack Power");
		case EDLStat::SpellPower:          return TEXT("Spell Power");
		case EDLStat::Defense:             return TEXT("Defense");
		case EDLStat::WeaponDamage:        return TEXT("Weapon Damage");
		case EDLStat::PhysicalDamagePct:   return TEXT("Physical Damage");
		case EDLStat::SpellDamagePct:      return TEXT("Spell Damage");
		case EDLStat::ElementalDamage:     return TEXT("Elemental Damage");
		case EDLStat::AttackSpeedPct:      return TEXT("Attack Speed");
		case EDLStat::CritChance:          return TEXT("Crit Chance");
		case EDLStat::CritMultiplier:      return TEXT("Crit Multiplier");
		case EDLStat::MoveSpeedPct:        return TEXT("Move Speed");
		case EDLStat::CooldownRecoveryPct: return TEXT("Cooldown Recovery");
		case EDLStat::ResistancePct:       return TEXT("All Resistances");
		case EDLStat::LifeOnHit:           return TEXT("Life on Hit");
		case EDLStat::LifestealPct:        return TEXT("Lifesteal");
		case EDLStat::DodgeCharges:        return TEXT("Dodge Charges");
		case EDLStat::MagicFindPct:        return TEXT("Magic Find");
		case EDLStat::DamageReductionPct:  return TEXT("Damage Reduction");
		case EDLStat::AreaPct:             return TEXT("Area of Effect");
		case EDLStat::SpellLevel:          return TEXT("Level to Granted Spells");
		default: break;
		}
		return TEXT("?");
	}

	bool IsPercentStat(EDLStat Stat)
	{
		switch (Stat)
		{
		case EDLStat::PhysicalDamagePct:
		case EDLStat::SpellDamagePct:
		case EDLStat::AttackSpeedPct:
		case EDLStat::CritChance:
		case EDLStat::CritMultiplier:
		case EDLStat::MoveSpeedPct:
		case EDLStat::CooldownRecoveryPct:
		case EDLStat::ResistancePct:
		case EDLStat::LifestealPct:
		case EDLStat::MagicFindPct:
		case EDLStat::DamageReductionPct:
		case EDLStat::AreaPct:
			return true;
		default:
			return false;
		}
	}

	FString FormatAffix(const FDLAffix& Affix)
	{
		const bool bPct = IsPercentStat(Affix.Stat);
		const bool bFraction = FMath::Abs(Affix.Value - FMath::RoundToFloat(Affix.Value)) > 0.05f;
		const FString Num = bFraction ? FString::Printf(TEXT("%.1f"), Affix.Value) : FString::Printf(TEXT("%d"), FMath::RoundToInt(Affix.Value));
		return FString::Printf(TEXT("+%s%s %s"), *Num, bPct ? TEXT("%") : TEXT(""), *StatName(Affix.Stat));
	}

	FLinearColor ElementColor(EDLElement Element)
	{
		switch (Element)
		{
		case EDLElement::Physical:  return FLinearColor(0.9f, 0.85f, 0.75f);
		case EDLElement::Fire:      return FLinearColor(1.f, 0.35f, 0.05f);
		case EDLElement::Cold:      return FLinearColor(0.4f, 0.8f, 1.f);
		case EDLElement::Lightning: return FLinearColor(0.75f, 0.7f, 1.f);
		case EDLElement::Poison:    return FLinearColor(0.35f, 0.95f, 0.2f);
		case EDLElement::Shadow:    return FLinearColor(0.45f, 0.1f, 0.6f);
		case EDLElement::Holy:      return FLinearColor(1.f, 0.95f, 0.6f);
		}
		return FLinearColor::White;
	}

	FString ElementName(EDLElement Element)
	{
		switch (Element)
		{
		case EDLElement::Physical:  return TEXT("Physical");
		case EDLElement::Fire:      return TEXT("Fire");
		case EDLElement::Cold:      return TEXT("Cold");
		case EDLElement::Lightning: return TEXT("Lightning");
		case EDLElement::Poison:    return TEXT("Poison");
		case EDLElement::Shadow:    return TEXT("Shadow");
		case EDLElement::Holy:      return TEXT("Holy");
		}
		return TEXT("?");
	}

	FString EquipSlotName(EDLEquipSlot Slot)
	{
		switch (Slot)
		{
		case EDLEquipSlot::Helmet:    return TEXT("Helmet");
		case EDLEquipSlot::Shoulders: return TEXT("Shoulders");
		case EDLEquipSlot::Chest:     return TEXT("Chest");
		case EDLEquipSlot::Hands:     return TEXT("Hands");
		case EDLEquipSlot::Legs:      return TEXT("Legs");
		case EDLEquipSlot::Boots:     return TEXT("Boots");
		case EDLEquipSlot::Coat:      return TEXT("Coat");
		case EDLEquipSlot::MainHand:  return TEXT("Main hand");
		case EDLEquipSlot::OffHand:   return TEXT("Off hand");
		case EDLEquipSlot::Mount:     return TEXT("Mount");
		case EDLEquipSlot::Underwear: return TEXT("Underwear");
		default: break;
		}
		return TEXT("?");
	}

	FString ItemSlotName(EDLItemSlot Slot)
	{
		switch (Slot)
		{
		case EDLItemSlot::Helmet:    return TEXT("Helmet");
		case EDLItemSlot::Shoulders: return TEXT("Shoulders");
		case EDLItemSlot::Chest:     return TEXT("Chest");
		case EDLItemSlot::Hands:     return TEXT("Hands");
		case EDLItemSlot::Legs:      return TEXT("Legs");
		case EDLItemSlot::Boots:     return TEXT("Boots");
		case EDLItemSlot::Coat:      return TEXT("Coat");
		case EDLItemSlot::OneHand:   return TEXT("One-handed");
		case EDLItemSlot::TwoHand:   return TEXT("Two-handed");
		default: break;
		}
		return TEXT("?");
	}
}
