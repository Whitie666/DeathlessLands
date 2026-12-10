// Automation tests: DeathlessLands.Townsfolk.* (Session Frontend > Automation). Pure roller checks, no world needed.
#include "Misc/AutomationTest.h"
#include "Townsfolk/DLTownsfolkTypes.h"
#include "Townsfolk/DLTownsfolkSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DLTownsfolkTestsPrivate
{
	FDLTownsfolkProfileRow MakeTestProfile()
	{
		FDLTownsfolkProfileRow P;
		P.FemaleChance = 0.5f;
		P.BodyRangesFemale.Add(TEXT("Chest"), FVector2D(-0.3f, 0.4f));
		P.BodyRangesMale.Add(TEXT("Bulge"), FVector2D(-0.5f, 0.1f));
		P.FacePresets.Add(TEXT("Soft"), 1.f);
		P.FacePresets.Add(TEXT("Rugged"), 1.f);
		P.HairFemale.Add(TEXT("Ponytail"), 1.f);
		P.HairMale.Add(TEXT("Bald"), 1.f);
		P.MaxRarity = EDLGearRarity::Magic;
		P.RarityStepChance = 0.9f;
		FDLTownsfolkGearRule Coat;
		Coat.Slot = EDLGearSlot::Coat;
		Coat.Chance = 1.f;
		Coat.Classes.Add(TEXT("Leather"), 1.f);
		P.Gear.Add(Coat);
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLTownsfolkRollTest, "DeathlessLands.Townsfolk.Roll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLTownsfolkRollTest::RunTest(const FString& Parameters)
{
	using namespace DLTownsfolkTestsPrivate;
	const FDLTownsfolkProfileRow Profile = MakeTestProfile();
	FDLTownsfolkSpawnRow Spawn;
	Spawn.Profile = TEXT("Test");

	// Same seed, same look (this is what keeps clients in step).
	FDLTownsfolkLook A, B;
	const int32 Seed = DLTownsfolk::MakeSeed(TEXT("NPC_WardenHale"), 0, 0);
	DLTownsfolk::Roll(Seed, Spawn, Profile, nullptr, A);
	DLTownsfolk::Roll(Seed, Spawn, Profile, nullptr, B);
	TestTrue(TEXT("deterministic appearance"), A.Appearance == B.Appearance);
	TestEqual(TEXT("deterministic gear count"), A.Gear.Num(), B.Gear.Num());
	for (int32 i = 0; i < FMath::Min(A.Gear.Num(), B.Gear.Num()); ++i)
	{
		TestTrue(TEXT("deterministic gear piece"), A.Gear[i] == B.Gear[i]);
	}
	TestEqual(TEXT("seed is case-insensitive on the row key"), DLTownsfolk::MakeSeed(TEXT("npc_wardenhale"), 0, 0), Seed);
	TestNotEqual(TEXT("slot changes the seed"), DLTownsfolk::MakeSeed(TEXT("NPC_WardenHale"), 1, 0), Seed);
	TestNotEqual(TEXT("salt changes the seed"), DLTownsfolk::MakeSeed(TEXT("NPC_WardenHale"), 0, 7), Seed);

	int32 Females = 0;
	for (int32 i = 0; i < 200; ++i)
	{
		FDLTownsfolkLook L;
		DLTownsfolk::Roll(DLTownsfolk::MakeSeed(TEXT("AMB_Test"), i, 0), Spawn, Profile, nullptr, L);
		const FDLAppearance& Ap = L.Appearance;
		Females += Ap.bFemale ? 1 : 0;
		bool bChest = false, bLegs = false;
		for (const FDLGearPieceDesc& P : L.Gear)
		{
			bChest |= P.Slot == EDLGearSlot::Chest;
			bLegs |= P.Slot == EDLGearSlot::Legs;
			// base_clothes (8 Dec): a whole-outfit Chest look dresses Legs too (its CoversSlots), so no separate Legs piece.
			const UDLTownsfolkSettings* TS = GetDefault<UDLTownsfolkSettings>();
			bLegs |= P.Slot == EDLGearSlot::Chest && TS && !TS->OutfitSetPrefix.IsEmpty() && P.SetId.ToString().StartsWith(TS->OutfitSetPrefix);
			if (P.Rarity > Profile.MaxRarity) { AddError(TEXT("rarity above the profile cap")); }
			if (P.EnchantLevel != 0) { AddError(TEXT("townsfolk gear must not glow from enchants")); }
		}
		if (!bChest || !bLegs) { AddError(TEXT("every townsfolk wears a chest and legs piece")); }
		if (Ap.bFemale && (Ap.GetSlider(EDLBodySlider::Chest) < -0.31f || Ap.GetSlider(EDLBodySlider::Chest) > 0.41f)) { AddError(TEXT("female chest outside the profile range")); }
		if (!Ap.bFemale && Ap.GetSlider(EDLBodySlider::Bulge) > 0.11f) { AddError(TEXT("male bulge outside the profile range")); }
		// creator_mesh_hair (8 Dec): most townsfolk get a mesh hair over the profile pick, so male hair is Bald or a mesh hair.
		const TArray<DLCreator::FGroomStyle>& Grooms = DLCreator::GetGroomStyles();
		const bool bMeshHair = Grooms.IsValidIndex(Ap.HairStyle) && Grooms[Ap.HairStyle].IsMeshHair();
		if (!Ap.bFemale && Ap.HairStyle != 0 && !bMeshHair) { AddError(TEXT("male hair should be Bald (or a mesh hair) in this profile")); }
		if (Ap.GetSlider(EDLBodySlider::Jiggle) > -0.99f) { AddError(TEXT("townsfolk jiggle should be off")); }
	}
	TestTrue(TEXT("both sexes appear (FemaleChance 0.5)"), Females > 60 && Females < 140);

	Spawn.Sex = EDLTownsfolkSex::Male;
	for (int32 i = 0; i < 20; ++i)
	{
		FDLTownsfolkLook L;
		DLTownsfolk::Roll(i * 7919, Spawn, Profile, nullptr, L);
		TestFalse(TEXT("forced sex: male"), L.Appearance.bFemale);
	}
	TestEqual(TEXT("style of look row"), DLTownsfolk::StyleOfLookRow(TEXT("GL_Chest_Cloth_Wrap")), FName(TEXT("Wrap")));
	TestEqual(TEXT("bald groom"), DLTownsfolk::FindGroomStyle(TEXT("Bald")), 0);
	return true;
}

#endif
