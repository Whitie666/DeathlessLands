// Automation tests: DeathlessLands.Creator.* (Session Frontend > Automation). Pure checks, no world needed.
#include "Misc/AutomationTest.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "CharacterCreator/DLCreatorSave.h"
#include "Misc/Base64.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLCreatorMirrorMergeTest, "DeathlessLands.Creator.MirrorMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLCreatorMirrorMergeTest::RunTest(const FString& Parameters)
{
	FRandomStream StreamA(11);
	FRandomStream StreamB(97);
	FDLAppearance Current = FDLAppearance::MakeRandom(StreamA, true);
	Current.Name = TEXT("Keeper");
	Current.bFemale = false;
	Current.Sanitize();

	// What a cheating client might send: everything different.
	FDLAppearance Wanted = FDLAppearance::MakeRandom(StreamB, true);
	Wanted.Name = TEXT("Thief");
	Wanted.bFemale = true;
	Wanted.Skin = FColor(0, 255, 0);
	Wanted.Archetype = EDLWeaponType::None;
	for (uint8& S : Wanted.Sliders) { S = 255; }
	for (uint8& S : Wanted.Face) { S = 0; }
	Wanted.SetHairColor(FColor(200, 40, 40));
	Wanted.EyeColor = FColor(40, 200, 220);
	Wanted.HairLength = 77;
	Wanted.BeardStyle = 1;
	Wanted.BeardLength = 99;
	Wanted.EyeColor2 = FColor(10, 20, 30);
	Wanted.IrisBlend = 200;
	Wanted.IrisSize = 150;
	Wanted.PupilSize = 90;
	Wanted.PupilShape = EDLPupilShape::CatSlit;
	Wanted.IrisPattern = EDLIrisPattern::Flame;
	Wanted.PupilColor = FColor(120, 0, 0);
	Wanted.ScleraColor = FColor(20, 20, 20);
	Wanted.ScleraVeins = 200;
	Wanted.EyeGlow = 180;
	Wanted.bHeterochromia = true;
	Wanted.EyeColorRight = FColor(200, 180, 20);
	Wanted.EyeColor2Right = FColor(90, 20, 140);
	Wanted.EditMakeup(EDLMakeupLayer::Lipstick).Amount = 180;
	Wanted.EditMakeup(EDLMakeupLayer::Eyeliner).Style = 2;
	Wanted.EditMakeup(EDLMakeupLayer::Eyeliner).Amount = 220;

	const FDLAppearance Out = DLCreator::MergeMirrorLook(Current, Wanted);

	// Kept from the living hero.
	TestEqual(TEXT("name kept"), Out.Name, Current.Name);
	TestTrue(TEXT("sex kept"), Out.bFemale == Current.bFemale);
	TestTrue(TEXT("skin kept"), Out.Skin == Current.Skin);
	TestTrue(TEXT("body kept"), Out.Sliders == Current.Sliders);
	TestTrue(TEXT("face kept"), Out.Face == Current.Face);
	TestEqual(TEXT("archetype kept"), (int32)Out.Archetype, (int32)Current.Archetype);

	// Taken from the mirror.
	TestTrue(TEXT("hair colour taken"), Out.HairColor == FColor(200, 40, 40));
	TestTrue(TEXT("eye colour taken"), Out.EyeColor == FColor(40, 200, 220));
	TestEqual(TEXT("hair length taken"), (int32)Out.HairLength, 77);
	TestEqual(TEXT("beard length taken"), (int32)Out.BeardLength, 99);
	TestTrue(TEXT("iris border colour taken"), Out.EyeColor2 == FColor(10, 20, 30));
	TestEqual(TEXT("iris blend taken"), (int32)Out.IrisBlend, 200);
	TestEqual(TEXT("iris size taken"), (int32)Out.IrisSize, 150);
	TestEqual(TEXT("pupil size taken"), (int32)Out.PupilSize, 90);
	TestTrue(TEXT("pupil shape taken"), Out.PupilShape == EDLPupilShape::CatSlit);
	TestTrue(TEXT("iris pattern taken"), Out.IrisPattern == EDLIrisPattern::Flame);
	TestTrue(TEXT("pupil colour taken"), Out.PupilColor == FColor(120, 0, 0));
	TestTrue(TEXT("sclera colour taken"), Out.ScleraColor == FColor(20, 20, 20));
	TestEqual(TEXT("sclera veins taken"), (int32)Out.ScleraVeins, 200);
	TestEqual(TEXT("eye glow taken"), (int32)Out.EyeGlow, 180);
	TestTrue(TEXT("heterochromia taken"), Out.bHeterochromia);
	TestTrue(TEXT("right eye colour taken"), Out.EyeColorRight == FColor(200, 180, 20));
	TestTrue(TEXT("right eye border colour taken"), Out.EyeColor2Right == FColor(90, 20, 140));
	TestEqual(TEXT("makeup has every layer"), Out.Makeup.Num(), (int32)EDLMakeupLayer::Count);
	TestEqual(TEXT("lipstick taken"), (int32)Out.GetMakeup(EDLMakeupLayer::Lipstick).Amount, 180);
	TestEqual(TEXT("eyeliner style taken"), (int32)Out.GetMakeup(EDLMakeupLayer::Eyeliner).Style, 2);
	TestEqual(TEXT("eyeliner amount taken"), (int32)Out.GetMakeup(EDLMakeupLayer::Eyeliner).Amount, 220);

	// Merging twice changes nothing more, and a merge with itself is the identity.
	TestTrue(TEXT("merge is stable"), DLCreator::MergeMirrorLook(Out, Wanted) == Out);
	TestTrue(TEXT("self merge is identity"), DLCreator::MergeMirrorLook(Out, Out) == Out);

	// Survives the trip over the wire.
	FDLAppearance Decoded;
	TestTrue(TEXT("encodes"), FDLAppearance::Decode(Out.Encode(), Decoded));
	TestTrue(TEXT("decode round trip"), DLCreator::MergeMirrorLook(Out, Decoded) == Out);

	// A female hero cannot get a beard from the mirror.
	FDLAppearance Her = Current;
	Her.bFemale = true;
	Her.Sanitize();
	TestEqual(TEXT("no beard for a female hero"), (int32)DLCreator::MergeMirrorLook(Her, Wanted).BeardStyle, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLCreatorRespawnHoldTest, "DeathlessLands.Creator.RespawnHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLCreatorRespawnHoldTest::RunTest(const FString& Parameters)
{
	// Death screen first, whatever the player does.
	TestFalse(TEXT("not before the min delay, even when chosen"), DLCreator::ShouldRespawnNow(2.f, true, 6.f, 180.f));
	// Then as soon as the player chose.
	TestTrue(TEXT("chosen after the min delay"), DLCreator::ShouldRespawnNow(6.f, true, 6.f, 180.f));
	TestFalse(TEXT("still waiting for the player"), DLCreator::ShouldRespawnNow(60.f, false, 6.f, 180.f));
	// Or when the server stops waiting.
	TestTrue(TEXT("timeout"), DLCreator::ShouldRespawnNow(180.f, false, 6.f, 180.f));
	// A timeout shorter than the min delay still keeps the min delay.
	TestFalse(TEXT("timeout never beats the min delay"), DLCreator::ShouldRespawnNow(3.f, false, 6.f, 1.f));
	TestTrue(TEXT("short timeout after the min delay"), DLCreator::ShouldRespawnNow(6.f, false, 6.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLCreatorAccessoryHeadgearTest, "DeathlessLands.Creator.AccessoryHeadgear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLCreatorAccessoryHeadgearTest::RunTest(const FString& Parameters)
{
	// Every creator accessory has its own Helmet base, and the base leads back to it.
	const int32 Num = DLCreator::GetAccessories().Num();
	TestTrue(TEXT("fits the 8-bit mask"), Num <= 8);
	TSet<FName> Seen;
	for (int32 i = 0; i < Num; ++i)
	{
		const FName Base = DLCreator::GetAccessoryBaseId(i);
		TestFalse(*FString::Printf(TEXT("accessory %d has a base"), i), Base.IsNone());
		TestTrue(TEXT("base is a Helmet base"), Base.ToString().StartsWith(TEXT("Base_Helmet_")));
		TestEqual(TEXT("base maps back"), DLCreator::FindAccessoryForBase(Base), i);
		TestFalse(TEXT("bases are unique"), Seen.Contains(Base));
		Seen.Add(Base);
	}
	TestEqual(TEXT("ordinary helmet is no accessory"), DLCreator::FindAccessoryForBase(TEXT("Base_Helmet_Cloth")), (int32)INDEX_NONE);
	TestEqual(TEXT("none is no accessory"), DLCreator::FindAccessoryForBase(NAME_None), (int32)INDEX_NONE);

	// Heroes never get creator accessories (random looks); the mirror cannot add them.
	for (int32 Seed = 0; Seed < 64; ++Seed)
	{
		FRandomStream Stream(Seed);
		const FDLAppearance Hero = FDLAppearance::MakeRandom(Stream, true);
		if (Hero.Accessories != 0)
		{
			AddError(FString::Printf(TEXT("random hero %d has accessories"), Seed));
			break;
		}
	}
	FRandomStream S1(5);
	const FDLAppearance Current = FDLAppearance::MakeRandom(S1, true);
	FDLAppearance Wanted = Current;
	Wanted.Accessories = 0x3F;
	TestEqual(TEXT("mirror keeps no accessories"), (int32)DLCreator::MergeMirrorLook(Current, Wanted).Accessories, 0);
	return true;
}

namespace
{
	// Every field added with the eye and makeup update, away from its default.
	void SetAllExtras(FDLAppearance& A)
	{
		A.EyeColor2 = FColor(11, 22, 33);
		A.IrisBlend = 201;
		A.IrisSize = 77;
		A.PupilSize = 199;
		A.PupilShape = EDLPupilShape::Hourglass;
		A.IrisPattern = EDLIrisPattern::Crystal;
		A.PupilColor = FColor(44, 55, 66);
		A.ScleraColor = FColor(150, 160, 230);
		A.ScleraVeins = 3;
		A.EyeGlow = 250;
		A.bHeterochromia = true;
		A.EyeColorRight = FColor(1, 2, 3);
		A.EyeColor2Right = FColor(250, 240, 230);
		for (int32 Layer = 0; Layer < (int32)EDLMakeupLayer::Count; ++Layer)
		{
			FDLMakeupLayer& L = A.EditMakeup((EDLMakeupLayer)Layer);
			L.Style = 1;
			L.Amount = (uint8)(40 + Layer * 30);
			L.Gloss = (uint8)(200 - Layer * 20);
			L.Color = FColor((uint8)(10 + Layer), (uint8)(100 + Layer), (uint8)(200 + Layer));
		}
		A.SetSlider(EDLBodySlider::ArmLength, 0.5f);
		A.SetSlider(EDLBodySlider::ArmThickness, -0.5f);
		A.SetSlider(EDLBodySlider::HandSize, 0.25f);
		A.SetSlider(EDLBodySlider::Calves, -0.75f);
		A.SetSlider(EDLBodySlider::FootWidth, 1.f);
		for (int32 i = (int32)EDLFaceSlider::LipFullness + 1; i < (int32)EDLFaceSlider::Count; ++i)
		{
			A.SetFace((EDLFaceSlider)i, -0.5f + 0.1f * (i - (int32)EDLFaceSlider::LipFullness));
		}
	}

	bool DecodeBytes(const FString& Text, TArray<uint8>& Out)
	{
		FString B64 = Text;
		B64.ReplaceCharInline(TEXT('-'), TEXT('+'));
		B64.ReplaceCharInline(TEXT('_'), TEXT('/'));
		while (B64.Len() % 4 != 0)
		{
			B64.AppendChar(TEXT('='));
		}
		return FBase64::Decode(B64, Out);
	}

	FString EncodeBytes(const TArray<uint8>& Bytes)
	{
		FString Text = FBase64::Encode(Bytes);
		Text.ReplaceCharInline(TEXT('+'), TEXT('-'));
		Text.ReplaceCharInline(TEXT('/'), TEXT('_'));
		Text.ReplaceInline(TEXT("="), TEXT(""));
		return Text;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLCreatorExtraRoundTripTest, "DeathlessLands.Creator.ExtraRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLCreatorExtraRoundTripTest::RunTest(const FString& Parameters)
{
	FRandomStream Stream(1234);
	FDLAppearance A = FDLAppearance::MakeRandom(Stream, true);
	A.Name = TEXT("Roundtrip");
	SetAllExtras(A);
	A.Sanitize();
	TestTrue(TEXT("extras differ from the defaults"), A != FDLAppearance::MakeDefault(A.bFemale));

	// Every new field survives the encoded form.
	const FString Text = A.Encode();
	FDLAppearance Decoded;
	TestTrue(TEXT("decodes"), FDLAppearance::Decode(Text, Decoded));
	TestTrue(TEXT("round trip keeps every field"), Decoded == A);
	TestTrue(TEXT("pupil shape kept"), Decoded.PupilShape == EDLPupilShape::Hourglass);
	TestEqual(TEXT("freckles amount kept"), (int32)Decoded.GetMakeup(EDLMakeupLayer::Freckles).Amount, 40 + 5 * 30);

	// The same look without the X block (as saved before it): the new eye and makeup fields come back as defaults.
	TArray<uint8> Bytes;
	TestTrue(TEXT("base64 decodes"), DecodeBytes(Text, Bytes));
	const int32 ExtraBytes = 2 + 23 + 1 + 6 * (int32)EDLMakeupLayer::Count;
	if (TestTrue(TEXT("encoded form ends with the X block"), Bytes.Num() > ExtraBytes && Bytes[Bytes.Num() - ExtraBytes] == 0x58))
	{
		Bytes.SetNum(Bytes.Num() - ExtraBytes);
		FDLAppearance Old;
		TestTrue(TEXT("old form decodes"), FDLAppearance::Decode(EncodeBytes(Bytes), Old));
		FDLAppearance Expected = A;
		const FColor KeepIris = Expected.EyeColor;
		Expected.CopyEyesFrom(FDLAppearance());
		Expected.EyeColor = KeepIris; // older than the X block
		Expected.ClearMakeup();
		Expected.Sanitize();
		TestTrue(TEXT("old form gives the defaults for the new fields"), Old == Expected);
		TestEqual(TEXT("old form: no makeup"), (int32)Old.GetMakeup(EDLMakeupLayer::Lipstick).Amount, 0);
		TestTrue(TEXT("old form: round pupil"), Old.PupilShape == EDLPupilShape::Round);
		TestFalse(TEXT("old form: one eye colour"), Old.bHeterochromia);
	}

	// Out-of-range values are clamped.
	FDLAppearance Bad = A;
	Bad.PupilShape = (EDLPupilShape)250;
	Bad.IrisPattern = (EDLIrisPattern)250;
	Bad.Makeup.SetNum(2);
	Bad.Makeup[0].Style = 99;
	Bad.Makeup[0].Color.A = 7;
	Bad.Sanitize();
	TestEqual(TEXT("pupil shape clamped"), (int32)Bad.PupilShape, (int32)EDLPupilShape::Count - 1);
	TestEqual(TEXT("iris pattern clamped"), (int32)Bad.IrisPattern, (int32)EDLIrisPattern::Count - 1);
	TestEqual(TEXT("makeup padded"), Bad.Makeup.Num(), (int32)EDLMakeupLayer::Count);
	TestEqual(TEXT("style clamped"), (int32)Bad.Makeup[0].Style, DLCreator::GetMakeupLayers()[0].Styles.Num() - 1);
	TestEqual(TEXT("makeup colour opaque"), (int32)Bad.Makeup[0].Color.A, 255);

	// Tables line up with the enums.
	TestEqual(TEXT("pupil shape labels"), DLCreator::GetPupilShapes().Num(), (int32)EDLPupilShape::Count);
	TestEqual(TEXT("iris pattern labels"), DLCreator::GetIrisPatterns().Num(), (int32)EDLIrisPattern::Count);
	TestEqual(TEXT("makeup layers"), DLCreator::GetMakeupLayers().Num(), (int32)EDLMakeupLayer::Count);
	for (int32 i = 0; i < DLCreator::GetMakeupLayers().Num(); ++i)
	{
		TestEqual(TEXT("makeup layer order"), (int32)DLCreator::GetMakeupLayers()[i].Layer, i);
	}
	TestTrue(TEXT("face sculpt slider"), DLCreator::IsSculptFace((int32)EDLFaceSlider::FaceWidth));
	TestTrue(TEXT("new face sculpt slider"), DLCreator::IsSculptFace((int32)EDLFaceSlider::Earlobe));
	TestFalse(TEXT("mixer is no sculpt slider"), DLCreator::IsSculptFace((int32)EDLFaceSlider::Gender));
	TestFalse(TEXT("out of range"), DLCreator::IsSculptFace((int32)EDLFaceSlider::Count));
	TestEqual(TEXT("every face slider has a row"), DLCreator::GetFaceSliders().Num(), (int32)EDLFaceSlider::Count);
	TestEqual(TEXT("every body slider has a row"), DLCreator::GetSliders().Num(), (int32)EDLBodySlider::Count);

	// Makeup presets: a preset puts its layers on and turns the others off; every preset survives the encoded form.
	for (int32 P = 0; P < DLCreator::GetMakeupPresets().Num(); ++P)
	{
		FDLAppearance M = A;
		DLCreator::ApplyMakeupPreset(M, P);
		M.Sanitize();
		int32 Listed = 0;
		for (const TPair<EDLMakeupLayer, FDLMakeupLayer>& L : DLCreator::GetMakeupPresets()[P].Layers)
		{
			Listed |= 1 << (int32)L.Key;
		}
		for (int32 Layer = 0; Layer < (int32)EDLMakeupLayer::Count; ++Layer)
		{
			if (!(Listed & (1 << Layer)))
			{
				TestEqual(TEXT("unlisted layer off"), (int32)M.GetMakeup((EDLMakeupLayer)Layer).Amount, 0);
			}
		}
		FDLAppearance MD;
		TestTrue(TEXT("preset look decodes"), FDLAppearance::Decode(M.Encode(), MD) && MD == M);
	}

	// Partial presets.
	FDLAppearance Target = FDLAppearance::MakeDefault(false);
	Target.Name = TEXT("Target");
	DLCreator::ApplyPartialPreset(Target, A, DLCreator::PresetKindEyes);
	TestTrue(TEXT("eyes preset: eyes"), Target.EyeColor == A.EyeColor && Target.PupilShape == A.PupilShape && Target.EyeColorRight == A.EyeColorRight);
	TestTrue(TEXT("eyes preset: face untouched"), Target.Face == FDLAppearance::MakeDefault(false).Face);
	TestEqual(TEXT("eyes preset: no makeup"), (int32)Target.GetMakeup(EDLMakeupLayer::Lipstick).Amount, 0);
	DLCreator::ApplyPartialPreset(Target, A, DLCreator::PresetKindMakeup);
	TestTrue(TEXT("makeup preset"), Target.Makeup == A.Makeup);
	DLCreator::ApplyPartialPreset(Target, A, DLCreator::PresetKindFace);
	TestTrue(TEXT("face preset"), Target.Face == A.Face);
	TestTrue(TEXT("face preset: body untouched"), Target.Sliders == FDLAppearance::MakeDefault(false).Sliders);
	DLCreator::ApplyPartialPreset(Target, A, DLCreator::PresetKindFull);
	TestEqual(TEXT("full preset keeps the name"), Target.Name, FString(TEXT("Target")));
	FDLAppearance Renamed = A;
	Renamed.Name = TEXT("Target");
	TestTrue(TEXT("full preset takes the rest"), Target == Renamed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLCreatorTownsfolkSeedsStableTest, "DeathlessLands.Creator.TownsfolkSeedsStable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLCreatorTownsfolkSeedsStableTest::RunTest(const FString& Parameters)
{
	// The newest rolls (eyes, makeup, new sliders) come last from a stream of their own: with or without them, every
	// older field of a seed is the same, so townsfolk keep their looks.
	const bool bWasDisabled = DLCreator::GDisableExtraRolls;
	for (const bool bHero : { false, true })
	{
		for (int32 Seed = 0; Seed < 16; ++Seed)
		{
			FRandomStream StreamA(Seed);
			FRandomStream StreamB(Seed);
			DLCreator::GDisableExtraRolls = true;
			const FDLAppearance Legacy = FDLAppearance::MakeRandom(StreamA, bHero);
			DLCreator::GDisableExtraRolls = false;
			const FDLAppearance Now = FDLAppearance::MakeRandom(StreamB, bHero);

			const FString What = FString::Printf(TEXT("seed %d%s"), Seed, bHero ? TEXT(" hero") : TEXT(""));
			TestEqual(*(What + TEXT(" name")), Now.Name, Legacy.Name);
			TestTrue(*(What + TEXT(" sex")), Now.bFemale == Legacy.bFemale);
			for (int32 i = 0; i <= (int32)EDLBodySlider::LegLength; ++i)
			{
				TestEqual(*FString::Printf(TEXT("%s body slider %d"), *What, i), (int32)Now.Sliders[i], (int32)Legacy.Sliders[i]);
			}
			for (int32 i = 0; i <= (int32)EDLFaceSlider::LipFullness; ++i)
			{
				TestEqual(*FString::Printf(TEXT("%s face slider %d"), *What, i), (int32)Now.Face[i], (int32)Legacy.Face[i]);
			}
			TestTrue(*(What + TEXT(" skin")), Now.Skin == Legacy.Skin);
			TestEqual(*(What + TEXT(" hair style")), (int32)Now.HairStyle, (int32)Legacy.HairStyle);
			TestTrue(*(What + TEXT(" hair colour")), Now.HairColor == Legacy.HairColor);
			TestTrue(*(What + TEXT(" eye colour")), Now.EyeColor == Legacy.EyeColor);
			TestTrue(*(What + TEXT(" stream left in the same place")), StreamA.GetCurrentSeed() == StreamB.GetCurrentSeed());

			// Without the newest rolls the new sliders stay neutral: the old body loop never reaches them.
			for (int32 i = (int32)EDLBodySlider::LegLength + 1; i < (int32)EDLBodySlider::Count; ++i)
			{
				TestEqual(*FString::Printf(TEXT("%s new body slider %d neutral"), *What, i), (int32)Legacy.Sliders[i], 128);
			}
			if (!bHero)
			{
				// Townsfolk: plain eyes.
				TestTrue(*(What + TEXT(" townsfolk eyes plain")), Now.PupilShape == EDLPupilShape::Round && Now.IrisBlend == 0 && Now.EyeGlow == 0 && !Now.bHeterochromia);
				if (!Now.bFemale)
				{
					TestTrue(*(What + TEXT(" townsman wears no makeup")), Now.Makeup == FDLAppearance().Makeup);
				}
			}
		}
	}
	DLCreator::GDisableExtraRolls = bWasDisabled;
	return true;
}

#endif
