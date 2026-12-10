// Character creator data: what a hero looks like and what it starts with.
// One small struct (FDLAppearance) is the whole truth: it is saved locally, sent to the server in the join URL,
// and replicated to every client by UDLAppearanceComponent.
#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Core/DLTypes.h"
#include "DLAppearanceTypes.generated.h"

// Body sliders. Stored as one byte each (0..255, 128 = neutral). Order is part of the save format: only append.
UENUM(BlueprintType)
enum class EDLBodySlider : uint8
{
	Height,
	Weight,
	Muscle,
	Shoulders,
	Chest,
	ChestLift,
	ChestSpacing,
	Waist,
	Belly,
	Hips,
	Butt,
	ButtLift,
	Thighs,
	Bulge,
	Neck,
	HeadSize,
	Jiggle,
	LegLength,
	// Added with the eye and makeup update. MakeRandom rolls them from a stream of their own (old seeds keep their look).
	ArmLength,
	ArmThickness,
	HandSize,
	Calves,
	FootWidth,
	Count UMETA(Hidden)
};

// Hair pieces. Each one is a separate mesh on the head that can be lengthened, turned and coloured.
// Order is part of the save format: only append.
UENUM(BlueprintType)
enum class EDLHairPart : uint8
{
	Cap,        // close cover of the scalp
	Top,        // volume on top
	Fringe,     // over the forehead
	SideLeft,
	SideRight,
	Back,       // falls down the back
	Ponytail,
	Bun,
	BraidLeft,
	BraidRight,
	Mohawk,
	Beard,
	Mustache,
	Count UMETA(Hidden)
};

// Face sculpting sliders (MetaHuman face model, baked into morph targets DL_F_<Name> on the head).
// Stored as one byte each, 128 = neutral. Order is part of the save format: only append.
UENUM(BlueprintType)
enum class EDLFaceSlider : uint8
{
	FaceWidth, FaceLength, ForeheadHeight, ForeheadSlope, JawWidth, JawHeight, JawSquare, ChinLength, ChinWidth, ChinForward,
	CheekboneHeight, CheekboneWidth, CheekFullness, EyeSize, EyeHeight, EyeSpacing, EyeTilt, EyeDepth, BrowHeight, BrowAngle,
	BrowRidge, NoseLength, NoseBridge, NoseWidth, NoseTip, NoseLift, MouthWidth, MouthHeight, UpperLip, LowerLip,
	MouthCorners, MouthForward, EarSize, EarAngle, EarPoint, Temples,
	// Mixers: no morph of their own, they push several of the sliders above at once (DLCreator::GetFaceMix).
	Gender, LipFullness,
	// Sculpt sliders added after the mixers (they have morphs: use DLCreator::IsSculptFace, not NumSculptFace, to find them).
	EyeInner, EyeOuter, UpperLid, LidAngle, CornerDepth, UpperLipThick, LowerLipThick, LipPush, Earlobe,
	Count UMETA(Hidden)
};

// Pupil shapes (eye material PupilShape index). Order is part of the save format: only append.
UENUM(BlueprintType)
enum class EDLPupilShape : uint8
{
	Round, CatSlit, GoatBar, Star4, Star5, Ring, Crescent, Heart, Diamond, Cross, Flower, Sunburst, Twin, Hourglass,
	Count UMETA(Hidden)
};

// Iris patterns (eye material IrisPattern index). Order is part of the save format: only append.
UENUM(BlueprintType)
enum class EDLIrisPattern : uint8
{
	Natural, Smooth, Rings, Starburst, Flame, Crystal,
	Count UMETA(Hidden)
};

// Makeup layers, painted over the skin by the face material in this order of entries. Order is part of the save
// format: only append.
UENUM(BlueprintType)
enum class EDLMakeupLayer : uint8
{
	Lipstick, Blush, Eyeshadow, Eyeliner, Highlighter, Freckles,
	Count UMETA(Hidden)
};

USTRUCT(BlueprintType)
struct FDLMakeupLayer
{
	GENERATED_BODY()

	// Index into the layer's styles (DLCreator::GetMakeupLayers).
	UPROPERTY()
	uint8 Style = 0;

	// 0 = off, 255 = full.
	UPROPERTY()
	uint8 Amount = 0;

	// 0 matte .. 255 wet.
	UPROPERTY()
	uint8 Gloss = 0;

	UPROPERTY()
	FColor Color = FColor(150, 40, 60);

	bool operator==(const FDLMakeupLayer& O) const { return Style == O.Style && Amount == O.Amount && Gloss == O.Gloss && Color == O.Color; }
	bool operator!=(const FDLMakeupLayer& O) const { return !(*this == O); }
};

USTRUCT(BlueprintType)
struct FDLHairPiece
{
	GENERATED_BODY()

	UPROPERTY()
	EDLHairPart Part = EDLHairPart::Cap;

	// 0..255 -> 0.4x .. 2.5x length (73 = as made).
	UPROPERTY()
	uint8 Length = 73;

	// 0..255 -> -70 .. +70 degrees, 128 = as modelled.
	UPROPERTY()
	uint8 Yaw = 128;

	UPROPERTY()
	uint8 Pitch = 128;

	UPROPERTY()
	uint8 Roll = 128;

	UPROPERTY()
	FColor Color = FColor(38, 24, 16);

	float GetLengthScale() const { return 0.4f + (Length / 255.f) * 2.1f; }
	static float ByteToAngle(uint8 Value) { return (Value - 128) / 127.f * 70.f; }
	FRotator GetRotationOffset() const { return FRotator(ByteToAngle(Pitch), ByteToAngle(Yaw), ByteToAngle(Roll)); }

	bool operator==(const FDLHairPiece& Other) const
	{
		return Part == Other.Part && Length == Other.Length && Yaw == Other.Yaw && Pitch == Other.Pitch && Roll == Other.Roll && Color == Other.Color;
	}
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAppearance
{
	GENERATED_BODY()

	static constexpr int32 MaxNameLength = 20;
	static constexpr uint8 FormatVersion = 1;

	UPROPERTY()
	FString Name;

	UPROPERTY()
	bool bFemale = true;

	// EDLBodySlider::Count bytes, 128 = neutral.
	UPROPERTY()
	TArray<uint8> Sliders;

	UPROPERTY()
	FColor Skin = FColor(214, 160, 128);

	// Facial hair pieces (beard, mustache). Scalp hair is the groom below.
	UPROPERTY()
	TArray<FDLHairPiece> Hair;

	// Strand hair: index into DLCreator::GetGroomStyles() (0 = bald).
	UPROPERTY()
	uint8 HairStyle = 1;

	UPROPERTY()
	FColor HairColor = FColor(38, 24, 16);

	// Bit per part of the style (DLCreator::FGroomStyle::Parts) that is hidden.
	UPROPERTY()
	uint8 HairPartsHidden = 0;

	UPROPERTY()
	bool bBrows = true;

	// EDLFaceSlider::Count bytes, 128 = neutral.
	UPROPERTY()
	TArray<uint8> Face;

	// Bit per entry of DLCreator::GetAccessories() that is worn.
	UPROPERTY()
	uint8 Accessories = 0;

	// Strand hair length: 0..255 -> 0.3x .. 1x of the style as made (255 = full length).
	UPROPERTY()
	uint8 HairLength = 255;

	// Strand thickness: 0..255 -> 0.6x .. 1.8x (128 = as made). Thicker strands read as denser hair.
	UPROPERTY()
	uint8 HairThickness = 128;

	// Length of each part of the style (DLCreator::FGroomStyle::Parts, in order): 0..255 -> 0.1x .. 1x, on top of HairLength.
	UPROPERTY()
	uint8 HairPartLength[8] = { 255, 255, 255, 255, 255, 255, 255, 255 };

	// Own colour of the parts of the style: bit per part that has one (the others take HairColor), and the colours.
	UPROPERTY()
	uint8 HairPartOwnColor = 0;

	UPROPERTY()
	FColor HairPartColor[8];

	// Own colour of the eyebrows and of the beard (BrowOwnColorBit, BeardOwnColorBit); without the bit they take HairColor.
	UPROPERTY()
	uint8 FacialOwnColor = 0;

	UPROPERTY()
	FColor BrowColor = FColor(38, 24, 16);

	UPROPERTY()
	FColor BeardColor = FColor(38, 24, 16);

	UPROPERTY()
	FColor EyeColor = FColor(96, 64, 40);

	// Facial hair of the MetaHuman heroes: index into DLCreator::GetBeardStyles() (0 = clean shaven).
	UPROPERTY()
	uint8 BeardStyle = 0;

	// 0..255 -> 0.3x .. 1x of the beard as made.
	UPROPERTY()
	uint8 BeardLength = 255;

	// Starting weapon archetype. None = Random.
	UPROPERTY()
	EDLWeaponType Archetype = EDLWeaponType::None;

	// ---- Eyes (the eye material, UDLAppearanceComponent::ApplyEyeColor). EyeColor above is the iris centre. ----
	// Iris outer/border colour.
	UPROPERTY()
	FColor EyeColor2 = FColor(60, 40, 24);

	// 0 = one colour (old look) .. 255 = full two-colour gradient.
	UPROPERTY()
	uint8 IrisBlend = 0;

	// 128 = default size.
	UPROPERTY()
	uint8 IrisSize = 128;

	// 128 = default size.
	UPROPERTY()
	uint8 PupilSize = 128;

	UPROPERTY()
	EDLPupilShape PupilShape = EDLPupilShape::Round;

	UPROPERTY()
	EDLIrisPattern IrisPattern = EDLIrisPattern::Natural;

	UPROPERTY()
	FColor PupilColor = FColor(8, 6, 6);

	UPROPERTY()
	FColor ScleraColor = FColor(204, 199, 194);

	UPROPERTY()
	uint8 ScleraVeins = 40;

	UPROPERTY()
	uint8 EyeGlow = 0;

	// The right eye uses EyeColorRight / EyeColor2Right.
	UPROPERTY()
	bool bHeterochromia = false;

	UPROPERTY()
	FColor EyeColorRight = FColor(96, 64, 40);

	UPROPERTY()
	FColor EyeColor2Right = FColor(60, 40, 24);

	// ---- Makeup: EDLMakeupLayer::Count entries (always, after Sanitize), indexed by EDLMakeupLayer. ----
	UPROPERTY()
	TArray<FDLMakeupLayer> Makeup;

	FDLAppearance();

	// -1..1 (0 = neutral).
	float GetSlider(EDLBodySlider Slider) const;
	// 0..1.
	float GetSlider01(EDLBodySlider Slider) const;
	void SetSlider(EDLBodySlider Slider, float ValueMinusOneToOne);
	float GetFace(EDLFaceSlider Slider) const;
	void SetFace(EDLFaceSlider Slider, float ValueMinusOneToOne);

	static constexpr int32 MaxHairParts = 8;
	float GetHairLengthScale() const { return 0.3f + (HairLength / 255.f) * 0.7f; }
	// Whole length times the part's own length.
	float GetHairPartLengthScale(int32 Part) const
	{
		const float Own = Part >= 0 && Part < MaxHairParts ? 0.1f + (HairPartLength[Part] / 255.f) * 0.9f : 1.f;
		return GetHairLengthScale() * Own;
	}
	float GetBeardLengthScale() const { return 0.3f + (BeardLength / 255.f) * 0.7f; }

	// A makeup layer (a default one, Amount 0, when the array is short).
	const FDLMakeupLayer& GetMakeup(EDLMakeupLayer Layer) const;
	// Pads the array first.
	FDLMakeupLayer& EditMakeup(EDLMakeupLayer Layer);
	// Every layer off (Amount 0, default style and colour).
	void ClearMakeup();
	// EyeColor and every other eye field (iris, pupil, sclera, glow, the other eye), from Other.
	void CopyEyesFrom(const FDLAppearance& Other);
	static float Byte01(uint8 B) { return B / 255.f; }

	static constexpr uint8 BrowOwnColorBit = 1;
	static constexpr uint8 BeardOwnColorBit = 2;
	bool HasHairPartColor(int32 Part) const { return Part >= 0 && Part < MaxHairParts && (HairPartOwnColor & (1u << Part)) != 0; }
	// The colour a part is drawn with: its own, or the hair colour.
	FColor GetHairPartColor(int32 Part) const { return HasHairPartColor(Part) ? HairPartColor[Part] : HairColor; }
	FColor GetBrowColor() const { return (FacialOwnColor & BrowOwnColorBit) ? BrowColor : HairColor; }
	FColor GetBeardColor() const { return (FacialOwnColor & BeardOwnColorBit) ? BeardColor : HairColor; }
	bool HasOwnHairColors() const { return HairPartOwnColor != 0 || FacialOwnColor != 0; }
	// The colour of the whole hair: parts, brows and beard that have their own colour keep it.
	void SetHairColor(const FColor& Color);
	void SetHairPartColor(int32 Part, const FColor& Color);
	void SetBrowColor(const FColor& Color);
	void SetBeardColor(const FColor& Color);
	// Back to the hair colour: one part, the brows, the beard, or all of them.
	void ClearHairPartColor(int32 Part);
	void ClearBrowColor();
	void ClearBeardColor();
	void ClearOwnHairColors();
	float GetHairThicknessScale() const { return HairThickness <= 128 ? 0.6f + (HairThickness / 128.f) * 0.4f : 1.f + ((HairThickness - 128) / 127.f) * 0.8f; }

	const FDLHairPiece* FindHair(EDLHairPart Part) const;
	FDLHairPiece* FindHair(EDLHairPart Part);
	FDLHairPiece& AddHair(EDLHairPart Part);
	void RemoveHair(EDLHairPart Part);

	// Clamps everything a remote client could have tampered with. Always run on the server.
	void Sanitize();

	// Compact text form for the join URL and for saving (base64url, no padding).
	FString Encode() const;
	static bool Decode(const FString& Text, FDLAppearance& Out);

	static FDLAppearance MakeDefault(bool bFemale);
	// bHero: also what only heroes have (a strand beard, hair cut to a length, a dyed part, fantasy eye colours).
	// Townsfolk are made without it and decide their own beards.
	static FDLAppearance MakeRandom(FRandomStream& Stream, bool bHero = false);
	static FString RandomName(FRandomStream& Stream, bool bFemale);

	bool operator==(const FDLAppearance& Other) const;
	bool operator!=(const FDLAppearance& Other) const { return !(*this == Other); }
};

// Static descriptions used by the creator UI and by the code that applies an appearance.
namespace DLCreator
{
	struct FSliderInfo
	{
		EDLBodySlider Slider;
		const TCHAR* Label;
		const TCHAR* Group;       // "BODY", "TORSO", "ARMS", "LOWER BODY", "PHYSICS"
		const TCHAR* Morph;       // morph target driven by this slider, or nullptr (Height, Jiggle, LegLength, ArmLength: bones)
		float MorphScale;         // morph weight at slider = +1
	};
	DEATHLESSLANDS_API const TArray<FSliderInfo>& GetSliders();

	struct FHairPartInfo
	{
		EDLHairPart Part;
		const TCHAR* Label;
		const TCHAR* MeshName;    // /Game/CharacterCreator/Hair/<MeshName>
		bool bFacial;
		bool bSways;              // long pieces lag behind head movement
	};
	DEATHLESSLANDS_API const TArray<FHairPartInfo>& GetHairParts();
	DEATHLESSLANDS_API const FHairPartInfo& GetHairPart(EDLHairPart Part);

	struct FHairStyle
	{
		const TCHAR* Label;
		TArray<EDLHairPart> Parts;
	};
	DEATHLESSLANDS_API const TArray<FHairStyle>& GetHairStyles();

	struct FFaceSliderInfo
	{
		EDLFaceSlider Slider;
		const TCHAR* Name;        // morph DL_F_<Name> (and _Neg), same name as in Tools/creator/mh_face_export.py; null = a mixer
		const TCHAR* Label;
		const TCHAR* Region;      // "FACE", "JAW & CHIN", "CHEEKS", "EYES", "BROWS", "NOSE", "MOUTH", "EARS"
	};
	DEATHLESSLANDS_API const TArray<FFaceSliderInfo>& GetFaceSliders();
	DEATHLESSLANDS_API const TArray<const TCHAR*>& GetFaceRegions();
	// First mixer slider: the sculpt sliders made before the mixers (townsfolk and MakeRandom's old face loop stop
	// before it; the sliders added after the mixers keep old seeds unchanged). UI loops use IsSculptFace instead.
	constexpr int32 NumSculptFace = (int32)EDLFaceSlider::Gender;
	// True when the face slider (EDLFaceSlider index) has a morph of its own (DL_F_<Name>), false for the mixers.
	DEATHLESSLANDS_API bool IsSculptFace(int32 Index);

	// Test only: MakeRandom skips every roll from its newest stream (eyes, makeup, new sliders) when true.
	extern DEATHLESSLANDS_API bool GDisableExtraRolls;

	// A labelled value of a small enum (pupil shapes, iris patterns), in enum order.
	struct FLabelled
	{
		uint8 Value;
		const TCHAR* Label;
	};
	DEATHLESSLANDS_API const TArray<FLabelled>& GetPupilShapes();
	DEATHLESSLANDS_API const TArray<FLabelled>& GetIrisPatterns();

	// Makeup layers in EDLMakeupLayer order (index = layer). Styles: labels, index = FDLMakeupLayer::Style.
	struct FMakeupLayerInfo
	{
		EDLMakeupLayer Layer;
		const TCHAR* Label;
		TArray<const TCHAR*> Styles;
		FColor DefaultColor;
		bool bGloss;              // the layer has a gloss control
	};
	DEATHLESSLANDS_API const TArray<FMakeupLayerInfo>& GetMakeupLayers();

	// Ready-made makeup looks. Layers not listed are off (Amount 0).
	struct FMakeupPreset
	{
		const TCHAR* Label;
		TArray<TPair<EDLMakeupLayer, FDLMakeupLayer>> Layers;
	};
	DEATHLESSLANDS_API const TArray<FMakeupPreset>& GetMakeupPresets();
	// Puts a makeup preset on (every layer it does not list is turned off).
	DEATHLESSLANDS_API void ApplyMakeupPreset(FDLAppearance& A, int32 PresetIndex);
	// What a mixer adds to the other face sliders and to body morphs at full strength. Gender: more feminine on
	// women, more masculine on men.
	struct FFaceMix
	{
		TArray<TPair<EDLFaceSlider, float>> Face;
		TArray<TPair<const TCHAR*, float>> BodyMorphs;
	};
	DEATHLESSLANDS_API const FFaceMix& GetFaceMix(EDLFaceSlider Mixer, bool bFemale);

	// Ready-made faces: a starting point the player can sculpt further. Sliders not listed go back to 0.
	struct FFacePreset
	{
		const TCHAR* Label;
		TArray<TPair<EDLFaceSlider, float>> Values;
	};
	DEATHLESSLANDS_API const TArray<FFacePreset>& GetFacePresets();

	// Strand hair styles, made from the project's grooms by the DLCreatorBuild commandlet (-Grooms), one fitted copy per sex.
	struct FGroomStyle
	{
		const TCHAR* Label;
		const TCHAR* Name;        // /Game/CharacterCreator/Hair/Grooms/GR_<Name>_<Sex> + GB_<Name>_<Sex> (binding); null = bald
		const TCHAR* Source;      // groom it is made from, or "proc:<Recipe>": grown on the hero's own head by DLCreatorGrooms
		bool bMetaHumanSource;    // authored on the MetaHuman head (fitted by vertex correspondence) or not (fitted by shape)
		TArray<const TCHAR*> Parts; // labels of the groom's groups, in group order (per-part toggles); empty = one part
		float Scalp = 0.85f;      // how strongly the scalp under it is shaded with the hair colour (hides gaps between strands)
		int32 ScalpPart = 0;      // the part that covers most of the scalp: the scalp shade takes that part's colour
		// creator_mesh_hair (8 Dec): townsfolk weight of the style per sex (0 = never rolled for NPCs of that sex).
		// Mesh hairs (Source "mesh:<Name>") are skinned meshes, SKM_DLH_<Name>_<Female|Male>, not grooms.
		float NpcFemale = 1.f;
		float NpcMale = 1.f;
		// creator_mesh_hair_v6: withdrawn style (row kept so saved heroes keep their index): not offered in the creator.
		bool bHidden = false;
		bool IsMeshHair() const { return Source && FCString::Strncmp(Source, TEXT("mesh:"), 5) == 0; }
		// The groom to load for this style: null for bald and for mesh hairs.
		const TCHAR* GroomName() const { return IsMeshHair() ? nullptr : Name; }
	};
	DEATHLESSLANDS_API const TArray<FGroomStyle>& GetGroomStyles();
	// creator_mesh_hair: /Game/CharacterCreator/Hair/Mesh/SKM_DLH_<Name>_<Female|Male> and the creator's preview picture
	// /Game/CharacterCreator/Hair/Thumbs/T_HairThumb_<Name> (made for every style DLCreatorBuild -MeshHair builds; strand
	// styles have one when Tools/creator/mesh_hair/thumbs put one in the dump).
	DEATHLESSLANDS_API FString GetMeshHairPath(const TCHAR* Name, bool bFemale);
	DEATHLESSLANDS_API FString GetHairThumbPath(const TCHAR* Name);
	// Morph names on the mesh hairs: per-part length (DLH_Len_<part label without spaces>) and volume.
	DEATHLESSLANDS_API FName GetMeshHairLengthMorph(const TCHAR* PartLabel);

	// Facial hair of the MetaHuman heroes (men): strand beards grown on the hero's own face by DLCreatorGrooms.
	struct FBeardStyle
	{
		const TCHAR* Label;
		const TCHAR* Name;        // GR_<Name>_Male + GB_<Name>_Male; null = no strands (clean shaven, stubble)
		const TCHAR* Recipe;      // DLCreatorGrooms recipe
		float Stubble;            // shaved shadow painted on the skin under and around it (face material)
	};
	DEATHLESSLANDS_API const TArray<FBeardStyle>& GetBeardStyles();
	DEATHLESSLANDS_API const FGroomStyle& GetBrowsGroom();
	DEATHLESSLANDS_API FString GetGroomPath(const TCHAR* Name, bool bFemale, bool bBinding);

	// Head accessories (Meshy, Tools/blender/prep_accessories.py + Tools/creator/import_accessories.py). Each piece is a
	// static mesh /Game/CharacterCreator/Accessories/<Piece>/<Piece>/StaticMeshes/SM_Acc_<Piece> worn on the head mesh
	// socket DL_<Piece> (made by the DLCreatorBuild commandlet -MetaHuman from the head's shape).
	struct FAccessory
	{
		const TCHAR* Label;
		TArray<const TCHAR*> Pieces;
	};
	DEATHLESSLANDS_API const TArray<FAccessory>& GetAccessories();
	DEATHLESSLANDS_API FString GetAccessoryMeshPath(const TCHAR* Piece);
	// Heroes do not pick accessories in the creator any more (Whitie 6 Dec): each one is a special Helmet-slot item,
	// Rare or better, "Base_Helmet_<Key>" in DT_ItemBases (DLCreatorBuild -GearRows adds the rows). Worn, it shows the
	// same meshes on the same head sockets (UDLAppearanceComponent::SetGearAccessories). Townsfolk keep theirs.
	DEATHLESSLANDS_API FName GetAccessoryBaseId(int32 AccessoryIndex);
	// The accessory an item base stands for, or INDEX_NONE.
	DEATHLESSLANDS_API int32 FindAccessoryForBase(FName BaseId);

	// Weapon archetypes a new hero can start with (everything that can swing on left click).
	DEATHLESSLANDS_API const TArray<EDLWeaponType>& GetArchetypes();

	// Asset paths. Bodies fall back to the plain mannequins if the creator bodies have not been built yet.
	DEATHLESSLANDS_API const TCHAR* GetBodyMeshPath(bool bFemale, bool bFallback);
	DEATHLESSLANDS_API const TCHAR* GetBodyAnimClassPath(bool bFemale);
	// MetaHuman hero body and its head (built by Tools/creator/mh_export.py + the DLCreatorBuild commandlet -MetaHuman).
	DEATHLESSLANDS_API const TCHAR* GetHumanBodyMeshPath(bool bFemale);
	DEATHLESSLANDS_API const TCHAR* GetHumanHeadMeshPath(bool bFemale);

	// Name of the URL option that carries the encoded appearance.
	inline const TCHAR* UrlOption() { return TEXT("DLHero"); }
}
