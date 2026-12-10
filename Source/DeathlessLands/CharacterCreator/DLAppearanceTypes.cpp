#include "CharacterCreator/DLAppearanceTypes.h"
#include "Core/DLGameData.h"
#include "Misc/Base64.h"

namespace
{
	constexpr int32 NumSliders = (int32)EDLBodySlider::Count;
	constexpr int32 NumHairParts = (int32)EDLHairPart::Count;
	constexpr int32 NumFace = (int32)EDLFaceSlider::Count;
	constexpr uint8 GroomBlockTag = 0x47; // 'G': strand hair + face block appended after the hair pieces
	constexpr uint8 LookBlockTag = 0x4C;  // 'L': hair length and thickness, eye colour, beard; appended after the accessories
	constexpr uint8 ExtraBlockTag = 0x58; // 'X': eyes (iris, pupil, sclera, glow, other eye) and makeup; the very end
	constexpr uint8 EyeFieldCount = 13;   // fields (not bytes, 23 bytes) of the X block's eye part; new ones go at its end
	constexpr int32 NumMakeup = (int32)EDLMakeupLayer::Count;
	constexpr int32 MakeupLayerBytes = 6; // Style, Amount, Gloss, colour RGB
	// MakeRandom's body loop: the sliders older seeds were rolled with. Never change (townsfolk looks depend on it).
	constexpr int32 NumRandomLegacySliders = (int32)EDLBodySlider::LegLength + 1;

	// A layer as it starts: off, first style, the layer's own colour.
	FDLMakeupLayer DefaultMakeupLayer(int32 Layer)
	{
		FDLMakeupLayer L;
		const TArray<DLCreator::FMakeupLayerInfo>& Infos = DLCreator::GetMakeupLayers();
		if (Infos.IsValidIndex(Layer))
		{
			L.Color = Infos[Layer].DefaultColor;
		}
		return L;
	}

	FDLMakeupLayer MakeLayer(uint8 Style, uint8 Amount, uint8 Gloss, const FColor& Color)
	{
		FDLMakeupLayer L;
		L.Style = Style;
		L.Amount = Amount;
		L.Gloss = Gloss;
		L.Color = FColor(Color.R, Color.G, Color.B, 255);
		return L;
	}

	void PadMakeup(TArray<FDLMakeupLayer>& Makeup)
	{
		while (Makeup.Num() < NumMakeup)
		{
			Makeup.Add(DefaultMakeupLayer(Makeup.Num()));
		}
	}

	// Tiny byte writer/reader for the encoded form.
	struct FByteWriter
	{
		TArray<uint8> Bytes;
		void U8(uint8 V) { Bytes.Add(V); }
		void Color(const FColor& C) { Bytes.Add(C.R); Bytes.Add(C.G); Bytes.Add(C.B); }
	};

	struct FByteReader
	{
		const TArray<uint8>& Bytes;
		int32 Pos = 0;
		bool bOk = true;
		explicit FByteReader(const TArray<uint8>& In) : Bytes(In) {}
		uint8 U8()
		{
			if (Pos >= Bytes.Num())
			{
				bOk = false;
				return 0;
			}
			return Bytes[Pos++];
		}
		FColor Color()
		{
			const uint8 R = U8(), G = U8(), B = U8();
			return FColor(R, G, B, 255);
		}
	};
}

FDLAppearance::FDLAppearance()
{
	Sliders.Init(128, NumSliders);
	Face.Init(128, NumFace);
	for (FColor& Color : HairPartColor)
	{
		Color = HairColor;
	}
	SetFace(EDLFaceSlider::Gender, 0.35f); // women a little more feminine, men a little more masculine than the base head
	PadMakeup(Makeup);
}

const FDLMakeupLayer& FDLAppearance::GetMakeup(EDLMakeupLayer Layer) const
{
	const int32 Index = (int32)Layer;
	if (Makeup.IsValidIndex(Index))
	{
		return Makeup[Index];
	}
	static const TArray<FDLMakeupLayer> Defaults = []()
	{
		TArray<FDLMakeupLayer> Result;
		PadMakeup(Result);
		return Result;
	}();
	return Defaults[FMath::Clamp(Index, 0, NumMakeup - 1)];
}

FDLMakeupLayer& FDLAppearance::EditMakeup(EDLMakeupLayer Layer)
{
	PadMakeup(Makeup);
	return Makeup[FMath::Clamp((int32)Layer, 0, Makeup.Num() - 1)];
}

void FDLAppearance::ClearMakeup()
{
	Makeup.Reset();
	PadMakeup(Makeup);
}

void FDLAppearance::CopyEyesFrom(const FDLAppearance& Other)
{
	EyeColor = Other.EyeColor;
	EyeColor2 = Other.EyeColor2;
	IrisBlend = Other.IrisBlend;
	IrisSize = Other.IrisSize;
	PupilSize = Other.PupilSize;
	PupilShape = Other.PupilShape;
	IrisPattern = Other.IrisPattern;
	PupilColor = Other.PupilColor;
	ScleraColor = Other.ScleraColor;
	ScleraVeins = Other.ScleraVeins;
	EyeGlow = Other.EyeGlow;
	bHeterochromia = Other.bHeterochromia;
	EyeColorRight = Other.EyeColorRight;
	EyeColor2Right = Other.EyeColor2Right;
}

float FDLAppearance::GetFace(EDLFaceSlider Slider) const
{
	const int32 Index = (int32)Slider;
	const uint8 Value = Face.IsValidIndex(Index) ? Face[Index] : 128;
	return FMath::Clamp((Value - 128) / 127.f, -1.f, 1.f);
}

void FDLAppearance::SetFace(EDLFaceSlider Slider, float Value)
{
	while (Face.Num() < NumFace)
	{
		Face.Add(128);
	}
	Face[(int32)Slider] = (uint8)FMath::Clamp(FMath::RoundToInt(128.f + FMath::Clamp(Value, -1.f, 1.f) * 127.f), 0, 255);
}

float FDLAppearance::GetSlider(EDLBodySlider Slider) const
{
	const int32 Index = (int32)Slider;
	const uint8 Value = Sliders.IsValidIndex(Index) ? Sliders[Index] : 128;
	return FMath::Clamp((Value - 128) / 127.f, -1.f, 1.f);
}

float FDLAppearance::GetSlider01(EDLBodySlider Slider) const
{
	return GetSlider(Slider) * 0.5f + 0.5f;
}

void FDLAppearance::SetSlider(EDLBodySlider Slider, float Value)
{
	while (Sliders.Num() < NumSliders)
	{
		Sliders.Add(128); // neutral
	}
	Sliders.SetNum(NumSliders);
	Sliders[(int32)Slider] = (uint8)FMath::Clamp(FMath::RoundToInt(128.f + FMath::Clamp(Value, -1.f, 1.f) * 127.f), 0, 255);
}

const FDLHairPiece* FDLAppearance::FindHair(EDLHairPart Part) const
{
	return Hair.FindByPredicate([Part](const FDLHairPiece& P) { return P.Part == Part; });
}

FDLHairPiece* FDLAppearance::FindHair(EDLHairPart Part)
{
	return Hair.FindByPredicate([Part](const FDLHairPiece& P) { return P.Part == Part; });
}

FDLHairPiece& FDLAppearance::AddHair(EDLHairPart Part)
{
	if (FDLHairPiece* Existing = FindHair(Part))
	{
		return *Existing;
	}
	FDLHairPiece Piece;
	Piece.Part = Part;
	// New pieces take the colour of the hair already on the head.
	if (Hair.Num() > 0)
	{
		Piece.Color = Hair[0].Color;
	}
	return Hair.Add_GetRef(Piece);
}

namespace
{
	// What has no colour of its own carries the hair colour, so two looks that draw the same also compare equal.
	void SyncHairColors(FDLAppearance& A)
	{
		A.HairColor.A = 255;
		for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
		{
			if (!A.HasHairPartColor(Part))
			{
				A.HairPartColor[Part] = A.HairColor;
			}
			A.HairPartColor[Part].A = 255;
		}
		if (!(A.FacialOwnColor & FDLAppearance::BrowOwnColorBit))
		{
			A.BrowColor = A.HairColor;
		}
		if (!(A.FacialOwnColor & FDLAppearance::BeardOwnColorBit))
		{
			A.BeardColor = A.HairColor;
		}
		A.BrowColor.A = 255;
		A.BeardColor.A = 255;
	}
}

void FDLAppearance::SetHairColor(const FColor& Color)
{
	HairColor = Color;
	SyncHairColors(*this);
}

void FDLAppearance::SetHairPartColor(int32 Part, const FColor& Color)
{
	if (Part >= 0 && Part < MaxHairParts)
	{
		HairPartColor[Part] = Color;
		HairPartOwnColor |= (uint8)(1u << Part);
		SyncHairColors(*this);
	}
}

void FDLAppearance::SetBrowColor(const FColor& Color)
{
	BrowColor = Color;
	FacialOwnColor |= BrowOwnColorBit;
	SyncHairColors(*this);
}

void FDLAppearance::SetBeardColor(const FColor& Color)
{
	BeardColor = Color;
	FacialOwnColor |= BeardOwnColorBit;
	SyncHairColors(*this);
}

void FDLAppearance::ClearHairPartColor(int32 Part)
{
	if (Part >= 0 && Part < MaxHairParts)
	{
		HairPartOwnColor &= (uint8)~(1u << Part);
		SyncHairColors(*this);
	}
}

void FDLAppearance::ClearBrowColor()
{
	FacialOwnColor &= (uint8)~BrowOwnColorBit;
	SyncHairColors(*this);
}

void FDLAppearance::ClearBeardColor()
{
	FacialOwnColor &= (uint8)~BeardOwnColorBit;
	SyncHairColors(*this);
}

void FDLAppearance::ClearOwnHairColors()
{
	HairPartOwnColor = 0;
	FacialOwnColor = 0;
	SyncHairColors(*this);
}

void FDLAppearance::RemoveHair(EDLHairPart Part)
{
	Hair.RemoveAll([Part](const FDLHairPiece& P) { return P.Part == Part; });
}

void FDLAppearance::Sanitize()
{
	// Name: printable, no URL control characters, bounded length.
	FString Clean;
	for (const TCHAR Ch : Name)
	{
		if (Clean.Len() >= MaxNameLength)
		{
			break;
		}
		if (FChar::IsAlnum(Ch) || Ch == TEXT(' ') || Ch == TEXT('-') || Ch == TEXT('\''))
		{
			Clean.AppendChar(Ch);
		}
	}
	Name = Clean.TrimStartAndEnd();

	while (Sliders.Num() < NumSliders)
	{
		Sliders.Add(128); // saved before a slider existed: neutral
	}
	Sliders.SetNum(NumSliders);
	Skin.A = 255;

	while (Face.Num() < NumFace)
	{
		Face.Add(128);
	}
	Face.SetNum(NumFace);
	if (HairStyle >= DLCreator::GetGroomStyles().Num())
	{
		HairStyle = 0;
	}
	HairColor.A = 255;
	// Own colours: only for parts the style has.
	{
		const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
		const int32 NumParts = Styles.IsValidIndex(HairStyle) ? FMath::Min(Styles[HairStyle].Parts.Num(), MaxHairParts) : 0;
		HairPartOwnColor &= (uint8)((1u << NumParts) - 1u);
		FacialOwnColor &= (uint8)(BrowOwnColorBit | BeardOwnColorBit);
		SyncHairColors(*this);
	}
	Accessories &= (uint8)((1u << FMath::Min(DLCreator::GetAccessories().Num(), 8)) - 1u);
	EyeColor.A = 255;
	if (BeardStyle >= DLCreator::GetBeardStyles().Num() || bFemale)
	{
		BeardStyle = 0;
	}

	// Hair pieces: known facial parts only, one of each (scalp hair is the groom).
	TArray<FDLHairPiece> CleanHair;
	for (FDLHairPiece& Piece : Hair)
	{
		if ((int32)Piece.Part >= NumHairParts || !DLCreator::GetHairPart(Piece.Part).bFacial)
		{
			continue;
		}
		if (CleanHair.ContainsByPredicate([&Piece](const FDLHairPiece& P) { return P.Part == Piece.Part; }))
		{
			continue;
		}
		Piece.Color.A = 255;
		CleanHair.Add(Piece);
	}
	Hair = MoveTemp(CleanHair);

	if (Archetype != EDLWeaponType::None && !DLCreator::GetArchetypes().Contains(Archetype))
	{
		Archetype = EDLWeaponType::None;
	}

	// Eyes.
	if ((int32)PupilShape >= (int32)EDLPupilShape::Count)
	{
		PupilShape = (EDLPupilShape)((int32)EDLPupilShape::Count - 1);
	}
	if ((int32)IrisPattern >= (int32)EDLIrisPattern::Count)
	{
		IrisPattern = (EDLIrisPattern)((int32)EDLIrisPattern::Count - 1);
	}
	EyeColor2.A = 255;
	PupilColor.A = 255;
	ScleraColor.A = 255;
	EyeColorRight.A = 255;
	EyeColor2Right.A = 255;

	// Makeup: one entry per layer, styles the layer has.
	PadMakeup(Makeup);
	Makeup.SetNum(NumMakeup);
	{
		const TArray<DLCreator::FMakeupLayerInfo>& Infos = DLCreator::GetMakeupLayers();
		for (int32 Layer = 0; Layer < NumMakeup; ++Layer)
		{
			FDLMakeupLayer& L = Makeup[Layer];
			const int32 NumStyles = Infos.IsValidIndex(Layer) ? FMath::Max(1, Infos[Layer].Styles.Num()) : 1;
			L.Style = (uint8)FMath::Min((int32)L.Style, NumStyles - 1);
			L.Color.A = 255;
		}
	}
}

FString FDLAppearance::Encode() const
{
	FByteWriter W;
	W.U8(FormatVersion);
	W.U8(bFemale ? 1 : 0);

	const FTCHARToUTF8 Utf8(*Name.Left(MaxNameLength));
	const int32 NameBytes = FMath::Min(Utf8.Length(), 80);
	W.U8((uint8)NameBytes);
	W.Bytes.Append((const uint8*)Utf8.Get(), NameBytes);

	W.U8((uint8)NumSliders);
	for (int32 i = 0; i < NumSliders; ++i)
	{
		W.U8(Sliders.IsValidIndex(i) ? Sliders[i] : 128);
	}
	W.Color(Skin);
	W.U8((uint8)Archetype);

	const int32 HairCount = FMath::Min(Hair.Num(), NumHairParts);
	W.U8((uint8)HairCount);
	for (int32 i = 0; i < HairCount; ++i)
	{
		const FDLHairPiece& P = Hair[i];
		W.U8((uint8)P.Part);
		W.U8(P.Length);
		W.U8(P.Yaw);
		W.U8(P.Pitch);
		W.U8(P.Roll);
		W.Color(P.Color);
	}

	W.U8(GroomBlockTag);
	W.U8(HairStyle);
	W.Color(HairColor);
	W.U8(HairPartsHidden);
	W.U8(bBrows ? 1 : 0);
	W.U8((uint8)NumFace);
	for (int32 i = 0; i < NumFace; ++i)
	{
		W.U8(Face.IsValidIndex(i) ? Face[i] : 128);
	}
	W.U8(Accessories);
	W.U8(LookBlockTag);
	W.U8(HairLength);
	W.U8(HairThickness);
	W.Color(EyeColor);
	W.U8(BeardStyle);
	W.U8(BeardLength);
	for (const uint8 Part : HairPartLength)
	{
		W.U8(Part);
	}
	// Own colours: the mask, then only the colours it names.
	W.U8(HairPartOwnColor);
	for (int32 Part = 0; Part < MaxHairParts; ++Part)
	{
		if (HasHairPartColor(Part))
		{
			W.Color(HairPartColor[Part]);
		}
	}
	W.U8(FacialOwnColor);
	if (FacialOwnColor & BrowOwnColorBit)
	{
		W.Color(BrowColor);
	}
	if (FacialOwnColor & BeardOwnColorBit)
	{
		W.Color(BeardColor);
	}

	// Eyes and makeup. Eye part: a field count, then the fields in order (newer fields go at its end).
	W.U8(ExtraBlockTag);
	W.U8(EyeFieldCount);
	W.Color(EyeColor2);
	W.U8(IrisBlend);
	W.U8(IrisSize);
	W.U8(PupilSize);
	W.U8((uint8)PupilShape);
	W.U8((uint8)IrisPattern);
	W.Color(PupilColor);
	W.Color(ScleraColor);
	W.U8(ScleraVeins);
	W.U8(EyeGlow);
	W.U8(bHeterochromia ? 1 : 0);
	W.Color(EyeColorRight);
	W.Color(EyeColor2Right);
	// Makeup part: a layer count, then 6 bytes per layer.
	W.U8((uint8)NumMakeup);
	for (int32 Layer = 0; Layer < NumMakeup; ++Layer)
	{
		const FDLMakeupLayer& L = GetMakeup((EDLMakeupLayer)Layer);
		W.U8(L.Style);
		W.U8(L.Amount);
		W.U8(L.Gloss);
		W.Color(L.Color);
	}

	// base64url without padding: safe inside a travel URL option.
	FString Text = FBase64::Encode(W.Bytes);
	Text.ReplaceCharInline(TEXT('+'), TEXT('-'));
	Text.ReplaceCharInline(TEXT('/'), TEXT('_'));
	Text.ReplaceInline(TEXT("="), TEXT(""));
	return Text;
}

bool FDLAppearance::Decode(const FString& InText, FDLAppearance& Out)
{
	if (InText.IsEmpty() || InText.Len() > 1024)
	{
		return false;
	}
	FString Text = InText;
	Text.ReplaceCharInline(TEXT('-'), TEXT('+'));
	Text.ReplaceCharInline(TEXT('_'), TEXT('/'));
	while (Text.Len() % 4 != 0)
	{
		Text.AppendChar(TEXT('='));
	}
	TArray<uint8> Bytes;
	if (!FBase64::Decode(Text, Bytes) || Bytes.Num() < 8)
	{
		return false;
	}

	FByteReader R(Bytes);
	if (R.U8() != FormatVersion)
	{
		return false;
	}
	FDLAppearance A;
	A.bFemale = R.U8() != 0;

	const int32 NameBytes = R.U8();
	if (R.Pos + NameBytes > Bytes.Num())
	{
		return false;
	}
	{
		const FUTF8ToTCHAR Wide((const ANSICHAR*)Bytes.GetData() + R.Pos, NameBytes);
		A.Name = FString::ConstructFromPtrSize(Wide.Get(), Wide.Length());
		R.Pos += NameBytes;
	}

	// A newer build may have more sliders: read what we know, skip the rest.
	const int32 SliderCount = R.U8();
	for (int32 i = 0; i < SliderCount; ++i)
	{
		const uint8 V = R.U8();
		if (i < NumSliders)
		{
			A.Sliders[i] = V;
		}
	}
	A.Skin = R.Color();
	A.Archetype = (EDLWeaponType)R.U8();

	const int32 HairCount = R.U8();
	for (int32 i = 0; i < HairCount && R.bOk; ++i)
	{
		FDLHairPiece P;
		P.Part = (EDLHairPart)R.U8();
		P.Length = R.U8();
		P.Yaw = R.U8();
		P.Pitch = R.U8();
		P.Roll = R.U8();
		P.Color = R.Color();
		A.Hair.Add(P);
	}
	// Strand hair + face (saves made before it have neither: defaults stay).
	bool bHasLook = false;
	if (R.bOk && R.Pos < Bytes.Num() && R.U8() == GroomBlockTag)
	{
		A.HairStyle = R.U8();
		A.HairColor = R.Color();
		A.HairPartsHidden = R.U8();
		A.bBrows = R.U8() != 0;
		const int32 FaceCount = R.U8();
		if (FaceCount <= (int32)EDLFaceSlider::Gender)
		{
			A.SetFace(EDLFaceSlider::Gender, 0.f); // saved before the mixer sliders: keep the face as it was
		}
		for (int32 i = 0; i < FaceCount; ++i)
		{
			const uint8 V = R.U8();
			if (i < NumFace)
			{
				A.Face[i] = V;
			}
		}
		if (R.bOk && R.Pos < Bytes.Num())
		{
			A.Accessories = R.U8();
		}
		if (R.bOk && R.Pos < Bytes.Num() && R.U8() == LookBlockTag)
		{
			bHasLook = true;
			A.HairLength = R.U8();
			A.HairThickness = R.U8();
			A.EyeColor = R.Color();
			A.BeardStyle = R.U8();
			A.BeardLength = R.U8();
			for (uint8& Part : A.HairPartLength)
			{
				Part = R.U8();
			}
			// Own colours (saves made before them end here: every part keeps the hair colour).
			if (R.bOk && R.Pos < Bytes.Num())
			{
				A.HairPartOwnColor = R.U8();
				for (int32 Part = 0; Part < MaxHairParts; ++Part)
				{
					if (A.HasHairPartColor(Part))
					{
						A.HairPartColor[Part] = R.Color();
					}
				}
			}
			if (R.bOk && R.Pos < Bytes.Num())
			{
				A.FacialOwnColor = R.U8();
				if (A.FacialOwnColor & BrowOwnColorBit)
				{
					A.BrowColor = R.Color();
				}
				if (A.FacialOwnColor & BeardOwnColorBit)
				{
					A.BeardColor = R.Color();
				}
			}
			// Eyes and makeup (saves made before them end here: defaults stay).
			if (R.bOk && R.Pos < Bytes.Num() && Bytes[R.Pos] == ExtraBlockTag)
			{
				R.U8();
				const int32 StoredEyeFields = R.U8();
				const int32 EyeFields = FMath::Min(StoredEyeFields, (int32)EyeFieldCount);
				for (int32 Field = 0; Field < EyeFields; ++Field)
				{
					switch (Field)
					{
					case 0: A.EyeColor2 = R.Color(); break;
					case 1: A.IrisBlend = R.U8(); break;
					case 2: A.IrisSize = R.U8(); break;
					case 3: A.PupilSize = R.U8(); break;
					case 4: A.PupilShape = (EDLPupilShape)R.U8(); break;
					case 5: A.IrisPattern = (EDLIrisPattern)R.U8(); break;
					case 6: A.PupilColor = R.Color(); break;
					case 7: A.ScleraColor = R.Color(); break;
					case 8: A.ScleraVeins = R.U8(); break;
					case 9: A.EyeGlow = R.U8(); break;
					case 10: A.bHeterochromia = R.U8() != 0; break;
					case 11: A.EyeColorRight = R.Color(); break;
					case 12: A.EyeColor2Right = R.Color(); break;
					default: break;
					}
				}
				// Eye fields of a newer build have sizes this one does not know: what follows them cannot be found,
				// so the makeup keeps its defaults.
				if (StoredEyeFields <= (int32)EyeFieldCount && R.bOk && R.Pos < Bytes.Num())
				{
					const int32 StoredLayers = R.U8();
					for (int32 Layer = 0; Layer < StoredLayers && R.bOk; ++Layer)
					{
						if (Layer < NumMakeup)
						{
							FDLMakeupLayer& L = A.EditMakeup((EDLMakeupLayer)Layer);
							L.Style = R.U8();
							L.Amount = R.U8();
							L.Gloss = R.U8();
							L.Color = R.Color();
						}
						else
						{
							for (int32 Skip = 0; Skip < MakeupLayerBytes; ++Skip)
							{
								R.U8();
							}
						}
					}
				}
			}
		}
	}
	else if (A.Hair.Num() > 0)
	{
		A.HairColor = A.Hair[0].Color;
	}
	if (!bHasLook)
	{
		// Saved with the old beard and mustache pieces: the closest strand beard.
		A.BeardStyle = A.FindHair(EDLHairPart::Beard) ? 4 : A.FindHair(EDLHairPart::Mustache) ? 2 : 0;
	}
	if (!R.bOk)
	{
		return false;
	}
	A.Sanitize();
	Out = MoveTemp(A);
	return true;
}

namespace
{
	// Default woman: stylised fantasy-MMO proportions (high, round bust, narrow waist, lifted hips) and light porcelain skin.
	void ApplyFemaleStyle(FDLAppearance& A)
	{
		A.SetSlider(EDLBodySlider::Height, 0.15f);
		A.SetSlider(EDLBodySlider::Weight, -0.35f);
		A.SetSlider(EDLBodySlider::Muscle, -0.2f);
		A.SetSlider(EDLBodySlider::Belly, -0.6f);
		A.SetSlider(EDLBodySlider::Thighs, -0.1f);
		A.SetSlider(EDLBodySlider::Chest, 0.5f);
		// creator_anatomy: lift and waist were near the ends of their range once the femininity mix was added on top.
		A.SetSlider(EDLBodySlider::ChestLift, 0.75f);   // creator_chest_lift (Whitie 8 Dec): higher, fuller default bust
		A.SetSlider(EDLBodySlider::Waist, -0.5f);
		A.SetSlider(EDLBodySlider::Hips, 0.05f); // the femininity slider adds more; higher bulges at the narrow waist
		A.SetSlider(EDLBodySlider::ButtLift, 0.35f);
		A.SetSlider(EDLBodySlider::Neck, 0.2f); // a little longer
		A.SetSlider(EDLBodySlider::LegLength, 0.6f);
		// creator_anatomy (Whitie 8 Dec: more feminine faces): a softer, more feminine default face.
		A.SetFace(EDLFaceSlider::Gender, 0.8f);
		A.SetFace(EDLFaceSlider::EyeSize, 0.15f);
		A.SetFace(EDLFaceSlider::CheekboneHeight, 0.2f);
		A.SetFace(EDLFaceSlider::NoseWidth, -0.15f);
		A.SetFace(EDLFaceSlider::NoseTip, -0.1f);
		A.SetFace(EDLFaceSlider::ChinWidth, -0.15f);
		A.SetFace(EDLFaceSlider::UpperLipThick, 0.2f);
		A.SetFace(EDLFaceSlider::LowerLipThick, 0.25f);
		A.SetFace(EDLFaceSlider::LidAngle, 0.15f);
		A.SetFace(EDLFaceSlider::EyeOuter, 0.15f);
		A.Skin = FColor(240, 206, 186);
		A.EyeColor = FColor(84, 124, 150);
	}

	// Default man: tall heroic V-taper (broad shoulders, defined muscle, narrow waist, long legs), clean skin.
	void ApplyMaleStyle(FDLAppearance& A)
	{
		A.SetSlider(EDLBodySlider::Height, 0.35f);
		A.SetSlider(EDLBodySlider::Shoulders, 0.4f);
		A.SetSlider(EDLBodySlider::Muscle, 0.35f);
		A.SetSlider(EDLBodySlider::Chest, 0.2f);
		A.SetSlider(EDLBodySlider::Waist, -0.3f);
		A.SetSlider(EDLBodySlider::Belly, -0.3f);
		A.SetSlider(EDLBodySlider::Weight, -0.15f);
		A.SetSlider(EDLBodySlider::LegLength, 0.5f);
		A.SetFace(EDLFaceSlider::Gender, 0.5f);
		A.Skin = FColor(228, 182, 152);
	}
}

FDLAppearance FDLAppearance::MakeDefault(bool bInFemale)
{
	FDLAppearance A;
	A.bFemale = bInFemale;
	A.Skin = FColor(214, 160, 128);
	A.HairStyle = bInFemale ? 1 : 3;
	A.HairColor = FColor(38, 24, 16);
	if (bInFemale)
	{
		ApplyFemaleStyle(A);
	}
	else
	{
		ApplyMaleStyle(A);
	}
	return A;
}

FString FDLAppearance::RandomName(FRandomStream& Stream, bool bInFemale)
{
	static const TCHAR* Female[] = { TEXT("Aelis"), TEXT("Brenna"), TEXT("Cyra"), TEXT("Dagny"), TEXT("Elowen"), TEXT("Freya"), TEXT("Ysolde"), TEXT("Kaida"),
		TEXT("Liora"), TEXT("Maren"), TEXT("Nyssa"), TEXT("Orla"), TEXT("Rhosyn"), TEXT("Sable"), TEXT("Tamsin"), TEXT("Vespera"), TEXT("Wren"), TEXT("Zarya") };
	static const TCHAR* Male[] = { TEXT("Aldric"), TEXT("Bram"), TEXT("Corvin"), TEXT("Darrow"), TEXT("Edric"), TEXT("Fenn"), TEXT("Garrick"), TEXT("Halvard"),
		TEXT("Ivo"), TEXT("Joren"), TEXT("Kestrel"), TEXT("Lucan"), TEXT("Mordrin"), TEXT("Osric"), TEXT("Rurik"), TEXT("Soren"), TEXT("Thane"), TEXT("Ulric") };
	static const TCHAR* Epithet[] = { TEXT(""), TEXT(""), TEXT(""), TEXT(" Ashborn"), TEXT(" Vale"), TEXT(" Thorne"), TEXT(" Mourn"), TEXT(" Blackwood"), TEXT(" Hale"), TEXT(" Dusk") };
	const FString First = bInFemale ? Female[Stream.RandRange(0, UE_ARRAY_COUNT(Female) - 1)] : Male[Stream.RandRange(0, UE_ARRAY_COUNT(Male) - 1)];
	return First + Epithet[Stream.RandRange(0, UE_ARRAY_COUNT(Epithet) - 1)];
}

namespace
{
	// MakeRandom's newest rolls (all from their own stream): body sliders and face sliders added later, eyes, makeup.
	void RollExtras(FDLAppearance& A, FRandomStream& R, bool bHero)
	{
		using B = EDLBodySlider;
		for (const B S : { B::ArmLength, B::ArmThickness, B::HandSize, B::Calves, B::FootWidth })
		{
			// Townsfolk mild; heroes cluster around neutral with a little more spread.
			const float V = bHero ? ((R.FRand() + R.FRand() + R.FRand()) / 1.5f - 1.f) * 0.6f : R.FRandRange(-0.3f, 0.3f);
			A.SetSlider(S, V);
		}
		for (int32 i = (int32)EDLFaceSlider::LipFullness + 1; i < (int32)EDLFaceSlider::Count; ++i)
		{
			A.SetFace((EDLFaceSlider)i, R.FRandRange(-0.35f, 0.35f));
		}

		using M = EDLMakeupLayer;
		static const FColor NaturalLips[] = { FColor(168, 92, 88), FColor(150, 70, 72), FColor(176, 104, 96), FColor(132, 60, 62) };
		static const FColor NaturalBlush[] = { FColor(214, 120, 112), FColor(200, 104, 100), FColor(222, 140, 120) };
		if (!bHero)
		{
			// Townsfolk: the eyes as they are; now and then a woman with a touch of lip colour or blush.
			if (A.bFemale && R.FRand() < 0.2f)
			{
				FDLMakeupLayer& Lips = A.EditMakeup(M::Lipstick);
				Lips.Style = 0;
				Lips.Amount = (uint8)R.RandRange(40, 90);
				Lips.Gloss = (uint8)R.RandRange(20, 80);
				Lips.Color = NaturalLips[R.RandRange(0, UE_ARRAY_COUNT(NaturalLips) - 1)];
				if (R.FRand() < 0.5f)
				{
					FDLMakeupLayer& Blush = A.EditMakeup(M::Blush);
					Blush.Style = 0;
					Blush.Amount = (uint8)R.RandRange(30, 70);
					Blush.Color = NaturalBlush[R.RandRange(0, UE_ARRAY_COUNT(NaturalBlush) - 1)];
				}
			}
			return;
		}

		// Heroes: eyes.
		static const FColor IrisRims[] = { FColor(40, 26, 16), FColor(60, 40, 24), FColor(30, 50, 80), FColor(40, 70, 40), FColor(120, 90, 30),
			FColor(150, 60, 20), FColor(90, 40, 140), FColor(200, 160, 60), FColor(30, 110, 120) };
		static const FColor IrisCentres[] = { FColor(96, 64, 40), FColor(84, 124, 150), FColor(88, 132, 96), FColor(120, 128, 136), FColor(150, 110, 40),
			FColor(150, 40, 40), FColor(140, 80, 190), FColor(214, 170, 40), FColor(60, 160, 170) };
		A.IrisSize = (uint8)R.RandRange(112, 144);
		A.PupilSize = (uint8)R.RandRange(108, 148);
		if (R.FRand() < 0.3f)
		{
			A.IrisBlend = (uint8)R.RandRange(90, 220);
			A.EyeColor2 = IrisRims[R.RandRange(0, UE_ARRAY_COUNT(IrisRims) - 1)];
			A.IrisPattern = (EDLIrisPattern)R.RandRange(0, (int32)EDLIrisPattern::Count - 1);
		}
		if (R.FRand() < 0.1f)
		{
			A.PupilShape = (EDLPupilShape)R.RandRange(1, (int32)EDLPupilShape::Count - 1);
		}
		if (R.FRand() < 0.1f)
		{
			A.EyeGlow = (uint8)R.RandRange(60, 200);
		}
		if (R.FRand() < 0.03f)
		{
			A.bHeterochromia = true;
			FColor Right = IrisCentres[R.RandRange(0, UE_ARRAY_COUNT(IrisCentres) - 1)];
			if (Right == A.EyeColor)
			{
				Right = IrisCentres[(UE_ARRAY_COUNT(IrisCentres) - 1)];
			}
			A.EyeColorRight = Right;
			A.EyeColor2Right = A.IrisBlend > 0 ? IrisRims[R.RandRange(0, UE_ARRAY_COUNT(IrisRims) - 1)] : A.EyeColor2;
		}

		// Heroes: makeup, mild.
		if (R.FRand() < (A.bFemale ? 0.5f : 0.1f))
		{
			static const FColor Shadows[] = { FColor(120, 86, 76), FColor(90, 70, 96), FColor(70, 60, 64), FColor(150, 110, 84), FColor(60, 80, 110) };
			static const FColor Liners[] = { FColor(18, 14, 16), FColor(46, 30, 24), FColor(30, 30, 50) };
			if (A.bFemale)
			{
				if (R.FRand() < 0.7f)
				{
					FDLMakeupLayer& L = A.EditMakeup(M::Lipstick);
					L.Style = (uint8)R.RandRange(0, 2);
					L.Amount = (uint8)R.RandRange(60, 150);
					L.Gloss = (uint8)R.RandRange(30, 140);
					L.Color = NaturalLips[R.RandRange(0, UE_ARRAY_COUNT(NaturalLips) - 1)];
				}
				if (R.FRand() < 0.5f)
				{
					FDLMakeupLayer& L = A.EditMakeup(M::Blush);
					L.Style = (uint8)R.RandRange(0, 2);
					L.Amount = (uint8)R.RandRange(40, 110);
					L.Color = NaturalBlush[R.RandRange(0, UE_ARRAY_COUNT(NaturalBlush) - 1)];
				}
				if (R.FRand() < 0.4f)
				{
					FDLMakeupLayer& L = A.EditMakeup(M::Eyeshadow);
					L.Style = (uint8)R.RandRange(0, 2);
					L.Amount = (uint8)R.RandRange(50, 130);
					L.Gloss = (uint8)R.RandRange(0, 80);
					L.Color = Shadows[R.RandRange(0, UE_ARRAY_COUNT(Shadows) - 1)];
				}
			}
			if (R.FRand() < 0.5f)
			{
				FDLMakeupLayer& L = A.EditMakeup(M::Eyeliner);
				L.Style = (uint8)R.RandRange(0, A.bFemale ? 1 : 2);
				L.Amount = (uint8)R.RandRange(60, 150);
				L.Color = Liners[R.RandRange(0, UE_ARRAY_COUNT(Liners) - 1)];
			}
		}
		if (R.FRand() < 0.1f)
		{
			FDLMakeupLayer& L = A.EditMakeup(M::Freckles);
			L.Style = (uint8)R.RandRange(0, 2);
			L.Amount = (uint8)R.RandRange(60, 160);
			L.Color = FColor(140, 84, 56);
		}
	}
}

FDLAppearance FDLAppearance::MakeRandom(FRandomStream& Stream, bool bHero)
{
	FDLAppearance A;
	// What the randomiser learned later draws from a stream of its own, so the look an older seed gave (townsfolk)
	// stays what it was.
	FRandomStream Extra((int32)((uint32)Stream.GetCurrentSeed() ^ 0x4C4F4F4Bu));
	// The eyes, the makeup and the sliders added with them: a third stream, rolled only at the very end.
	FRandomStream Extra2((int32)((uint32)Stream.GetCurrentSeed() ^ 0x45594553u));
	A.bFemale = Stream.FRand() < 0.5f;
	A.Name = RandomName(Stream, A.bFemale);

	// Sliders cluster around neutral with the odd extreme. Only the sliders older seeds were rolled with.
	for (int32 i = 0; i < NumRandomLegacySliders; ++i)
	{
		const float V = (Stream.FRand() + Stream.FRand() + Stream.FRand()) / 1.5f - 1.f;
		A.SetSlider((EDLBodySlider)i, FMath::Clamp(V * 0.9f, -1.f, 1.f));
	}
	A.SetSlider(EDLBodySlider::Height, Stream.FRandRange(-0.6f, 0.6f));
	A.SetSlider(EDLBodySlider::HeadSize, Stream.FRandRange(-0.25f, 0.25f));
	A.SetSlider(EDLBodySlider::Neck, Extra.FRandRange(-0.4f, 0.4f));
	A.SetSlider(EDLBodySlider::Jiggle, Stream.FRandRange(-0.2f, 0.8f));
	A.SetSlider(EDLBodySlider::LegLength, Stream.FRandRange(-0.4f, 0.4f));

	// Skin: mostly natural tones, sometimes any hue (the design allows any colour).
	if (Stream.FRand() < 0.85f)
	{
		const float T = Stream.FRand();
		const FLinearColor Light(0.93f, 0.74f, 0.62f), Dark(0.20f, 0.11f, 0.07f);
		A.Skin = FLinearColor::LerpUsingHSV(Light, Dark, T * T).ToFColor(true);
	}
	else
	{
		A.Skin = FLinearColor::MakeFromHSV8((uint8)Stream.RandRange(0, 255), (uint8)Stream.RandRange(70, 170), (uint8)Stream.RandRange(110, 220)).ToFColor(true);
	}

	// Face: mostly subtle, the odd strong feature.
	for (int32 i = 0; i < DLCreator::NumSculptFace; ++i)
	{
		const float V = (Stream.FRand() + Stream.FRand() - 1.f) * (Stream.FRand() < 0.15f ? 0.9f : 0.45f);
		A.SetFace((EDLFaceSlider)i, V);
	}
	A.SetFace(EDLFaceSlider::Gender, Stream.FRandRange(0.15f, 0.8f));
	A.SetFace(EDLFaceSlider::LipFullness, Stream.FRandRange(-0.25f, 0.6f));

	{
		// Any style but bald, weighted for the sex (creator_mesh_hair: the new mesh hairs carry their own weights, e.g.
		// cat ears are rare and a pompadour is mostly for men).
		{
			const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
			const bool bBald = Stream.FRand() < 0.08f;
			float Total = 0.f;
			for (int32 i = 1; i < Styles.Num(); ++i)
			{
				Total += FMath::Max(A.bFemale ? Styles[i].NpcFemale : Styles[i].NpcMale, 0.f);
			}
			float Pick = Stream.FRand() * Total;
			A.HairStyle = (uint8)FMath::Min(1, Styles.Num() - 1);
			for (int32 i = 1; i < Styles.Num() && !bBald; ++i)
			{
				Pick -= FMath::Max(A.bFemale ? Styles[i].NpcFemale : Styles[i].NpcMale, 0.f);
				if (Pick <= 0.f)
				{
					A.HairStyle = (uint8)i;
					break;
				}
			}
			if (bBald)
			{
				A.HairStyle = 0;
			}
		}
		static const FColor HairColors[] = { FColor(20, 14, 10), FColor(52, 30, 16), FColor(110, 64, 28), FColor(190, 150, 80), FColor(150, 40, 20),
			FColor(200, 200, 205), FColor(230, 230, 235), FColor(90, 20, 110), FColor(20, 70, 120), FColor(160, 20, 60) };
		const FColor HairColor = HairColors[Stream.RandRange(0, UE_ARRAY_COUNT(HairColors) - 1)];
		A.HairColor = HairColor;
		if (Stream.FRand() < 0.25f)
		{
			A.Accessories = (uint8)(1u << Stream.RandRange(0, DLCreator::GetAccessories().Num() - 1));
		}
		if (!A.bFemale && Stream.FRand() < 0.4f)
		{
			A.AddHair(EDLHairPart::Beard).Color = HairColor;
			if (Stream.FRand() < 0.5f)
			{
				A.AddHair(EDLHairPart::Mustache).Color = HairColor;
			}
		}
		if (bHero)
		{
			// Heroes wear accessories only as headgear items now (the roll above stays: townsfolk seeds depend on it).
			A.Accessories = 0;
			// A strand beard instead of the old beard pieces.
			A.RemoveHair(EDLHairPart::Beard);
			A.RemoveHair(EDLHairPart::Mustache);
			if (!A.bFemale && Extra.FRand() < 0.5f)
			{
				A.BeardStyle = (uint8)Extra.RandRange(1, FMath::Max(1, DLCreator::GetBeardStyles().Num() - 1));
				A.BeardLength = (uint8)Extra.RandRange(120, 255);
			}
			A.HairLength = (uint8)Extra.RandRange(150, 255);
			A.HairThickness = (uint8)Extra.RandRange(110, 170);
			const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
			const int32 NumParts = Styles.IsValidIndex(A.HairStyle) ? FMath::Min(Styles[A.HairStyle].Parts.Num(), MaxHairParts) : 0;
			for (int32 Part = 0; Part < MaxHairParts; ++Part)
			{
				// Now and then a part cut shorter. Only parts the style has: the others have no control to undo it.
				const uint8 Cut = Extra.FRand() < 0.25f ? (uint8)Extra.RandRange(150, 255) : 255;
				A.HairPartLength[Part] = Part < NumParts ? Cut : 255;
			}
			// Now and then one part dyed another colour.
			if (NumParts > 1 && Extra.FRand() < 0.15f)
			{
				static const FColor Dyes[] = { FColor(230, 230, 235), FColor(160, 20, 60), FColor(214, 70, 130), FColor(90, 20, 110), FColor(20, 70, 120),
					FColor(40, 150, 170), FColor(196, 84, 30), FColor(190, 150, 80) };
				A.SetHairPartColor(Extra.RandRange(0, NumParts - 1), Dyes[Extra.RandRange(0, UE_ARRAY_COUNT(Dyes) - 1)]);
			}
		}
		// Eyes: mostly natural colours, the odd fantasy one.
		static const FColor EyeColors[] = { FColor(96, 64, 40), FColor(70, 44, 28), FColor(122, 92, 48), FColor(84, 124, 150), FColor(70, 104, 170),
			FColor(88, 132, 96), FColor(120, 128, 136), FColor(150, 110, 40), FColor(150, 40, 40), FColor(140, 80, 190), FColor(214, 170, 40) };
		A.EyeColor = EyeColors[(!bHero || Extra.FRand() < 0.85f) ? Extra.RandRange(0, 7) : Extra.RandRange(8, UE_ARRAY_COUNT(EyeColors) - 1)];
	}

	{
		// Same idealised base as the default woman or man, with the random sliders on top.
		const FDLAppearance Base = MakeDefault(A.bFemale);
		static const EDLBodySlider FemaleKeys[] = { EDLBodySlider::Chest, EDLBodySlider::ChestLift, EDLBodySlider::Waist, EDLBodySlider::Hips, EDLBodySlider::ButtLift, EDLBodySlider::Neck, EDLBodySlider::LegLength,
			EDLBodySlider::Weight, EDLBodySlider::Belly, EDLBodySlider::Muscle };
		static const EDLBodySlider MaleKeys[] = { EDLBodySlider::Shoulders, EDLBodySlider::Muscle, EDLBodySlider::Chest, EDLBodySlider::Waist, EDLBodySlider::Belly, EDLBodySlider::Weight, EDLBodySlider::LegLength };
		for (const EDLBodySlider S : A.bFemale ? TArrayView<const EDLBodySlider>(FemaleKeys) : TArrayView<const EDLBodySlider>(MaleKeys))
		{
			A.SetSlider(S, FMath::Clamp(A.GetSlider(S) * 0.6f + Base.GetSlider(S), -1.f, 1.f));
		}
		// creator_anatomy: women lean more feminine (same single draw, so old seeds keep their other rolls).
		A.SetFace(EDLFaceSlider::Gender, A.bFemale ? Stream.FRandRange(0.6f, 1.f) : Stream.FRandRange(0.4f, 0.9f));
	}

	if (!DLCreator::GDisableExtraRolls)
	{
		RollExtras(A, Extra2, bHero);
	}

	A.Archetype = EDLWeaponType::None;
	A.Sanitize();
	return A;
}

bool FDLAppearance::operator==(const FDLAppearance& Other) const
{
	return Name == Other.Name && bFemale == Other.bFemale && Sliders == Other.Sliders && Skin == Other.Skin
		&& Hair == Other.Hair && Archetype == Other.Archetype
		&& HairStyle == Other.HairStyle && HairColor == Other.HairColor && HairPartsHidden == Other.HairPartsHidden
		&& bBrows == Other.bBrows && Face == Other.Face && Accessories == Other.Accessories
		&& HairLength == Other.HairLength && HairThickness == Other.HairThickness && EyeColor == Other.EyeColor
		&& BeardStyle == Other.BeardStyle && BeardLength == Other.BeardLength
		&& FMemory::Memcmp(HairPartLength, Other.HairPartLength, sizeof(HairPartLength)) == 0
		&& HairPartOwnColor == Other.HairPartOwnColor && FacialOwnColor == Other.FacialOwnColor
		&& BrowColor == Other.BrowColor && BeardColor == Other.BeardColor
		&& FMemory::Memcmp(HairPartColor, Other.HairPartColor, sizeof(HairPartColor)) == 0
		&& EyeColor2 == Other.EyeColor2 && IrisBlend == Other.IrisBlend && IrisSize == Other.IrisSize && PupilSize == Other.PupilSize
		&& PupilShape == Other.PupilShape && IrisPattern == Other.IrisPattern && PupilColor == Other.PupilColor
		&& ScleraColor == Other.ScleraColor && ScleraVeins == Other.ScleraVeins && EyeGlow == Other.EyeGlow
		&& bHeterochromia == Other.bHeterochromia && EyeColorRight == Other.EyeColorRight && EyeColor2Right == Other.EyeColor2Right
		&& Makeup == Other.Makeup;
}

// ===================== Static tables =====================

namespace DLCreator
{
	const TArray<FSliderInfo>& GetSliders()
	{
		static const TArray<FSliderInfo> Table =
		{
			{ EDLBodySlider::Height,       TEXT("Height"),            TEXT("BODY"),       nullptr,                 0.f },
			{ EDLBodySlider::Weight,       TEXT("Weight"),            TEXT("BODY"),       TEXT("DL_Weight"),       1.f },
			{ EDLBodySlider::Muscle,       TEXT("Muscle"),            TEXT("BODY"),       TEXT("DL_Muscle"),       1.f },
			{ EDLBodySlider::HeadSize,     TEXT("Head size"),         TEXT("BODY"),       TEXT("DL_HeadSize"),     1.f },
			{ EDLBodySlider::Neck,         TEXT("Neck length"),       TEXT("BODY"),       TEXT("DL_Neck"),         1.f },
			{ EDLBodySlider::Shoulders,    TEXT("Shoulders"),         TEXT("TORSO"),      TEXT("DL_Shoulders"),    1.f },
			{ EDLBodySlider::Chest,        TEXT("Chest"),             TEXT("TORSO"),      TEXT("DL_Chest"),        1.f },
			{ EDLBodySlider::ChestLift,    TEXT("Chest lift"),        TEXT("TORSO"),      TEXT("DL_ChestLift"),    1.f },
			{ EDLBodySlider::ChestSpacing, TEXT("Chest spacing"),     TEXT("TORSO"),      TEXT("DL_ChestSpacing"), 1.f },
			{ EDLBodySlider::Waist,        TEXT("Waist"),             TEXT("TORSO"),      TEXT("DL_Waist"),        1.f },
			{ EDLBodySlider::Belly,        TEXT("Belly"),             TEXT("TORSO"),      TEXT("DL_Belly"),        1.f },
			{ EDLBodySlider::ArmLength,    TEXT("Arm length"),        TEXT("ARMS"),       nullptr,                 0.f },
			{ EDLBodySlider::ArmThickness, TEXT("Arm thickness"),     TEXT("ARMS"),       TEXT("DL_ArmThickness"), 1.f },
			{ EDLBodySlider::HandSize,     TEXT("Hand size"),         TEXT("ARMS"),       TEXT("DL_HandSize"),     1.f },
			{ EDLBodySlider::Hips,         TEXT("Hips"),              TEXT("LOWER BODY"), TEXT("DL_Hips"),         0.85f },
			{ EDLBodySlider::Butt,         TEXT("Butt"),              TEXT("LOWER BODY"), TEXT("DL_Butt"),         0.8f },
			{ EDLBodySlider::ButtLift,     TEXT("Butt lift"),         TEXT("LOWER BODY"), TEXT("DL_ButtLift"),     1.f },
			{ EDLBodySlider::LegLength,    TEXT("Leg length"),        TEXT("LOWER BODY"), nullptr,                 0.f },
			{ EDLBodySlider::Thighs,       TEXT("Thighs"),            TEXT("LOWER BODY"), TEXT("DL_Thighs"),       1.f },
			{ EDLBodySlider::Calves,       TEXT("Calves"),            TEXT("LOWER BODY"), TEXT("DL_Calves"),       1.f },
			{ EDLBodySlider::FootWidth,    TEXT("Foot width"),        TEXT("LOWER BODY"), TEXT("DL_FootWidth"),    1.f },
			{ EDLBodySlider::Bulge,        TEXT("Bulge"),             TEXT("LOWER BODY"), TEXT("DL_Bulge"),        1.f },
			{ EDLBodySlider::Jiggle,       TEXT("Jiggle strength"),   TEXT("PHYSICS"),    nullptr,                 0.f },
		};
		return Table;
	}

	const TArray<FHairPartInfo>& GetHairParts()
	{
		static const TArray<FHairPartInfo> Table =
		{
			{ EDLHairPart::Cap,        TEXT("Scalp cover"),  TEXT("SM_Hair_Cap"),        false, false },
			{ EDLHairPart::Top,        TEXT("Top"),          TEXT("SM_Hair_Top"),        false, false },
			{ EDLHairPart::Fringe,     TEXT("Fringe"),       TEXT("SM_Hair_Fringe"),     false, false },
			{ EDLHairPart::SideLeft,   TEXT("Left side"),    TEXT("SM_Hair_SideLeft"),   false, true  },
			{ EDLHairPart::SideRight,  TEXT("Right side"),   TEXT("SM_Hair_SideRight"),  false, true  },
			{ EDLHairPart::Back,       TEXT("Back"),         TEXT("SM_Hair_Back"),       false, true  },
			{ EDLHairPart::Ponytail,   TEXT("Ponytail"),     TEXT("SM_Hair_Ponytail"),   false, true  },
			{ EDLHairPart::Bun,        TEXT("Bun"),          TEXT("SM_Hair_Bun"),        false, false },
			{ EDLHairPart::BraidLeft,  TEXT("Left braid"),   TEXT("SM_Hair_BraidLeft"),  false, true  },
			{ EDLHairPart::BraidRight, TEXT("Right braid"),  TEXT("SM_Hair_BraidRight"), false, true  },
			{ EDLHairPart::Mohawk,     TEXT("Mohawk"),       TEXT("SM_Hair_Mohawk"),     false, false },
			{ EDLHairPart::Beard,      TEXT("Beard"),        TEXT("SM_Hair_Beard"),      true,  false },
			{ EDLHairPart::Mustache,   TEXT("Mustache"),     TEXT("SM_Hair_Mustache"),   true,  false },
		};
		return Table;
	}

	const FHairPartInfo& GetHairPart(EDLHairPart Part)
	{
		const TArray<FHairPartInfo>& Table = GetHairParts();
		return Table[FMath::Clamp((int32)Part, 0, Table.Num() - 1)];
	}

	const TArray<FHairStyle>& GetHairStyles()
	{
		static const TArray<FHairStyle> Table =
		{
			{ TEXT("Bald"),          {} },
			{ TEXT("Short crop"),    { EDLHairPart::Cap, EDLHairPart::Top } },
			{ TEXT("Swept fringe"),  { EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::Fringe } },
			{ TEXT("Long and loose"),{ EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::Fringe, EDLHairPart::SideLeft, EDLHairPart::SideRight, EDLHairPart::Back } },
			{ TEXT("Ponytail"),      { EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::Fringe, EDLHairPart::Ponytail } },
			{ TEXT("Top bun"),       { EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::Bun } },
			{ TEXT("Twin braids"),   { EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::Fringe, EDLHairPart::BraidLeft, EDLHairPart::BraidRight } },
			{ TEXT("Mohawk"),        { EDLHairPart::Mohawk } },
			{ TEXT("Warrior tail"),  { EDLHairPart::Mohawk, EDLHairPart::Ponytail } },
			{ TEXT("Side locks"),    { EDLHairPart::Cap, EDLHairPart::Top, EDLHairPart::SideLeft, EDLHairPart::SideRight } },
		};
		return Table;
	}

	const TArray<FFaceSliderInfo>& GetFaceSliders()
	{
		using S = EDLFaceSlider;
		static const TArray<FFaceSliderInfo> Table =
		{
			{ S::FaceWidth,       TEXT("FaceWidth"),       TEXT("Face width"),         TEXT("FACE") },
			{ S::FaceLength,      TEXT("FaceLength"),      TEXT("Face length"),        TEXT("FACE") },
			{ S::ForeheadHeight,  TEXT("ForeheadHeight"),  TEXT("Forehead height"),    TEXT("FACE") },
			{ S::ForeheadSlope,   TEXT("ForeheadSlope"),   TEXT("Forehead slope"),     TEXT("FACE") },
			{ S::Temples,         TEXT("Temples"),         TEXT("Temples"),            TEXT("FACE") },
			{ S::JawWidth,        TEXT("JawWidth"),        TEXT("Jaw width"),          TEXT("JAW & CHIN") },
			{ S::JawHeight,       TEXT("JawHeight"),       TEXT("Jaw angle"),          TEXT("JAW & CHIN") },
			{ S::JawSquare,       TEXT("JawSquare"),       TEXT("Jaw squareness"),     TEXT("JAW & CHIN") },
			{ S::ChinLength,      TEXT("ChinLength"),      TEXT("Chin length"),        TEXT("JAW & CHIN") },
			{ S::ChinWidth,       TEXT("ChinWidth"),       TEXT("Chin width"),         TEXT("JAW & CHIN") },
			{ S::ChinForward,     TEXT("ChinForward"),     TEXT("Chin projection"),    TEXT("JAW & CHIN") },
			{ S::CheekboneHeight, TEXT("CheekboneHeight"), TEXT("Cheekbone height"),   TEXT("CHEEKS") },
			{ S::CheekboneWidth,  TEXT("CheekboneWidth"),  TEXT("Cheekbone width"),    TEXT("CHEEKS") },
			{ S::CheekFullness,   TEXT("CheekFullness"),   TEXT("Cheek fullness"),     TEXT("CHEEKS") },
			{ S::EyeSize,         TEXT("EyeSize"),         TEXT("Eye size"),           TEXT("EYES") },
			{ S::EyeHeight,       TEXT("EyeHeight"),       TEXT("Eye height"),         TEXT("EYES") },
			{ S::EyeSpacing,      TEXT("EyeSpacing"),      TEXT("Eye spacing"),        TEXT("EYES") },
			{ S::EyeTilt,         TEXT("EyeTilt"),         TEXT("Eye tilt"),           TEXT("EYES") },
			{ S::EyeDepth,        TEXT("EyeDepth"),        TEXT("Eye depth"),          TEXT("EYES") },
			{ S::EyeInner,        TEXT("EyeInner"),        TEXT("Inner eye corner"),   TEXT("EYES") },
			{ S::EyeOuter,        TEXT("EyeOuter"),        TEXT("Outer eye corner"),   TEXT("EYES") },
			{ S::UpperLid,        TEXT("UpperLid"),        TEXT("Upper eyelid"),       TEXT("EYES") },
			{ S::LidAngle,        TEXT("LidAngle"),        TEXT("Eyelid angle"),       TEXT("EYES") },
			{ S::BrowHeight,      TEXT("BrowHeight"),      TEXT("Brow height"),        TEXT("BROWS") },
			{ S::BrowAngle,       TEXT("BrowAngle"),       TEXT("Brow angle"),         TEXT("BROWS") },
			{ S::BrowRidge,       TEXT("BrowRidge"),       TEXT("Brow ridge"),         TEXT("BROWS") },
			{ S::NoseLength,      TEXT("NoseLength"),      TEXT("Nose length"),        TEXT("NOSE") },
			{ S::NoseBridge,      TEXT("NoseBridge"),      TEXT("Bridge height"),      TEXT("NOSE") },
			{ S::NoseWidth,       TEXT("NoseWidth"),       TEXT("Nose width"),         TEXT("NOSE") },
			{ S::NoseTip,         TEXT("NoseTip"),         TEXT("Tip projection"),     TEXT("NOSE") },
			{ S::NoseLift,        TEXT("NoseLift"),        TEXT("Tip lift"),           TEXT("NOSE") },
			{ S::MouthWidth,      TEXT("MouthWidth"),      TEXT("Mouth width"),        TEXT("MOUTH") },
			{ S::MouthHeight,     TEXT("MouthHeight"),     TEXT("Mouth height"),       TEXT("MOUTH") },
			{ S::UpperLip,        TEXT("UpperLip"),        TEXT("Upper lip"),          TEXT("MOUTH") },
			{ S::LowerLip,        TEXT("LowerLip"),        TEXT("Lower lip"),          TEXT("MOUTH") },
			{ S::MouthCorners,    TEXT("MouthCorners"),    TEXT("Mouth corners"),      TEXT("MOUTH") },
			{ S::MouthForward,    TEXT("MouthForward"),    TEXT("Mouth projection"),   TEXT("MOUTH") },
			{ S::CornerDepth,     TEXT("CornerDepth"),     TEXT("Lip corner depth"),   TEXT("MOUTH") },
			{ S::UpperLipThick,   TEXT("UpperLipThick"),   TEXT("Upper lip thickness"), TEXT("MOUTH") },
			{ S::LowerLipThick,   TEXT("LowerLipThick"),   TEXT("Lower lip thickness"), TEXT("MOUTH") },
			{ S::LipPush,         TEXT("LipPush"),         TEXT("Lip protrusion"),     TEXT("MOUTH") },
			{ S::EarSize,         TEXT("EarSize"),         TEXT("Ear size"),           TEXT("EARS") },
			{ S::EarAngle,        TEXT("EarAngle"),        TEXT("Ear angle"),          TEXT("EARS") },
			{ S::EarPoint,        TEXT("EarPoint"),        TEXT("Pointed ears"),       TEXT("EARS") },
			{ S::Earlobe,         TEXT("Earlobe"),         TEXT("Earlobe length"),     TEXT("EARS") },
			{ S::Gender,          nullptr,                 TEXT("Femininity / masculinity"), TEXT("FACE") },
			{ S::LipFullness,     nullptr,                 TEXT("Lip fullness"),       TEXT("MOUTH") },
		};
		return Table;
	}

	bool GDisableExtraRolls = false;

	bool IsSculptFace(int32 Index)
	{
		static const TArray<bool> Sculpt = []()
		{
			TArray<bool> Result;
			Result.Init(false, (int32)EDLFaceSlider::Count);
			for (const FFaceSliderInfo& Info : GetFaceSliders())
			{
				if (Result.IsValidIndex((int32)Info.Slider))
				{
					Result[(int32)Info.Slider] = Info.Name != nullptr;
				}
			}
			return Result;
		}();
		return Sculpt.IsValidIndex(Index) && Sculpt[Index];
	}

	const TArray<FLabelled>& GetPupilShapes()
	{
		using P = EDLPupilShape;
		static const TArray<FLabelled> Table =
		{
			{ (uint8)P::Round,     TEXT("Round") },
			{ (uint8)P::CatSlit,   TEXT("Cat slit") },
			{ (uint8)P::GoatBar,   TEXT("Goat bar") },
			{ (uint8)P::Star4,     TEXT("4-point star") },
			{ (uint8)P::Star5,     TEXT("5-point star") },
			{ (uint8)P::Ring,      TEXT("Ring") },
			{ (uint8)P::Crescent,  TEXT("Crescent") },
			{ (uint8)P::Heart,     TEXT("Heart") },
			{ (uint8)P::Diamond,   TEXT("Diamond") },
			{ (uint8)P::Cross,     TEXT("Cross") },
			{ (uint8)P::Flower,    TEXT("Flower") },
			{ (uint8)P::Sunburst,  TEXT("Sunburst") },
			{ (uint8)P::Twin,      TEXT("Twin") },
			{ (uint8)P::Hourglass, TEXT("Hourglass") },
		};
		return Table;
	}

	const TArray<FLabelled>& GetIrisPatterns()
	{
		using I = EDLIrisPattern;
		static const TArray<FLabelled> Table =
		{
			{ (uint8)I::Natural,   TEXT("Natural") },
			{ (uint8)I::Smooth,    TEXT("Smooth") },
			{ (uint8)I::Rings,     TEXT("Rings") },
			{ (uint8)I::Starburst, TEXT("Starburst") },
			{ (uint8)I::Flame,     TEXT("Flame") },
			{ (uint8)I::Crystal,   TEXT("Crystal") },
		};
		return Table;
	}

	const TArray<FMakeupLayerInfo>& GetMakeupLayers()
	{
		using M = EDLMakeupLayer;
		// Index = layer (EDLMakeupLayer order).
		static const TArray<FMakeupLayerInfo> Table =
		{
			{ M::Lipstick,    TEXT("Lipstick"),    { TEXT("Full"), TEXT("Centre stain"), TEXT("Ombre") },    FColor(150, 40, 60),   true },
			{ M::Blush,       TEXT("Blush"),       { TEXT("Apples"), TEXT("Sweep"), TEXT("Sunkissed") },     FColor(212, 112, 110), false },
			{ M::Eyeshadow,   TEXT("Eye shadow"),  { TEXT("Lid"), TEXT("Smoky"), TEXT("Wing") },             FColor(112, 80, 92),   true },
			{ M::Eyeliner,    TEXT("Eyeliner"),    { TEXT("Thin"), TEXT("Winged"), TEXT("Bold") },           FColor(20, 16, 18),    false },
			{ M::Highlighter, TEXT("Highlighter"), { TEXT("Cheekbones"), TEXT("Glow") },                     FColor(250, 236, 214), true },
			{ M::Freckles,    TEXT("Freckles"),    { TEXT("Light"), TEXT("Nose band"), TEXT("Dense") },      FColor(140, 84, 56),   false },
		};
		return Table;
	}

	const TArray<FMakeupPreset>& GetMakeupPresets()
	{
		using M = EDLMakeupLayer;
		static const TArray<FMakeupPreset> Table =
		{
			{ TEXT("Bare"), {} },
			{ TEXT("Natural"), {
				{ M::Lipstick,    MakeLayer(0, 70, 60, FColor(172, 98, 92)) },
				{ M::Blush,       MakeLayer(0, 55, 0, FColor(216, 132, 118)) },
				{ M::Eyeshadow,   MakeLayer(0, 50, 20, FColor(150, 116, 96)) },
				{ M::Eyeliner,    MakeLayer(0, 70, 0, FColor(52, 36, 28)) } } },
			{ TEXT("Rosy"), {
				{ M::Lipstick,    MakeLayer(0, 140, 150, FColor(196, 70, 96)) },
				{ M::Blush,       MakeLayer(0, 130, 0, FColor(232, 110, 128)) },
				{ M::Eyeshadow,   MakeLayer(0, 80, 60, FColor(200, 130, 140)) },
				{ M::Highlighter, MakeLayer(0, 80, 120, FColor(255, 232, 226)) } } },
			{ TEXT("Smoky night"), {
				{ M::Lipstick,    MakeLayer(2, 140, 80, FColor(120, 44, 56)) },
				{ M::Eyeshadow,   MakeLayer(1, 200, 60, FColor(54, 46, 58)) },
				{ M::Eyeliner,    MakeLayer(1, 190, 0, FColor(14, 12, 14)) },
				{ M::Blush,       MakeLayer(1, 60, 0, FColor(170, 96, 92)) } } },
			{ TEXT("Battle paint"), {
				{ M::Eyeliner,    MakeLayer(2, 240, 0, FColor(12, 10, 10)) },
				{ M::Eyeshadow,   MakeLayer(2, 230, 0, FColor(28, 22, 24)) },
				{ M::Lipstick,    MakeLayer(0, 90, 0, FColor(80, 40, 40)) } } },
			{ TEXT("Sun freckles"), {
				{ M::Freckles,    MakeLayer(1, 170, 0, FColor(150, 88, 56)) },
				{ M::Blush,       MakeLayer(2, 110, 0, FColor(220, 120, 96)) },
				{ M::Lipstick,    MakeLayer(0, 60, 90, FColor(184, 108, 96)) } } },
			{ TEXT("Court lady"), {
				{ M::Lipstick,    MakeLayer(1, 210, 170, FColor(176, 24, 44)) },
				{ M::Blush,       MakeLayer(0, 120, 0, FColor(226, 120, 130)) },
				{ M::Eyeliner,    MakeLayer(1, 160, 0, FColor(20, 16, 18)) },
				{ M::Eyeshadow,   MakeLayer(0, 90, 120, FColor(176, 140, 112)) },
				{ M::Highlighter, MakeLayer(0, 110, 160, FColor(255, 240, 220)) } } },
			{ TEXT("Moonlit"), {
				{ M::Highlighter, MakeLayer(1, 190, 210, FColor(214, 226, 255)) },
				{ M::Eyeshadow,   MakeLayer(1, 170, 140, FColor(116, 76, 168)) },
				{ M::Eyeliner,    MakeLayer(0, 120, 0, FColor(36, 26, 60)) },
				{ M::Lipstick,    MakeLayer(2, 120, 160, FColor(130, 92, 140)) } } },
		};
		return Table;
	}

	void ApplyMakeupPreset(FDLAppearance& A, int32 PresetIndex)
	{
		const TArray<FMakeupPreset>& Presets = GetMakeupPresets();
		if (!Presets.IsValidIndex(PresetIndex))
		{
			return;
		}
		A.ClearMakeup();
		for (const TPair<EDLMakeupLayer, FDLMakeupLayer>& Layer : Presets[PresetIndex].Layers)
		{
			A.EditMakeup(Layer.Key) = Layer.Value;
		}
	}

	const TArray<FFacePreset>& GetFacePresets()
	{
		using S = EDLFaceSlider;
		static const TArray<FFacePreset> Table =
		{
			{ TEXT("Classic"), {} },
			{ TEXT("Soft"), { { S::JawWidth, -0.35f }, { S::JawSquare, -0.45f }, { S::ChinWidth, -0.3f }, { S::CheekFullness, 0.35f }, { S::EyeSize, 0.3f },
				{ S::BrowRidge, -0.4f }, { S::NoseWidth, -0.25f }, { S::NoseLift, 0.3f }, { S::UpperLip, 0.3f }, { S::LowerLip, 0.35f } } },
			{ TEXT("Sharp"), { { S::FaceWidth, -0.3f }, { S::FaceLength, 0.25f }, { S::CheekboneHeight, 0.45f }, { S::CheekboneWidth, 0.3f }, { S::CheekFullness, -0.5f },
				{ S::JawHeight, 0.3f }, { S::ChinLength, 0.25f }, { S::ChinWidth, -0.4f }, { S::EyeTilt, 0.35f }, { S::NoseBridge, 0.3f }, { S::NoseWidth, -0.35f } } },
			{ TEXT("Strong jaw"), { { S::JawWidth, 0.5f }, { S::JawSquare, 0.6f }, { S::ChinWidth, 0.4f }, { S::ChinForward, 0.3f }, { S::BrowRidge, 0.45f },
				{ S::EyeDepth, 0.3f }, { S::NoseWidth, 0.2f }, { S::UpperLip, -0.2f } } },
			{ TEXT("Round"), { { S::FaceWidth, 0.45f }, { S::FaceLength, -0.3f }, { S::CheekFullness, 0.6f }, { S::JawSquare, -0.3f }, { S::ChinLength, -0.3f },
				{ S::NoseLength, -0.25f }, { S::NoseTip, -0.2f }, { S::EyeSpacing, 0.2f }, { S::MouthWidth, -0.2f } } },
			{ TEXT("Long"), { { S::FaceWidth, -0.35f }, { S::FaceLength, 0.5f }, { S::ForeheadHeight, 0.35f }, { S::ChinLength, 0.35f }, { S::NoseLength, 0.4f },
				{ S::CheekFullness, -0.3f }, { S::MouthHeight, -0.2f } } },
			{ TEXT("Heart"), { { S::Temples, 0.35f }, { S::ForeheadHeight, 0.25f }, { S::CheekboneWidth, 0.4f }, { S::JawWidth, -0.45f }, { S::ChinWidth, -0.5f },
				{ S::ChinLength, 0.2f }, { S::EyeSize, 0.25f }, { S::MouthWidth, -0.15f }, { S::LowerLip, 0.3f } } },
			{ TEXT("Rugged"), { { S::BrowRidge, 0.6f }, { S::BrowHeight, -0.35f }, { S::EyeDepth, 0.45f }, { S::EyeSize, -0.25f }, { S::NoseWidth, 0.4f },
				{ S::NoseBridge, 0.35f }, { S::JawWidth, 0.35f }, { S::CheekFullness, -0.35f }, { S::MouthCorners, -0.3f }, { S::EarSize, 0.2f } } },
			{ TEXT("Noble"), { { S::FaceLength, 0.2f }, { S::ForeheadHeight, 0.3f }, { S::CheekboneHeight, 0.5f }, { S::NoseBridge, 0.5f }, { S::NoseLength, 0.25f },
				{ S::NoseWidth, -0.3f }, { S::BrowAngle, 0.3f }, { S::ChinForward, 0.25f }, { S::UpperLip, -0.15f }, { S::EyeTilt, 0.15f } } },
			{ TEXT("Fox"), { { S::EyeTilt, 0.6f }, { S::EyeSize, -0.15f }, { S::EyeSpacing, 0.15f }, { S::BrowAngle, 0.45f }, { S::CheekboneHeight, 0.4f },
				{ S::ChinWidth, -0.45f }, { S::JawWidth, -0.3f }, { S::NoseTip, 0.25f }, { S::NoseLift, 0.35f }, { S::MouthCorners, 0.3f } } },
			{ TEXT("Doll"), { { S::EyeSize, 0.6f }, { S::EyeHeight, -0.15f }, { S::NoseLength, -0.35f }, { S::NoseWidth, -0.3f }, { S::NoseLift, 0.4f },
				{ S::MouthWidth, -0.35f }, { S::UpperLip, 0.45f }, { S::LowerLip, 0.5f }, { S::ChinLength, -0.25f }, { S::CheekFullness, 0.3f }, { S::BrowHeight, 0.3f } } },
			{ TEXT("Elven"), { { S::EarPoint, 0.9f }, { S::EarSize, 0.25f }, { S::FaceWidth, -0.3f }, { S::CheekboneHeight, 0.45f }, { S::EyeTilt, 0.4f },
				{ S::EyeSize, 0.2f }, { S::ChinWidth, -0.35f }, { S::NoseWidth, -0.3f }, { S::BrowAngle, 0.25f } } },
			{ TEXT("Brute"), { { S::FaceWidth, 0.4f }, { S::JawWidth, 0.6f }, { S::JawSquare, 0.5f }, { S::BrowRidge, 0.75f }, { S::ForeheadSlope, 0.45f },
				{ S::EyeDepth, 0.5f }, { S::EyeSize, -0.3f }, { S::NoseWidth, 0.55f }, { S::NoseBridge, -0.2f }, { S::MouthWidth, 0.3f }, { S::ChinWidth, 0.45f } } },
			{ TEXT("Gaunt"), { { S::CheekFullness, -0.75f }, { S::CheekboneWidth, 0.35f }, { S::Temples, -0.4f }, { S::EyeDepth, 0.45f }, { S::JawHeight, 0.25f },
				{ S::FaceWidth, -0.25f }, { S::UpperLip, -0.35f }, { S::LowerLip, -0.25f }, { S::NoseBridge, 0.25f } } },
			{ TEXT("Cheerful"), { { S::MouthCorners, 0.6f }, { S::MouthWidth, 0.3f }, { S::CheekFullness, 0.4f }, { S::CheekboneHeight, 0.25f }, { S::EyeSize, 0.2f },
				{ S::BrowHeight, 0.3f }, { S::NoseLift, 0.25f }, { S::EarAngle, 0.3f } } },
			{ TEXT("Stern"), { { S::BrowHeight, -0.5f }, { S::BrowAngle, -0.4f }, { S::MouthCorners, -0.45f }, { S::UpperLip, -0.3f }, { S::EyeSize, -0.2f },
				{ S::JawSquare, 0.3f }, { S::ChinForward, 0.2f }, { S::NoseLength, 0.2f } } },
			// creator_anatomy (Whitie 8 Dec): feminine faces. Each also sets the femininity mixer, so they read feminine on
			// any base; values stay within +-0.6 so the MetaHuman shapes blend naturally.
			{ TEXT("Maiden"), { { S::Gender, 0.9f }, { S::EyeSize, 0.3f }, { S::CheekFullness, 0.25f }, { S::NoseWidth, -0.25f }, { S::NoseLift, 0.2f },
				{ S::ChinWidth, -0.3f }, { S::JawWidth, -0.2f }, { S::UpperLipThick, 0.25f }, { S::LowerLipThick, 0.3f }, { S::BrowHeight, 0.15f } } },
			{ TEXT("Siren"), { { S::Gender, 0.85f }, { S::EyeTilt, 0.35f }, { S::LidAngle, 0.3f }, { S::UpperLid, -0.2f }, { S::CheekboneHeight, 0.45f },
				{ S::CheekFullness, -0.2f }, { S::LipPush, 0.3f }, { S::UpperLipThick, 0.4f }, { S::LowerLipThick, 0.5f }, { S::ChinWidth, -0.35f }, { S::NoseWidth, -0.2f } } },
			{ TEXT("Huntress"), { { S::Gender, 0.75f }, { S::FaceWidth, -0.2f }, { S::CheekboneHeight, 0.4f }, { S::CheekboneWidth, 0.25f }, { S::JawHeight, 0.2f },
				{ S::ChinLength, 0.15f }, { S::EyeTilt, 0.25f }, { S::BrowAngle, 0.25f }, { S::NoseBridge, 0.2f }, { S::LowerLipThick, 0.2f } } },
			{ TEXT("Priestess"), { { S::Gender, 0.85f }, { S::FaceLength, 0.2f }, { S::ForeheadHeight, 0.2f }, { S::EyeSize, 0.15f }, { S::UpperLid, 0.2f },
				{ S::NoseBridge, 0.25f }, { S::NoseWidth, -0.3f }, { S::MouthWidth, -0.15f }, { S::UpperLipThick, 0.2f }, { S::ChinWidth, -0.25f } } },
			{ TEXT("Pixie"), { { S::Gender, 0.9f }, { S::EyeSize, 0.45f }, { S::EyeSpacing, 0.1f }, { S::NoseLength, -0.3f }, { S::NoseLift, 0.4f },
				{ S::NoseWidth, -0.3f }, { S::ChinLength, -0.2f }, { S::ChinWidth, -0.4f }, { S::CheekFullness, 0.3f }, { S::MouthWidth, -0.25f }, { S::EarPoint, 0.35f } } },
			{ TEXT("Duchess"), { { S::Gender, 0.8f }, { S::CheekboneHeight, 0.5f }, { S::CheekboneWidth, 0.3f }, { S::Temples, 0.2f }, { S::NoseBridge, 0.35f },
				{ S::NoseWidth, -0.25f }, { S::BrowAngle, 0.3f }, { S::EyeOuter, 0.25f }, { S::LidAngle, 0.2f }, { S::UpperLipThick, 0.15f }, { S::ChinForward, 0.15f } } },
			{ TEXT("Sweetheart"), { { S::Gender, 0.9f }, { S::FaceWidth, 0.1f }, { S::CheekFullness, 0.45f }, { S::EyeSize, 0.35f }, { S::EyeHeight, -0.1f },
				{ S::MouthCorners, 0.35f }, { S::UpperLipThick, 0.3f }, { S::LowerLipThick, 0.35f }, { S::ChinLength, -0.2f }, { S::JawSquare, -0.4f } } },
			{ TEXT("Enchantress"), { { S::Gender, 0.85f }, { S::EyeTilt, 0.45f }, { S::EyeOuter, 0.35f }, { S::LidAngle, 0.35f }, { S::BrowAngle, 0.4f },
				{ S::CheekboneHeight, 0.4f }, { S::NoseTip, 0.15f }, { S::NoseWidth, -0.25f }, { S::LipPush, 0.25f }, { S::LowerLipThick, 0.4f }, { S::ChinWidth, -0.4f } } },
		};
		return Table;
	}

	const FFaceMix& GetFaceMix(EDLFaceSlider Mixer, bool bFemale)
	{
		using S = EDLFaceSlider;
		static const FFaceMix Feminine =
		{
			{ { S::JawWidth, -0.68f }, { S::JawSquare, -0.83f }, { S::ChinWidth, -0.68f }, { S::BrowRidge, -0.9f }, { S::BrowHeight, 0.45f },
			  { S::CheekFullness, 0.38f }, { S::CheekboneHeight, 0.38f }, { S::EyeSize, 0.52f }, { S::NoseWidth, -0.52f }, { S::NoseLift, 0.3f },
			  { S::UpperLip, 0.45f }, { S::LowerLip, 0.45f } },
			{ { TEXT("DL_Waist"), -0.45f }, { TEXT("DL_Hips"), 0.3f }, { TEXT("DL_Shoulders"), -0.3f }, { TEXT("DL_ChestLift"), 0.35f },
			  { TEXT("DL_Neck"), -0.2f } }
		};
		static const FFaceMix Masculine =
		{
			{ { S::JawWidth, 0.75f }, { S::JawSquare, 0.9f }, { S::ChinWidth, 0.68f }, { S::ChinForward, 0.38f }, { S::BrowRidge, 0.98f },
			  { S::BrowHeight, -0.45f }, { S::EyeDepth, 0.45f }, { S::EyeSize, -0.3f }, { S::NoseWidth, 0.45f }, { S::NoseBridge, 0.3f },
			  { S::CheekFullness, -0.3f }, { S::UpperLip, -0.22f } },
			{ { TEXT("DL_Shoulders"), 0.4f }, { TEXT("DL_Muscle"), 0.3f }, { TEXT("DL_Neck"), 0.25f }, { TEXT("DL_Waist"), -0.1f } }
		};
		static const FFaceMix Lips = { { { S::UpperLip, 0.9f }, { S::LowerLip, 0.9f }, { S::MouthForward, 0.2f } }, {} };
		static const FFaceMix None;
		return Mixer == S::Gender ? (bFemale ? Feminine : Masculine) : Mixer == S::LipFullness ? Lips : None;
	}

	const TArray<const TCHAR*>& GetFaceRegions()
	{
		static const TArray<const TCHAR*> Table = { TEXT("FACE"), TEXT("JAW & CHIN"), TEXT("CHEEKS"), TEXT("EYES"), TEXT("BROWS"), TEXT("NOSE"), TEXT("MOUTH"), TEXT("EARS") };
		return Table;
	}

	const TArray<FGroomStyle>& GetGroomStyles()
	{
		static const TArray<FGroomStyle> Table =
		{
			{ TEXT("Bald"),             nullptr,         nullptr, false, {} },
			{ TEXT("Braided ponytail"), TEXT("Ponytail"), TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom.Hair_MyAdvancedGroom"), true,
				{ TEXT("Scalp"), TEXT("Ponytail"), TEXT("Braids"), TEXT("Flyaways"), TEXT("Sideburns") } },
			{ TEXT("Shaggy layers"),    TEXT("Bob"),      TEXT("/Game/Hair_Grooms/Grooms/Hair_Groom_Bob.Hair_Groom_Bob"), false, {} },
			{ TEXT("Bob with fringe"),  TEXT("Bangs"),    TEXT("/Game/Hair_Grooms/Grooms/Hair_Groom_Bangs.Hair_Groom_Bangs"), false, {} },
			{ TEXT("Long curls"),       TEXT("Curly"),    TEXT("/Game/Hair_Grooms/Grooms/Hair_Groom_Curly.Hair_Groom_Curly"), false, {} },
			// Grown strand by strand on each hero's own head (DLCreatorGrooms recipes). New styles go at the end:
			// saved heroes keep the index of their style.
			// Part labels are the recipe's groups in order (DLCreatorGrooms).
			{ TEXT("Buzz cut"),         TEXT("Buzz"),     TEXT("proc:Buzz"),     false, {}, 1.f },
			{ TEXT("Short crop"),       TEXT("Crop"),     TEXT("proc:Crop"),     false, { TEXT("Top"), TEXT("Sides"), TEXT("Back") }, 1.f },
			{ TEXT("Slicked back"),     TEXT("Slick"),    TEXT("proc:Slick"),    false, { TEXT("Top"), TEXT("Sides"), TEXT("Back") }, 0.95f },
			{ TEXT("Long straight"),    TEXT("Long"),     TEXT("proc:Long"),     false, { TEXT("Fringe"), TEXT("Top"), TEXT("Sides"), TEXT("Back") }, 0.9f, 1 },
			{ TEXT("Shoulder waves"),   TEXT("Wavy"),     TEXT("proc:Wavy"),     false, { TEXT("Fringe"), TEXT("Top"), TEXT("Sides"), TEXT("Back") }, 0.9f, 1 },
			{ TEXT("Mohawk"),           TEXT("Mohawk"),   TEXT("proc:Mohawk"),   false, { TEXT("Crest"), TEXT("Sides") }, 1.f, 1 },
			{ TEXT("Undercut"),         TEXT("Undercut"), TEXT("proc:Undercut"), false, { TEXT("Top"), TEXT("Sides") }, 1.f, 1 },
			{ TEXT("Tight curls"),      TEXT("Curls"),    TEXT("proc:Curls"),    false, { TEXT("Top"), TEXT("Sides"), TEXT("Back") }, 1.f },
			{ TEXT("High ponytail"),    TEXT("PonyHigh"), TEXT("proc:PonyHigh"), false, { TEXT("Scalp"), TEXT("Tail"), TEXT("Fringe") }, 0.95f },
			{ TEXT("Twin tails"),       TEXT("Twin"),     TEXT("proc:Twin"),     false, { TEXT("Scalp"), TEXT("Tails"), TEXT("Fringe") }, 0.95f },
			{ TEXT("Top knot"),         TEXT("Knot"),     TEXT("proc:Knot"),     false, { TEXT("Scalp"), TEXT("Knot") }, 0.95f },
			// creator_mesh_hair (8 Dec): Whitie's hair models (Downloads\Hair, Meshy AI), fitted to both hero heads as skinned
			// meshes. Generated by Tools/creator/mesh_hair/make_mesh_hair_table.py: edit there.
#include "CharacterCreator/DLMeshHairStyles.inl"
		};
		return Table;
	}

	FString GetMeshHairPath(const TCHAR* Name, bool bFemale)
	{
		const FString Asset = FString::Printf(TEXT("SKM_DLH_%s_%s"), Name, bFemale ? TEXT("Female") : TEXT("Male"));
		return FString::Printf(TEXT("/Game/CharacterCreator/Hair/Mesh/%s.%s"), *Asset, *Asset);
	}

	FString GetHairThumbPath(const TCHAR* Name)
	{
		const FString Asset = FString::Printf(TEXT("T_HairThumb_%s"), Name ? Name : TEXT("Bald"));
		return FString::Printf(TEXT("/Game/CharacterCreator/Hair/Thumbs/%s.%s"), *Asset, *Asset);
	}

	FName GetMeshHairLengthMorph(const TCHAR* PartLabel)
	{
		return FName(*(FString(TEXT("DLH_Len_")) + FString(PartLabel).Replace(TEXT(" "), TEXT(""))));
	}

	const TArray<FBeardStyle>& GetBeardStyles()
	{
		// New styles go at the end (saved heroes keep the index). 2 = mustache and 4 = short beard are what heroes
		// saved with the old beard pieces are given (FDLAppearance::Decode).
		static const TArray<FBeardStyle> Table =
		{
			{ TEXT("Clean shaven"), nullptr,             nullptr,             0.15f },
			{ TEXT("Stubble"),      nullptr,             nullptr,             1.f },
			{ TEXT("Mustache"),     TEXT("Mustache"),    TEXT("Mustache"),    0.3f },
			{ TEXT("Goatee"),       TEXT("Goatee"),      TEXT("Goatee"),      0.35f },
			{ TEXT("Short beard"),  TEXT("BeardShort"),  TEXT("BeardShort"),  0.7f },
			{ TEXT("Full beard"),   TEXT("BeardFull"),   TEXT("BeardFull"),   0.7f },
			{ TEXT("Long beard"),   TEXT("BeardLong"),   TEXT("BeardLong"),   0.7f },
		};
		return Table;
	}

	const TArray<FAccessory>& GetAccessories()
	{
		static const TArray<FAccessory> Table =
		{
			{ TEXT("Circlet"),     { TEXT("Circlet") } },
			{ TEXT("Bone crown"),  { TEXT("BoneCrown") } },
			{ TEXT("Demon horns"), { TEXT("Horns") } },
			{ TEXT("Earrings"),    { TEXT("EarringL"), TEXT("EarringR") } },
			{ TEXT("Hair pin"),    { TEXT("HairPin") } },
			{ TEXT("Masquerade"),  { TEXT("Masquerade") } },
		};
		return Table;
	}

	FName GetAccessoryBaseId(int32 AccessoryIndex)
	{
		// Same order as GetAccessories(). Never rename: item ids are saved with the heroes.
		static const TCHAR* Keys[] = { TEXT("Circlet"), TEXT("BoneCrown"), TEXT("Horns"), TEXT("Earrings"), TEXT("HairPin"), TEXT("Masquerade") };
		if (AccessoryIndex < 0 || AccessoryIndex >= UE_ARRAY_COUNT(Keys) || AccessoryIndex >= GetAccessories().Num())
		{
			return NAME_None;
		}
		return FName(*FString::Printf(TEXT("Base_Helmet_%s"), Keys[AccessoryIndex]));
	}

	int32 FindAccessoryForBase(FName BaseId)
	{
		if (BaseId.IsNone())
		{
			return INDEX_NONE;
		}
		for (int32 i = 0; i < GetAccessories().Num(); ++i)
		{
			if (GetAccessoryBaseId(i) == BaseId)
			{
				return i;
			}
		}
		return INDEX_NONE;
	}

	FString GetAccessoryMeshPath(const TCHAR* Piece)
	{
		return FString::Printf(TEXT("/Game/CharacterCreator/Accessories/%s/%s/StaticMeshes/SM_Acc_%s.SM_Acc_%s"), Piece, Piece, Piece, Piece);
	}

	const FGroomStyle& GetBrowsGroom()
	{
		static const FGroomStyle Brows = { TEXT("Eyebrows"), TEXT("Brows"), TEXT("/Game/Grooms/FacialHair_Grooms/Eyebrows_M_FlatThick.Eyebrows_M_FlatThick"), true, {} };
		return Brows;
	}

	FString GetGroomPath(const TCHAR* Name, bool bFemale, bool bBinding)
	{
		const FString Asset = FString::Printf(TEXT("%s_%s_%s"), bBinding ? TEXT("GB") : TEXT("GR"), Name, bFemale ? TEXT("Female") : TEXT("Male"));
		return FString::Printf(TEXT("/Game/CharacterCreator/Hair/Grooms/%s.%s"), *Asset, *Asset);
	}

	const TArray<EDLWeaponType>& GetArchetypes()
	{
		static const TArray<EDLWeaponType> Table = []()
		{
			TArray<EDLWeaponType> Result;
			for (const EDLWeaponType Type : DLGameData::GetAllWeaponTypes())
			{
				if (!DLGameData::GetWeaponType(Type).bOffHandOnly)
				{
					Result.Add(Type);
				}
			}
			return Result;
		}();
		return Table;
	}

	const TCHAR* GetBodyMeshPath(bool bFemale, bool bFallback)
	{
		if (bFallback)
		{
			return bFemale
				? TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")
				: TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny");
		}
		return bFemale
			? TEXT("/Game/CharacterCreator/Bodies/SKM_DL_Female.SKM_DL_Female")
			: TEXT("/Game/CharacterCreator/Bodies/SKM_DL_Male.SKM_DL_Male");
	}

	const TCHAR* GetHumanBodyMeshPath(bool bFemale)
	{
		return bFemale
			? TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanFemale.SKM_DL_HumanFemale")
			: TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanMale.SKM_DL_HumanMale");
	}

	const TCHAR* GetHumanHeadMeshPath(bool bFemale)
	{
		return bFemale
			? TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanFemale_Head.SKM_DL_HumanFemale_Head")
			: TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanMale_Head.SKM_DL_HumanMale_Head");
	}

	const TCHAR* GetBodyAnimClassPath(bool bFemale)
	{
		// Native hero animation (Animation/DLHeroAnimInstance): the demo ABP_Manny/ABP_Quinn left heroes in the T-pose.
		(void)bFemale;
		return TEXT("/Script/DeathlessLands.DLHeroAnimInstance");
	}
}
