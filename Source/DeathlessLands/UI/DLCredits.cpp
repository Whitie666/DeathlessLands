#include "UI/DLCredits.h"
#include "UI/SDLMenu.h"
#include "Loot/DLWeaponModelRow.h"

#include "Engine/DataTable.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "UI/DLRoyalSlateStyle.h"

#define LOCTEXT_NAMESPACE "DLCredits"

TArray<FString> DLCredits::GetWeaponModelCredits()
{
	TArray<FString> Out;
	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/Weapons/DT_WeaponModels.DT_WeaponModels"));
	if (!Table || Table->GetRowStruct() != FDLWeaponModelRow::StaticStruct()) { return Out; }
	TSet<FString> Seen;
	Table->ForeachRow<FDLWeaponModelRow>(TEXT("DLCredits"), [&Seen, &Out](const FName& Key, const FDLWeaponModelRow& Row)
	{
		const FString C = Row.Credit.TrimStartAndEnd();
		if (!C.IsEmpty() && !Seen.Contains(C)) { Seen.Add(C); Out.Add(C); }
	});
	Out.Sort();
	return Out;
}

FText DLCredits::BuildCreditsText()
{
	FString S = TEXT("DEATHLESS LANDS\nA Whitie Games production\n\n");
	const TArray<FString> Weapons = GetWeaponModelCredits();
	if (Weapons.Num() > 0)
	{
		S += TEXT("WEAPON MODELS (third party, used under their licenses, CC-BY credited here)\n");
		for (const FString& W : Weapons) { S += W + TEXT("\n"); }
		S += TEXT("\n");
	}
	else
	{
		S += TEXT("Weapon model credits: DT_WeaponModels is not imported yet.\n\n");
	}
	// cogsand_desert pack (8 Dec 2026): CC BY 4.0 requires naming the author.
	S += TEXT("TOWN MODELS\n");
	S += TEXT("\"Desert Mud Concrete House Lowpoly\" by 00amza (sketchfab.com/00amza), licensed under CC BY 4.0 (creativecommons.org/licenses/by/4.0). Changes: split into house variants, retextured palettes.\n");
	// town_vinehold pack (8 Dec 2026): Sketchfab models, CC BY 4.0.
	S += TEXT("\"Rope bridge\" by Eivind Kolbjornsen (sketchfab.com/EiKoool), CC BY 4.0. Changes: decimated, re-centred, stretched per span.\n");
	S += TEXT("\"Tree House\" by Grigorii Ischenko (sketchfab.com/grigoriyarx), CC BY 4.0. Changes: house and its trunks only; wood textures reused.\n");
	S += TEXT("\"treehouse village\" by alexkonkler (sketchfab.com/alexkonkler), CC BY 4.0. Changes: re-centred; textures reused.\n");
	S += TEXT("\"Free Bamboo Set\" by JonhGillessen (sketchfab.com/JonhGillessen), CC BY 4.0. Changes: culms regrouped; texture reused.\n");
	S += TEXT("\"Jungle Tree\" by gelmi.com.br (sketchfab.com/rodrigogelmi), CC BY 4.0. Changes: split into bark and leaves, rescaled, UVs repeated.\n\n");
	// creatures_new / new_mesh_assets packs (8 Dec 2026).
	S += TEXT("CREATURES AND WEAPONS\n");
	S += TEXT("\"Rat\" (ratman) by BaldricBell (sketchfab.com), CC BY 4.0. Changes: rigged clips retargeted.\n");
	S += TEXT("\"Rat Multi Animations\" by Peter.Nox.\n");
	S += TEXT("3D models from the Meshy community (meshy.ai), CC BY 4.0, modified (split, decimated, rescaled, recoloured, rigged): weapons, Crimson Kitsune Guardian, Will O Wisp and town props.\n");
	S += TEXT("\"Boxers\" by Carlos.Maciel (sketchfab.com), CC BY 4.0.\n\n");
	// metal_music pack (7 Dec 2026): CC BY 4.0 requires naming the artist.
	S += TEXT("MUSIC\n");
	S += TEXT("Music by Alexander Nakarada (creatorchords.com), licensed under CC BY 4.0 (creativecommons.org/licenses/by/4.0):\n");
	S += TEXT("Forsaken Sanctum, Wrath, Armageddon, Battle Metal, Into Battle, Hellfire, Blood & Steel, Stormpath.\n");
	S += TEXT("Changes: silence trimmed, fade-out added, loudness matched, re-encoded.\n");
	S += TEXT("\"Cold Moonlit Dread\", \"The Shadowed Cathedral\", \"The Bell's Last Toll\": Whitie Games, made with Suno AI.\n\n");
	// game_font pack (8 Dec 2026): both fonts are SIL Open Font License 1.1 derivatives (licence texts in Tools/game_font/licenses).
	S += TEXT("FONTS\n");
	S += TEXT("Deathless Royal: based on Cinzel by Natanael Gama (The Cinzel Project Authors), SIL Open Font License 1.1. Changes: blade cut, renamed.\n");
	S += TEXT("Deathless Text: based on Alegreya Sans by Juan Pablo del Peral (Huerta Tipografica), SIL Open Font License 1.1. Changes: rescaled, condensed, tabular digits, UI symbols, renamed.\n\n");
	S += TEXT("Made with Unreal Engine. Unreal and its logo are Epic Games' trademarks or registered trademarks.\n");
	return FText::FromString(S);
}

// The menu page lives here so SDLMenu.cpp only gets a button and a switcher slot.
TSharedRef<SWidget> SDLMenu::BuildCreditsPage()
{
	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).MaxDesiredHeight(520.f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 14.f, 0.f))
				[
					SNew(STextBlock)
					.Text(DLCredits::BuildCreditsText())   // built once when the menu is made
					.Font(DLRoyalSlate::DefaultFontStyle("Regular", 11))
					.ColorAndOpacity(FLinearColor(0.86f, 0.80f, 0.68f))
					.AutoWrapText(true)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 12.f, 0.f, 0.f)
		[
			MenuButton(LOCTEXT("Back", "BACK"), FOnClicked::CreateLambda([this]() { ShowPage(EDLMenuPage::Main); return FReply::Handled(); }), 220.f)
		];
	return PageFrame(LOCTEXT("CreditsTitle", "CREDITS"), Content, 760.f);
}

#undef LOCTEXT_NAMESPACE
