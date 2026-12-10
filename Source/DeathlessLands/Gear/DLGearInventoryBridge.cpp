#include "Gear/DLGearInventoryBridge.h"
#include "Gear/DLGearVisualComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "Audio/DLFootstepComponent.h"   // g7 R5: armour foley follows the worn chest

void DLGear::SyncFromInventory(UDLGearVisualComponent* Gear, const UDLInventoryComponent* Inventory)
{
	if (!Gear || !Inventory)
	{
		return;
	}
	TArray<FDLGearPieceDesc> Pieces;
	uint8 AccessoryBits = 0;
	for (const FDLEquipVisual& Visual : Inventory->GetEquipVisuals())
	{
		// Accessory headgear (circlet, earrings, ...): the creator's accessory meshes on the head, no helmet model.
		const int32 Accessory = DLCreator::FindAccessoryForBase(Visual.BaseId);
		if (Accessory != INDEX_NONE && Accessory < 8)
		{
			AccessoryBits |= (uint8)(1u << Accessory);
			continue;
		}
		FDLGearPieceDesc Piece;
		// Weapons, mounts and anything that is not "Base_<Slot>_<Class>" are drawn elsewhere.
		if (!FDLGearPieceDesc::ParseBaseId(Visual.BaseId, Piece.Slot, Piece.ArmorClass))
		{
			continue;
		}
		Piece.Rarity = (EDLGearRarity)(uint8)Visual.Rarity;   // same order in both enums
		Piece.LookSeed = Visual.LookSeed;
		Piece.EnchantLevel = Visual.EnchantLevel;
		Piece.SetId = Visual.SetId;
		Piece.NamedTheme = Visual.NamedTheme;
		Pieces.Add(Piece);
	}
	Gear->SetPieces(Pieces);
	// g7 R5 (audio README step 9): Foley.<Cloth|Leather|Mail|Plate>.Move from the chest's armour class, None when bare.
	if (UDLFootstepComponent* Steps = Gear->GetOwner() ? Gear->GetOwner()->FindComponentByClass<UDLFootstepComponent>() : nullptr)
	{
		FName Foley = NAME_None;
		for (const FDLGearPieceDesc& P : Pieces)
		{
			if (P.Slot == EDLGearSlot::Chest) { Foley = FName(*StaticEnum<EDLArmorClass>()->GetNameStringByValue((int64)P.ArmorClass)); break; }
		}
		Steps->SetArmorFoley(Foley);
	}
	Gear->SetSlotShown(EDLGearSlot::Helmet, !Inventory->IsHelmetHidden());
	// "Show helmet" off hides accessory headgear too.
	if (UDLAppearanceComponent* Look = Gear->GetOwner() ? Gear->GetOwner()->FindComponentByClass<UDLAppearanceComponent>() : nullptr)
	{
		Look->SetGearAccessories(Inventory->IsHelmetHidden() ? 0 : AccessoryBits);
	}
	Gear->SetSlotShown(EDLGearSlot::Coat, !Inventory->IsCoatHidden());
}
