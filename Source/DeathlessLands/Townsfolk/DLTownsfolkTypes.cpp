#include "Townsfolk/DLTownsfolkTypes.h"
#include "Gear/DLGearVisualComponent.h"
#include "Gear/DLGearVisualSettings.h"
#include "Townsfolk/DLTownsfolkSettings.h"
#include "Misc/Crc.h"

DEFINE_LOG_CATEGORY(LogDLTownsfolk);

namespace DLTownsfolkPrivate
{
	// Murmur3 finaliser: cheap, well mixed, identical on every machine.
	uint32 TownsfolkMix(uint32 A, uint32 B)
	{
		uint32 H = A ^ (B + 0x9E3779B9u + (A << 6) + (A >> 2));
		H ^= H >> 16; H *= 0x85EBCA6Bu;
		H ^= H >> 13; H *= 0xC2B2AE35u;
		H ^= H >> 16;
		return H;
	}

	// Map iteration order is the import order; sort the keys so every machine walks them the same way.
	template <typename V>
	TArray<FName> TownsfolkSortedKeys(const TMap<FName, V>& Map)
	{
		TArray<FName> Keys;
		Map.GetKeys(Keys);
		Keys.Sort([](const FName& X, const FName& Y) { return X.LexicalLess(Y); });
		return Keys;
	}

	/** Weighted pick from a name -> weight map, each weight times Bias(name). None when empty or all weights are 0. */
	template <typename BiasFn>
	FName TownsfolkPickWeighted(const TMap<FName, float>& Map, FRandomStream& S, BiasFn Bias)
	{
		const TArray<FName> Keys = TownsfolkSortedKeys(Map);
		float Total = 0.f;
		for (const FName& K : Keys) { Total += FMath::Max(0.f, Map.FindChecked(K) * Bias(K)); }
		const float Roll = S.FRand() * Total;   // always draw, so the stream advances the same way when Total is 0
		if (Total <= 0.f)
		{
			return NAME_None;
		}
		float Acc = 0.f;
		for (const FName& K : Keys)
		{
			Acc += FMath::Max(0.f, Map.FindChecked(K) * Bias(K));
			if (Roll < Acc) { return K; }
		}
		return Keys.Last();
	}

	FName TownsfolkPickWeighted(const TMap<FName, float>& Map, FRandomStream& S)
	{
		return TownsfolkPickWeighted(Map, S, [](FName) { return 1.f; });
	}

	const FDLTownsfolkTint* TownsfolkPickTint(const TArray<FDLTownsfolkTint>& Tints, FRandomStream& S)
	{
		float Total = 0.f;
		for (const FDLTownsfolkTint& T : Tints) { Total += FMath::Max(0.f, T.Weight); }
		const float Roll = S.FRand() * Total;
		float Acc = 0.f;
		for (const FDLTownsfolkTint& T : Tints)
		{
			Acc += FMath::Max(0.f, T.Weight);
			if (Roll < Acc) { return &T; }
		}
		return Tints.Num() ? &Tints.Last() : nullptr;
	}

	FColor TownsfolkJitter(const FColor& In, FRandomStream& S, float Amount)
	{
		const FLinearColor HSV = FLinearColor::FromSRGBColor(In).LinearRGBToHSV();
		FLinearColor Out = HSV;
		Out.G = FMath::Clamp(HSV.G * S.FRandRange(1.f - Amount, 1.f + Amount), 0.f, 1.f);
		Out.B = FMath::Clamp(HSV.B * S.FRandRange(1.f - Amount, 1.f + Amount), 0.f, 1.f);
		return Out.HSVToLinearRGB().ToFColor(true);
	}

	struct FBuildRange { EDLBodySlider Slider; float Min; float Max; };

	TArray<FBuildRange> TownsfolkBuildRanges(EDLTownsfolkBuild Build)
	{
		using B = EDLBodySlider;
		switch (Build)
		{
		case EDLTownsfolkBuild::Thin:  return { { B::Weight, -0.75f, -0.35f }, { B::Belly, -0.7f, -0.3f }, { B::Muscle, -0.6f, -0.1f } };
		case EDLTownsfolkBuild::Heavy: return { { B::Weight, 0.4f, 0.8f }, { B::Belly, 0.35f, 0.8f }, { B::Thighs, 0.2f, 0.6f } };
		case EDLTownsfolkBuild::Burly: return { { B::Muscle, 0.45f, 0.85f }, { B::Shoulders, 0.4f, 0.8f }, { B::Weight, 0.1f, 0.45f }, { B::Neck, 0.2f, 0.6f } };
		case EDLTownsfolkBuild::Round: return { { B::Belly, 0.6f, 0.95f }, { B::Weight, 0.5f, 0.9f }, { B::Muscle, -0.4f, 0.f } };
		case EDLTownsfolkBuild::Small: return { { B::Height, -0.95f, -0.55f }, { B::Shoulders, -0.5f, -0.1f } };
		case EDLTownsfolkBuild::Tall:  return { { B::Height, 0.55f, 0.95f } };
		case EDLTownsfolkBuild::Average: return { { B::Weight, -0.2f, 0.2f }, { B::Muscle, -0.2f, 0.2f } };
		default: return {};
		}
	}

	const FColor TownsfolkGreys[] = { FColor(150, 146, 140), FColor(185, 182, 178), FColor(212, 210, 206), FColor(120, 116, 110), FColor(232, 230, 226) };
}

namespace DLTownsfolk
{
	using namespace DLTownsfolkPrivate;

	int32 MakeSeed(FName SpawnRow, int32 Slot, int32 GlobalSalt)
	{
		const FString Key = SpawnRow.ToString().ToLower();
		const uint32 Crc = FCrc::StrCrc32(*Key);
		// creator_mesh_hair (8 Dec): look version 2 re-rolls every townsfolk once (Whitie: regenerate the NPCs with the
		// new hairs). Bump it again to regenerate everyone; GlobalSalt (ini) does the same without a build.
		constexpr uint32 LookVersion = 2;
		return (int32)TownsfolkMix(TownsfolkMix(TownsfolkMix(Crc, (uint32)Slot), (uint32)GlobalSalt), LookVersion);
	}

	int32 FindGroomStyle(FName Name)
	{
		if (Name.IsNone())
		{
			return INDEX_NONE;
		}
		const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
		for (int32 i = 0; i < Styles.Num(); ++i)
		{
			const bool bMatch = Styles[i].Name ? Name.ToString().Equals(Styles[i].Name, ESearchCase::IgnoreCase)
				: Name.ToString().Equals(TEXT("Bald"), ESearchCase::IgnoreCase);
			if (bMatch || Name.ToString().Equals(Styles[i].Label, ESearchCase::IgnoreCase))
			{
				return i;
			}
		}
		return INDEX_NONE;
	}

	int32 FindFacePreset(FName Label)
	{
		const TArray<DLCreator::FFacePreset>& Presets = DLCreator::GetFacePresets();
		for (int32 i = 0; i < Presets.Num(); ++i)
		{
			if (Label.ToString().Equals(Presets[i].Label, ESearchCase::IgnoreCase)) { return i; }
		}
		return INDEX_NONE;
	}

	int32 FindAccessory(FName Label)
	{
		const TArray<DLCreator::FAccessory>& Table = DLCreator::GetAccessories();
		for (int32 i = 0; i < Table.Num() && i < 8; ++i)
		{
			if (Label.ToString().Equals(Table[i].Label, ESearchCase::IgnoreCase)) { return i; }
		}
		return INDEX_NONE;
	}

	bool ParseBodySlider(FName Name, EDLBodySlider& Out)
	{
		const UEnum* Enum = StaticEnum<EDLBodySlider>();
		const int64 Value = Enum ? Enum->GetValueByName(Name) : INDEX_NONE;
		if (Value == INDEX_NONE || Value >= (int64)EDLBodySlider::Count)
		{
			return false;
		}
		Out = (EDLBodySlider)Value;
		return true;
	}

	FName StyleOfLookRow(FName LookRow)
	{
		FString S = LookRow.ToString(), Left, Right;
		return S.Split(TEXT("_"), &Left, &Right, ESearchCase::CaseSensitive, ESearchDir::FromEnd) ? FName(*Right) : NAME_None;
	}

	void Roll(int32 Seed, const FDLTownsfolkSpawnRow& Spawn, const FDLTownsfolkProfileRow& Profile, const FDLTownsfolkRegionRow* Region, FDLTownsfolkLook& Out)
	{
		Out = FDLTownsfolkLook();
		FRandomStream S(Seed);

		// ---- sex, then the creator's own randomiser for that sex ----
		const bool bFemale = Spawn.Sex == EDLTownsfolkSex::Female ? true : Spawn.Sex == EDLTownsfolkSex::Male ? false : S.FRand() < Profile.FemaleChance;
		FDLAppearance A;
		bool bGot = false;
		for (int32 Try = 0; Try < 24 && !bGot; ++Try)
		{
			FRandomStream R((int32)TownsfolkMix((uint32)Seed, 0x51ED27u + (uint32)Try));
			A = FDLAppearance::MakeRandom(R);
			bGot = A.bFemale == bFemale;
		}
		if (!bGot)
		{
			A = FDLAppearance::MakeDefault(bFemale);   // 1 in 16 million
		}
		A.Name.Reset();   // display names come from the quest pack
		A.Archetype = EDLWeaponType::None;

		// ---- body: squeeze the creator's random values into this profile's sane ranges ----
		const TMap<FName, FVector2D>& Ranges = bFemale ? Profile.BodyRangesFemale : Profile.BodyRangesMale;
		for (const FName& Key : TownsfolkSortedKeys(Ranges))
		{
			EDLBodySlider Slider;
			if (!ParseBodySlider(Key, Slider))
			{
				continue;
			}
			const FVector2D R = Ranges.FindChecked(Key);
			const float T = (A.GetSlider(Slider) + 1.f) * 0.5f;
			A.SetSlider(Slider, FMath::Lerp(FMath::Min(R.X, R.Y), FMath::Max(R.X, R.Y), T));
		}
		for (const FBuildRange& B : TownsfolkBuildRanges(Spawn.Build))
		{
			A.SetSlider(B.Slider, S.FRandRange(B.Min, B.Max));
		}
		const bool bOld = Spawn.Age == EDLTownsfolkAge::Old || Spawn.Age == EDLTownsfolkAge::VeryOld;
		if (bOld)
		{
			const float Amount = Spawn.Age == EDLTownsfolkAge::VeryOld ? 1.f : 0.6f;
			A.SetSlider(EDLBodySlider::Muscle, A.GetSlider(EDLBodySlider::Muscle) - 0.35f * Amount);
			A.SetSlider(EDLBodySlider::Height, A.GetSlider(EDLBodySlider::Height) - 0.25f * Amount);
			A.SetSlider(EDLBodySlider::ChestLift, A.GetSlider(EDLBodySlider::ChestLift) - 0.5f * Amount);
			A.SetSlider(EDLBodySlider::ButtLift, A.GetSlider(EDLBodySlider::ButtLift) - 0.4f * Amount);
			A.SetSlider(EDLBodySlider::LegLength, A.GetSlider(EDLBodySlider::LegLength) - 0.3f * Amount);
		}
		A.SetSlider(EDLBodySlider::Jiggle, -1.f);   // townsfolk never run the jiggle springs

		// ---- face: a preset as the base, the creator's random sculpt on top ----
		{
			int32 Preset = FindFacePreset(Spawn.FacePreset);
			const FName Picked = TownsfolkPickWeighted(Profile.FacePresets, S);
			if (Preset == INDEX_NONE)
			{
				Preset = FindFacePreset(Picked);
			}
			const float Strength = S.FRandRange(Profile.PresetStrength.X, FMath::Max(Profile.PresetStrength.X, Profile.PresetStrength.Y));
			TArray<float> Base;
			Base.Init(0.f, DLCreator::NumSculptFace);
			if (DLCreator::GetFacePresets().IsValidIndex(Preset))
			{
				for (const TPair<EDLFaceSlider, float>& V : DLCreator::GetFacePresets()[Preset].Values)
				{
					if ((int32)V.Key < DLCreator::NumSculptFace) { Base[(int32)V.Key] = V.Value * Strength; }
				}
			}
			for (int32 i = 0; i < DLCreator::NumSculptFace; ++i)
			{
				A.SetFace((EDLFaceSlider)i, FMath::Clamp(Base[i] + A.GetFace((EDLFaceSlider)i) * Profile.SculptStrength, -1.f, 1.f));
			}
			if (bOld)
			{
				A.SetFace(EDLFaceSlider::Gender, A.GetFace(EDLFaceSlider::Gender) * 0.6f);
			}
		}

		// ---- skin ----
		if (const FDLTownsfolkTint* Tone = Region ? TownsfolkPickTint(Region->SkinTones, S) : nullptr)
		{
			A.Skin = TownsfolkJitter(FColor::FromHex(Tone->Hex), S, 0.05f);
		}
		else
		{
			// No region theme: natural tones only (the creator's randomiser allows any hue, townsfolk do not).
			const float T = S.FRand();
			A.Skin = FLinearColor::LerpUsingHSV(FLinearColor(0.93f, 0.74f, 0.62f), FLinearColor(0.20f, 0.11f, 0.07f), T * T).ToFColor(true);
		}
		A.Skin.A = 255;

		// ---- hair ----
		{
			const FName Picked = TownsfolkPickWeighted(bFemale ? Profile.HairFemale : Profile.HairMale, S);
			int32 Style = FindGroomStyle(Spawn.Hair);
			if (Style == INDEX_NONE) { Style = FindGroomStyle(Picked); }
			// creator_mesh_hair: most townsfolk now wear one of the new mesh hairs (cheap at any distance, never bald
			// in crowds), weighted per sex; a hair set on the spawn row itself always wins.
			{
				const float MeshRoll = S.FRand();
				const float MeshPick = S.FRand();
				const UDLTownsfolkSettings* TS = GetDefault<UDLTownsfolkSettings>();
				const float Chance = TS ? TS->MeshHairChance : 0.f;
				if (FindGroomStyle(Spawn.Hair) == INDEX_NONE && MeshRoll < Chance && Spawn.Age != EDLTownsfolkAge::VeryOld)
				{
					const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
					float Total = 0.f;
					for (const DLCreator::FGroomStyle& G : Styles)
					{
						Total += G.IsMeshHair() ? FMath::Max(bFemale ? G.NpcFemale : G.NpcMale, 0.f) : 0.f;
					}
					float Left = MeshPick * Total;
					for (int32 i = 0; i < Styles.Num() && Total > 0.f; ++i)
					{
						const float W = Styles[i].IsMeshHair() ? FMath::Max(bFemale ? Styles[i].NpcFemale : Styles[i].NpcMale, 0.f) : 0.f;
						if (W > 0.f && (Left -= W) <= 0.f)
						{
							Style = i;
							break;
						}
					}
				}
			}
			if (Style != INDEX_NONE) { A.HairStyle = (uint8)Style; }
			A.HairPartsHidden = 0;
			A.bBrows = true;

			const float Grey = Spawn.Age == EDLTownsfolkAge::VeryOld ? 1.f : Spawn.Age == EDLTownsfolkAge::Old ? 0.8f
				: Spawn.Age == EDLTownsfolkAge::Young ? 0.f : Profile.GreyHairChance;
			const float GreyRoll = S.FRand();
			const FDLTownsfolkTint* HairTint = Region ? TownsfolkPickTint(Region->HairColors, S) : nullptr;
			if (GreyRoll < Grey)
			{
				A.HairColor = TownsfolkGreys[S.RandRange(0, UE_ARRAY_COUNT(TownsfolkGreys) - 1)];
			}
			else if (HairTint)
			{
				A.HairColor = TownsfolkJitter(FColor::FromHex(HairTint->Hex), S, 0.08f);
			}
			A.HairColor.A = 255;

			A.RemoveHair(EDLHairPart::Beard);
			A.RemoveHair(EDLHairPart::Mustache);
			const float BeardRoll = S.FRand();
			const bool bBeard = !bFemale && (Spawn.Beard == 1 || (Spawn.Beard < 0 && BeardRoll < Profile.BeardChance));
			if (bBeard)
			{
				A.AddHair(EDLHairPart::Beard).Color = A.HairColor;
				A.AddHair(EDLHairPart::Mustache).Color = A.HairColor;
			}

			A.Accessories = 0;
			const float AccRoll = S.FRand();
			const FName Acc = TownsfolkPickWeighted(Profile.Accessories, S);
			const int32 AccIndex = FindAccessory(Acc);
			if (AccRoll < Profile.AccessoryChance && AccIndex != INDEX_NONE)
			{
				A.Accessories = (uint8)(1u << AccIndex);
			}
		}

		// ---- worn gear ----
		TArray<FDLTownsfolkGearRule> Rules = Profile.Gear;
		Rules.Sort([](const FDLTownsfolkGearRule& X, const FDLTownsfolkGearRule& Y) { return (int32)X.Slot < (int32)Y.Slot; });
		bool bHas[(int32)EDLGearSlot::Count] = {};
		auto AddPiece = [&](EDLGearSlot Slot, FName ClassName, const TArray<FName>& Styles, uint32 Salt)
		{
			const UEnum* ClassEnum = StaticEnum<EDLArmorClass>();
			const int64 ClassValue = ClassEnum ? ClassEnum->GetValueByName(ClassName) : INDEX_NONE;
			if (ClassValue == INDEX_NONE || ClassValue >= (int64)EDLArmorClass::Count || bHas[(int32)Slot])
			{
				return;
			}
			FDLGearPieceDesc Piece;
			Piece.Slot = Slot;
			Piece.ArmorClass = (EDLArmorClass)ClassValue;
			Piece.Rarity = EDLGearRarity::Common;
			while (Piece.Rarity < Profile.MaxRarity && S.FRand() < Profile.RarityStepChance)
			{
				Piece.Rarity = (EDLGearRarity)((uint8)Piece.Rarity + 1);
			}
			Piece.EnchantLevel = 0;

			// Seed search: the first look seed whose model style suits the person and whose colours suit the region.
			int32 BestSeed = (int32)TownsfolkMix((uint32)Seed, Salt);
			int32 BestScore = -1;
			for (uint32 Try = 0; Try < 24 && BestScore < 3; ++Try)
			{
				Piece.LookSeed = (int32)TownsfolkMix(TownsfolkMix((uint32)Seed, Salt), Try);
				FDLGearResolvedLook Look;
				if (!UDLGearVisualComponent::ResolveLook(Piece, Look))
				{
					break;   // tables missing: keep the first seed
				}
				const bool bStyle = Styles.Num() == 0 || Styles.Contains(StyleOfLookRow(Look.LookRow));
				const bool bPalette = !Region || Region->Palettes.Num() == 0 || Region->Palettes.Contains(Look.PaletteRow);
				const int32 Score = (bStyle ? 2 : 0) + (bPalette ? 1 : 0);
				if (Score > BestScore)
				{
					BestScore = Score;
					BestSeed = Piece.LookSeed;
				}
			}
			Piece.LookSeed = BestSeed;
			Out.Gear.Add(Piece);
			bHas[(int32)Slot] = true;
		};

		// base_clothes (8 Dec): some townsfolk wear one whole outfit (a Chest look that also dresses the slots in its
		// CoversSlots). Decided from its own hash, never from S, so nobody else's look changes.
		if (const UDLTownsfolkSettings* TS = UDLTownsfolkSettings::Get())
		{
			bool bArmoured = false;
			for (const FDLTownsfolkGearRule& Rule : Rules)
			{
				for (const TPair<FName, float>& C : Rule.Classes)
				{
					bArmoured |= Rule.Slot == EDLGearSlot::Chest && C.Value > 0.f && (C.Key == FName(TEXT("Mail")) || C.Key == FName(TEXT("Plate")));
				}
			}
			const float OutfitRoll = (float)(TownsfolkMix((uint32)Seed, 3100u) & 0xFFFFFFu) / 16777216.f;
			const UDataTable* Looks = (!bArmoured && OutfitRoll < TS->OutfitChance && !TS->OutfitSetPrefix.IsEmpty())
				? UDLGearVisualSettings::Get()->Looks.LoadSynchronous() : nullptr;
			if (Looks)
			{
				// Outfit rows with a model for this sex, in table order (same on every machine).
				TArray<const FDLGearLookRow*> Outfits;
				float Total = 0.f;
				Looks->ForeachRow<FDLGearLookRow>(TEXT("DLTownsfolk"), [&](const FName&, const FDLGearLookRow& R)
				{
					const bool bMesh = bFemale ? !R.MeshFemale.IsNull() : !R.MeshMale.IsNull();
					if (R.Slot == EDLGearSlot::Chest && bMesh && R.Weight > 0.f && R.SetId.ToString().StartsWith(TS->OutfitSetPrefix)
						&& (R.Status == FName(TEXT("Ready")) || R.Status == FName(TEXT("NeedsReview"))))
					{
						Outfits.Add(&R);
						Total += R.Weight;
					}
				});
				if (Outfits.Num() > 0)
				{
					float Pick = (float)(TownsfolkMix((uint32)Seed, 3101u) & 0xFFFFFFu) / 16777216.f * Total;
					const FDLGearLookRow* Row = Outfits.Last();
					for (const FDLGearLookRow* R : Outfits)
					{
						Pick -= R->Weight;
						if (Pick <= 0.f) { Row = R; break; }
					}
					FDLGearPieceDesc Piece;
					Piece.Slot = EDLGearSlot::Chest;
					Piece.ArmorClass = Row->ArmorClass;
					Piece.Rarity = EDLGearRarity::Common;
					Piece.SetId = Row->SetId;   // one set per outfit: ResolveLook finds exactly this row
					Piece.LookSeed = (int32)TownsfolkMix((uint32)Seed, 3102u);
					Out.Gear.Add(Piece);
					bHas[(int32)EDLGearSlot::Chest] = true;
					for (const EDLGearSlot C : Row->CoversSlots)
					{
						if ((int32)C < (int32)EDLGearSlot::Count) { bHas[(int32)C] = true; }
					}
				}
			}
		}

		for (const FDLTownsfolkGearRule& Rule : Rules)
		{
			float Chance = Rule.Chance;
			if (Region && Rule.Slot == EDLGearSlot::Coat) { Chance *= Region->CoatChanceMul; }
			if (Region && Rule.Slot == EDLGearSlot::Helmet) { Chance *= Region->HelmetChanceMul; }
			const float ChanceRoll = S.FRand();
			const FName ClassName = TownsfolkPickWeighted(Rule.Classes, S, [Region](FName C)
			{
				const float* Bias = Region ? Region->ClassBias.Find(C) : nullptr;
				return Bias ? *Bias : 1.f;
			});
			if (ChanceRoll < Chance && !ClassName.IsNone())
			{
				AddPiece(Rule.Slot, ClassName, Rule.Styles, 1000u + (uint32)Rule.Slot);
			}
		}
		// Everyone in town wears a top and trousers, whatever the data says.
		static const TArray<FName> PlainStyles = { TEXT("Wrap"), TEXT("Hide") };
		AddPiece(EDLGearSlot::Chest, TEXT("Cloth"), PlainStyles, 2000u);
		AddPiece(EDLGearSlot::Legs, TEXT("Cloth"), PlainStyles, 2001u);

		// ---- animation variety ----
		Out.AnimRate = S.FRandRange(0.92f, 1.08f) * (bOld ? 0.9f : 1.f);
		Out.AnimPhase = S.FRand();

		A.Sanitize();
		Out.Appearance = A;
	}
}
