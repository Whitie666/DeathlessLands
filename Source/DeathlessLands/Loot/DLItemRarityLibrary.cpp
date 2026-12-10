#include "Loot/DLItemRarityLibrary.h"
#include "Loot/DLLootSettings.h"
#include "Engine/DataTable.h"

namespace DLRarity
{
	static const TCHAR* Names[6] = { TEXT("Common"), TEXT("Magic"), TEXT("Rare"), TEXT("Epic"), TEXT("Heroic"), TEXT("Legendary") };
	static const TCHAR* Fallback[6] = { TEXT("EDEDED"), TEXT("3F8CFF"), TEXT("4FD34A"), TEXT("B24DFF"), TEXT("FFD23F"), TEXT("FF6A1F") };
}

FLinearColor UDLItemRarityLibrary::GetRarityColor(EDLRarity Rarity)
{
	const int32 I = FMath::Clamp(static_cast<int32>(Rarity), 0, 5);
	static TArray<FLinearColor> Cache;
	if (Cache.Num() != 6)
	{
		Cache.SetNum(6);
		const UDataTable* T = GetDefault<UDLLootSettings>()->Rarity.LoadSynchronous();
		for (int32 i = 0; i < 6; ++i)
		{
			const FDLRarityRow* Row = T ? T->FindRow<FDLRarityRow>(DLRarity::Names[i], TEXT("DLRarity"), false) : nullptr;
			const FString Hex = (Row && !Row->Color.IsEmpty()) ? Row->Color : FString(DLRarity::Fallback[i]);
			Cache[i] = FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
		}
	}
	return Cache[I];
}

FText UDLItemRarityLibrary::GetRarityName(EDLRarity Rarity)
{
	return UEnum::GetDisplayValueAsText(Rarity);
}

FString UDLItemRarityLibrary::GetRaritySuffix(EDLRarity Rarity)
{
	return DLRarity::Names[FMath::Clamp(static_cast<int32>(Rarity), 0, 5)];
}
