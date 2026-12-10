#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLPreviewAnimInstance.h"
#include "CharacterCreator/DLHairLayout.h"
#include "AnimationRuntime.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"   // creator_mesh_hair: hidden parts by material section
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "DeathlessLands.h"
#include "GroomComponent.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "UObject/UObjectIterator.h"
#include "UObject/ConstructorHelpers.h"

// ===================== Hair layout table =====================

namespace DLHair
{
#include "CharacterCreator/DLHairLayout.inl"

	FVector GetHeadCenter(bool bFemale) { return GHeadCenter[bFemale ? 0 : 1]; }
	FVector GetHeadScale(bool bFemale) { return GHeadScale[bFemale ? 0 : 1]; }

	const FPartFrame& GetFrame(EDLHairPart Part)
	{
		for (const FPartFrame& Frame : GFrames)
		{
			if (Frame.Part == Part)
			{
				return Frame;
			}
		}
		return GFrames[0];
	}
}

// ===================== Settings =====================

static TAutoConsoleVariable<int32> CVarDLJiggle(
	TEXT("dl.Creator.Jiggle"), 1,
	TEXT("0 turns the body jiggle springs off (saves a little CPU per visible hero)."));

static TAutoConsoleVariable<float> CVarDLJiggleStrength(
	TEXT("dl.Creator.JiggleStrength"), 0.6f,
	TEXT("Body jiggle strength for every hero (the creator slider is gone). 0 = off, 0.6 = default (creator_jiggle_calm),\n")
	TEXT("1.25 with dl.Creator.JiggleCalm 0 = the old bouncy look."));

// creator_jiggle_calm (Whitie 8 Dec: breasts, butt and belly bounced too much). Per-area multipliers on top of the
// strength, and the calm springs: stiffer, much more damping (one soft settle instead of several wobbles), less travel.
static TAutoConsoleVariable<float> CVarDLJiggleChest(
	TEXT("dl.Creator.JiggleChest"), 1.f, TEXT("Chest jiggle multiplier (0 = off)."));
static TAutoConsoleVariable<float> CVarDLJiggleButt(
	TEXT("dl.Creator.JiggleButt"), 1.f, TEXT("Butt jiggle multiplier (0 = off)."));
static TAutoConsoleVariable<float> CVarDLJiggleBelly(
	TEXT("dl.Creator.JiggleBelly"), 1.f, TEXT("Belly / bulge jiggle multiplier (0 = off)."));
static TAutoConsoleVariable<int32> CVarDLJiggleCalm(
	TEXT("dl.Creator.JiggleCalm"), 1,
	TEXT("1 = calm springs (default). 0 = the old springs and gains (set before the hero spawns)."));

static TAutoConsoleVariable<float> CVarDLJiggleDistance(
	TEXT("dl.Creator.JiggleDistance"), 3000.f,
	TEXT("Heroes further than this from every camera (cm) do not simulate jiggle."));

// Porcelain skin look: parameters of the human skin materials (M_DL_HumanFace(Male), M_DL_HumanBody, M_DL_Skin; built by
// DLCreatorBuild -SkinLook). 0..1 each; 0 on all four = the skin as it was before. The defaults are the porcelain look
// and match the materials' own defaults (DefaultSkin* in DLCreatorBuild.cpp). Face and body always get the same values.
static TAutoConsoleVariable<float> CVarDLLookSkinSmooth(
	TEXT("dl.Look.SkinSmooth"), 0.6f,
	TEXT("Hero skin: less visible pores and micro detail (softer normal maps and cavities, evened-out face texture). 0 = as before, 0.6 = porcelain, 1 = max."));

static TAutoConsoleVariable<float> CVarDLLookSkinSheen(
	TEXT("dl.Look.SkinSheen"), 0.55f,
	TEXT("Hero skin: gentle even sheen (roughness down to 0.78x, specular +0.1 at 1, keeps a little pore roughness variation). 0 = as before, 0.55 = porcelain."));

static TAutoConsoleVariable<float> CVarDLLookSkinGlow(
	TEXT("dl.Look.SkinGlow"), 0.65f,
	TEXT("Hero skin: subsurface glow (scatter radius 0.7..1 of the porcelain profile: softer, lifted, warm shadows). 0 = about the old radius, 0.65 = porcelain."));

static TAutoConsoleVariable<float> CVarDLLookSkinRosy(
	TEXT("dl.Look.SkinRosy"), 0.5f,
	TEXT("Hero skin: faint natural flush on cheeks, nose and ears (a tint on any skin colour). 0 = none, 0.5 = porcelain, 1 = flushed."));

namespace DLSkinLook
{
	FVector4f Current()
	{
		return FVector4f(
			FMath::Clamp(CVarDLLookSkinSmooth.GetValueOnGameThread(), 0.f, 1.f),
			FMath::Clamp(CVarDLLookSkinSheen.GetValueOnGameThread(), 0.f, 1.f),
			FMath::Clamp(CVarDLLookSkinGlow.GetValueOnGameThread(), 0.f, 1.f),
			FMath::Clamp(CVarDLLookSkinRosy.GetValueOnGameThread(), 0.f, 1.f));
	}

	// Called by the console system (game thread) after any cvar changed: when the skin look did, every live
	// appearance re-applies it, so the look can be dialled in without a rebuild or a new character.
	void OnCVarsChanged()
	{
		static FVector4f Applied(0.6f, 0.55f, 0.65f, 0.5f); // the cvar defaults
		const FVector4f Now = Current();
		if (Now == Applied)
		{
			return;
		}
		Applied = Now;
		for (TObjectIterator<UDLAppearanceComponent> It; It; ++It)
		{
			UDLAppearanceComponent* Comp = *It;
			if (IsValid(Comp) && !Comp->IsTemplate() && Comp->GetWorld())
			{
				Comp->ApplySkinLook();
			}
		}
	}

	static FAutoConsoleVariableSink CVarSink(FConsoleCommandDelegate::CreateStatic(&OnCVarsChanged));
}

namespace
{
	const FName HeadBone(TEXT("head"));
	const FName SkinColorParam(TEXT("SkinColor"));
	const FName HairColorParam(TEXT("HairColor"));

	const TCHAR* SkinMaterialPath = TEXT("/Game/CharacterCreator/Materials/M_DL_Skin.M_DL_Skin");
	const TCHAR* HairMaterialPath = TEXT("/Game/CharacterCreator/Materials/M_DL_Hair.M_DL_Hair");

	// Jiggle morph targets (made by the DLCreatorBuild commandlet). One unit of weight moves the soft area by JiggleMorphCm.
	const FName JChestUp(TEXT("DLJ_Chest_Up")), JChestSide(TEXT("DLJ_Chest_Side")), JChestFwd(TEXT("DLJ_Chest_Fwd"));
	const FName JButtUp(TEXT("DLJ_Butt_Up")), JButtSide(TEXT("DLJ_Butt_Side"));
	const FName JBulgeUp(TEXT("DLJ_Bulge_Up")), JBulgeSide(TEXT("DLJ_Bulge_Side"));
	constexpr float JiggleMorphCm = 4.f;
	constexpr float MaxJiggleWeight = 1.75f;     // old springs
	constexpr float MaxJiggleWeightCalm = 0.9f;  // calm springs: at most ~3.6 cm of travel

	// Morph weights stay positive: the commandlet makes a "<Name>_Neg" target for the other direction.
	void SetSignedMorph(USkeletalMeshComponent* Mesh, const FName& Name, float Weight)
	{
		static TMap<FName, FName> NegNames;
		FName* Neg = NegNames.Find(Name);
		if (!Neg)
		{
			Neg = &NegNames.Add(Name, FName(*(Name.ToString() + TEXT("_Neg"))));
		}
		Mesh->SetMorphTarget(Name, FMath::Max(Weight, 0.f));
		Mesh->SetMorphTarget(*Neg, FMath::Max(-Weight, 0.f));
	}

	template <typename T>
	T* LoadQuiet(const TCHAR* Path)
	{
		return Cast<T>(StaticLoadObject(T::StaticClass(), nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	// ---------- strand hair ----------

	const TCHAR* StrandMaterialPath = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/MI_Hair.MI_Hair");

	// The shortest cut a group can take. The engine cuts a strand by dropping the points past the cut, so a strand
	// whose second point lies past it is gone altogether: no cut goes below one segment of the group's shortest strand.
	float MinGroomLengthScale(const UGroomAsset* Groom, int32 Group)
	{
		const TArray<FHairGroupPlatformData>& Data = Groom->GetHairGroupsPlatformData();
		if (!Data.IsValidIndex(Group))
		{
			return 0.03f;
		}
		// The few stray strands of a fitted groom that have next to no points do not hold the whole group back.
		const FHairStrandsBulkData::FHeader& Header = Data[Group].Strands.BulkData.Header;
		const uint32 Points = FMath::Max(Header.MinPointPerCurve, Header.AvgPointPerCurve / 2);
		// 1.5 segments and a little more: the strands grown by DLCreatorGrooms have their points moved off the even
		// spacing (so a cut moves smoothly over a lock), and a point's place along its strand is stored in 8 bits.
		return Points >= 2 ? FMath::Clamp(1.5f / (Points - 1) + 0.012f, 0.03f, 1.f) : 0.03f;
	}

	// Strand width of a group as the engine draws it: set on the asset, or else the widest strand of the group.
	float GroomGroupWidth(const UGroomAsset* Groom, int32 Group)
	{
		const TArray<FHairGroupsRendering>& Rendering = Groom->GetHairGroupsRendering();
		if (Rendering.IsValidIndex(Group) && Rendering[Group].GeometrySettings.HairWidth_Override)
		{
			return Rendering[Group].GeometrySettings.HairWidth;
		}
		const TArray<FHairGroupPlatformData>& Data = Groom->GetHairGroupsPlatformData();
		const float FromStrands = Data.IsValidIndex(Group) ? Data[Group].Strands.BulkData.GetMaxRadius() * 2.f : 0.f;
		return FromStrands > 0.f ? FromStrands : Rendering.IsValidIndex(Group) ? Rendering[Group].GeometrySettings.HairWidth : 0.01f;
	}

	// Writes a look into the per-group settings of a groom component. True when a value changed.
	// Strands thinner than a pixel show as single bright pixels that come and go (eyebrows, short hair). With stable
	// rasterisation the engine draws them at least a pixel wide.
	TAutoConsoleVariable<int32> CVarDLHairStableRaster(TEXT("dl.Creator.HairStableRaster"), 0,
		TEXT("Strand hair of heroes: 1 = stable rasterisation (no single-pixel glitter, slightly thicker thin hair), 0 = as the groom is."), ECVF_Default);

	// The MetaHuman hair shader at its own roughness looks wet on our strands; a rougher strand reads as dry hair.
	TAutoConsoleVariable<float> CVarDLHairRoughness(TEXT("dl.Creator.HairRoughness"), 0.5f,
		TEXT("Strand hair of heroes: roughness of the hair shader (higher = drier, less shiny). Applies when a groom is set."), ECVF_Default);

	// ---------- porcelain look: hair ----------
	// Realistic hair with volume and a soft sheen. 0 = the look from before, 1 = the default look. A change applies to
	// every hero at once. HairVolume and HairFlyaways are also read by the DLCreatorBuild commandlet (-Grooms): the root
	// lift, the fuller silhouette and the flyaway strands of the grown styles are baked into the groom assets there.
	TAutoConsoleVariable<float> CVarDLLookHairVolume(TEXT("dl.Look.HairVolume"), 1.f,
		TEXT("Hero strand hair volume (0 = as before, 1 = default, 2 = big). At run time: fuller strands (a little wider, thicker at the root, ")
		TEXT("finer at the tip) and lighter self-shadowing. The groom commandlet (-Grooms) bakes root lift and a fuller silhouette with it."), ECVF_Default);
	TAutoConsoleVariable<float> CVarDLLookHairSheen(TEXT("dl.Look.HairSheen"), 1.f,
		TEXT("Soft sheen on hero hair (0 = as before, 1 = default, 2 = glossy): lowers the roughness of the hair shader below dl.Creator.HairRoughness ")
		TEXT("and widens its strand to strand roughness variation, so the highlight is soft and broken up, never a plastic band."), ECVF_Default);
	TAutoConsoleVariable<float> CVarDLLookHairFlyaways(TEXT("dl.Look.HairFlyaways"), 1.f,
		TEXT("Loose flyaway strands on hero hair (0 = none, 1 = default, 2 = many). At run time: width of the groom parts made of flyaways (0 hides them). ")
		TEXT("The groom commandlet (-Grooms) also uses it for how many strands of the grown styles fly away."), ECVF_Default);

	// creator_mesh_hair v7 (Whitie 8 Dec: hair "should be physics based too, not in the air"): mesh hair sways in the
	// material (world position offset), weighted per vertex by how far the hair hangs from the head (vertex colour G).
	TAutoConsoleVariable<float> CVarDLMeshHairSway(TEXT("dl.Look.HairSway"), 1.f,
		TEXT("Mesh hair sway (0 = off, e.g. on Low; 1 = default; 2 = strong): long locks trail behind head movement and drift a little at rest."), ECVF_Scalability);

	float LookValue(const TAutoConsoleVariable<float>& CVar, float Max)
	{
		return FMath::Clamp(CVar.GetValueOnGameThread(), 0.f, Max);
	}

	// The hair shader's shine: the base roughness lowered by the sheen (a satin sheen, never wet), and more roughness
	// variation between strands so the highlight breaks up along the hair.
	void SetStrandSheen(UMaterialInstanceDynamic* MID)
	{
		if (!MID)
		{
			return;
		}
		const float Sheen = LookValue(CVarDLLookHairSheen, 2.f);
		MID->SetScalarParameterValue(TEXT("HairRoughness"), FMath::Clamp(CVarDLHairRoughness.GetValueOnGameThread() - 0.08f * Sheen, 0.22f, 1.f));
		float Variation = 0.f;
		if (MID->Parent && MID->Parent->GetScalarParameterValue(FHashedMaterialParameterInfo(FName(TEXT("RoughnessVariation"))), Variation))
		{
			MID->SetScalarParameterValue(TEXT("RoughnessVariation"), Variation * (1.f + 0.25f * FMath::Min(Sheen, 1.f)));
		}
	}

	// Brings every hero's hair up to date when one of the look settings changes. Compared against the cvar defaults
	// at first (as DLSkinLook::OnCVarsChanged does), so a change that comes with the very first sink call still applies.
	void RefreshHeroHairLook()
	{
		static float Last[4] = { 1.f, 1.f, 1.f, 0.5f }; // the cvar defaults
		const float Now[4] = { CVarDLLookHairVolume.GetValueOnGameThread(), CVarDLLookHairSheen.GetValueOnGameThread(),
			CVarDLLookHairFlyaways.GetValueOnGameThread(), CVarDLHairRoughness.GetValueOnGameThread() };
		if (Now[0] == Last[0] && Now[1] == Last[1] && Now[2] == Last[2] && Now[3] == Last[3])
		{
			return;
		}
		FMemory::Memcpy(Last, Now, sizeof(Last));
		for (TObjectIterator<UDLAppearanceComponent> It; It; ++It)
		{
			UDLAppearanceComponent* Comp = *It;
			if (Comp && !Comp->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) && Comp->IsRegistered() && Comp->GetWorld())
			{
				// Only the look: a full ApplyHairOnly would rebuild the accessories and legacy hair pieces and bring
				// back what the gear hides (UDLGearVisualComponent::ApplyHairMode).
				Comp->ApplyHairLook();
			}
		}
	}
	FAutoConsoleVariableSink CVarDLLookHairSink(FConsoleCommandDelegate::CreateStatic(&RefreshHeroHairLook));

	bool WriteGroomLook(const UGroomAsset* Groom, TArray<FHairGroupDesc>& Descs, const FDLGroomLook& Look)
	{
		const TArray<FHairGroupsRendering>& Rendering = Groom->GetHairGroupsRendering();
		bool bChanged = false;
		if (Descs.Num() != Rendering.Num())
		{
			Descs.Reset();
			Descs.AddDefaulted(Rendering.Num());
			bChanged = true;
		}
		for (int32 Group = 0; Group < Descs.Num(); ++Group)
		{
			FHairGroupDesc& Desc = Descs[Group];
			const bool bFlyaways = Group < 8 && (Look.FlyawayParts & (1u << Group)) != 0;
			const bool bHidden = (Group < 8 && (Look.HiddenParts & (1u << Group)) != 0) || (bFlyaways && Look.FlyawayScale <= 0.01f);
			// A hidden part keeps its strands but draws them with no width and no length.
			const float Width = bHidden ? 0.0001f : GroomGroupWidth(Groom, Group) * Look.WidthScale * (bFlyaways ? FMath::Min(Look.FlyawayScale, 1.5f) : 1.f);
			const float Wanted = Look.LengthScales.Num() > 0 ? Look.LengthScales[FMath::Min(Group, Look.LengthScales.Num() - 1)] : 1.f;
			const float Length = bHidden ? 0.f : FMath::Clamp(Wanted, MinGroomLengthScale(Groom, Group), 1.f);
			const bool bStable = CVarDLHairStableRaster.GetValueOnGameThread() != 0;
			// Root / tip width and shadow density on top of the groom's own (only set when the look asks for a change).
			const FHairGroupsRendering* Own = Rendering.IsValidIndex(Group) ? &Rendering[Group] : nullptr;
			const bool bRoot = !FMath::IsNearlyEqual(Look.RootScale, 1.f);
			const bool bTip = !FMath::IsNearlyEqual(Look.TipScale, 1.f);
			const bool bShadow = !FMath::IsNearlyEqual(Look.ShadowDensity, 1.f);
			const float Root = bRoot ? FMath::Clamp((Own ? Own->GeometrySettings.HairRootScale : 1.f) * Look.RootScale, 0.05f, 2.f) : Desc.HairRootScale;
			const float Tip = bTip ? FMath::Clamp((Own ? Own->GeometrySettings.HairTipScale : 1.f) * Look.TipScale, 0.05f, 2.f) : Desc.HairTipScale;
			const float Shadow = bShadow ? FMath::Clamp((Own ? Own->ShadowSettings.HairShadowDensity : 1.f) * Look.ShadowDensity, 0.05f, 10.f) : Desc.HairShadowDensity;
			if (!Desc.HairWidth_Override || !Desc.HairLengthScale_Override || !FMath::IsNearlyEqual(Desc.HairWidth, Width, 1.e-5f) || !FMath::IsNearlyEqual(Desc.HairLengthScale, Length, 1.e-4f)
				|| Desc.bUseStableRasterization != bStable || Desc.bUseStableRasterization_Override != bStable
				|| Desc.HairRootScale_Override != bRoot || Desc.HairTipScale_Override != bTip || Desc.HairShadowDensity_Override != bShadow
				|| !FMath::IsNearlyEqual(Desc.HairRootScale, Root, 1.e-4f) || !FMath::IsNearlyEqual(Desc.HairTipScale, Tip, 1.e-4f) || !FMath::IsNearlyEqual(Desc.HairShadowDensity, Shadow, 1.e-4f))
			{
				Desc.bUseStableRasterization = bStable;
				Desc.bUseStableRasterization_Override = bStable;
				Desc.HairWidth_Override = true;
				Desc.HairWidth = Width;
				Desc.HairLengthScale_Override = true;
				Desc.HairLengthScale = Length;
				Desc.HairRootScale_Override = bRoot;
				Desc.HairRootScale = Root;
				Desc.HairTipScale_Override = bTip;
				Desc.HairTipScale = Tip;
				Desc.HairShadowDensity_Override = bShadow;
				Desc.HairShadowDensity = Shadow;
				bChanged = true;
			}
		}
		return bChanged;
	}

	// The MetaHuman hair shader takes melanin / redness / dye rather than a colour: maps the picked colour onto them.
	void SetStrandColor(UMaterialInstanceDynamic* MID, const FColor& Color)
	{
		if (!MID)
		{
			return;
		}
		const FLinearColor C = FLinearColor::FromSRGBColor(Color);
		const FLinearColor HSV = FLinearColor(Color.R / 255.f, Color.G / 255.f, Color.B / 255.f).LinearRGBToHSV();
		const float L = FMath::Max(0.f, 0.2126f * C.R + 0.7152f * C.G + 0.0722f * C.B);
		const float Hue = HSV.R, Sat = HSV.G, Val = HSV.B;
		const bool bNaturalHue = Hue < 45.f || Hue > 340.f;
		// Natural hair goes up to ginger; a hue as strong as a pure red is a dye like blue or pink.
		const float Dye = bNaturalHue ? FMath::Clamp((Sat - 0.68f) / 0.12f, 0.f, 1.f) : FMath::Clamp((Sat - 0.25f) / 0.35f, 0.f, 1.f);
		const float NaturalMelanin = FMath::Clamp(1.f - FMath::Pow(L, 0.45f) * 1.25f, 0.f, 1.f);
		const float Melanin = FMath::Lerp(NaturalMelanin, FMath::Clamp(0.1f + (1.f - Val) * 0.7f, 0.f, 1.f), Dye);
		const float Redness = bNaturalHue ? FMath::Clamp(Sat * 1.1f, 0.f, 1.f) * ((Hue < 25.f || Hue > 340.f) ? 1.f : 0.5f) * (1.f - Dye) : 0.f;
		const float White = FMath::Clamp((L - 0.45f) * 2.5f, 0.f, 1.f) * (1.f - Sat);
		const float MaxC = FMath::Max3(C.R, C.G, C.B);
		const FLinearColor Tint = MaxC > 0.f ? FLinearColor(C.R / MaxC, C.G / MaxC, C.B / MaxC) : FLinearColor::White;
		const FLinearColor DyeColor = FLinearColor::LerpUsingHSV(FLinearColor::White, Tint, Dye);
		MID->SetScalarParameterValue(TEXT("hairMelanin"), Melanin);
		MID->SetScalarParameterValue(TEXT("hairRedness"), Redness);
		MID->SetScalarParameterValue(TEXT("WhiteAmount"), White);
		MID->SetVectorParameterValue(TEXT("hairDye"), DyeColor);
	}
}

// ===================== MetaHuman eyes (creator_aaa_eyes) =====================

static TAutoConsoleVariable<int32> CVarDLLookEyeTier(
	TEXT("dl.Look.EyeTier"), 1,
	TEXT("Eyes. 0 = the simple DL eye everywhere (as before). 1 = MetaHuman's refractive eye for natural eyes (round pupil,\n")
	TEXT("natural iris, no glow) when materials and shading are above Low. 2 = the MetaHuman eye for natural eyes on every\n")
	TEXT("setting. Fantasy eyes (other pupils, patterns, glow) always keep the DL eye."));

static TAutoConsoleVariable<int32> CVarDLLookTearLine(
	TEXT("dl.Look.TearLine"), 1,
	TEXT("1 = the MetaHuman tear line (lacrimal fluid) on the lower lid; 0 = keep what the head mesh has. Applies to heads\n")
	TEXT("dressed after the change."));

namespace DLEyeTier
{
	// Graphics level the MetaHuman eye needs: its eye shading and refraction are missing on Low (it went nearly black).
	bool QualityAllowsMetaHumanEye()
	{
		static IConsoleVariable* MatQ = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaterialQualityLevel"));
		static IConsoleVariable* Shading = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.ShadingQuality"));
		const int32 Mat = MatQ ? MatQ->GetInt() : 1;       // 0 Low, 1 High, 2 Medium, 3 Epic
		const int32 Shade = Shading ? Shading->GetInt() : 3;
		return Mat != 0 && Shade >= 1;
	}

	// Last state the sink saw, so it only walks the components when something that matters changed.
	int32 GLastKey = -1;
	void OnCVarsChanged()
	{
		const int32 Key = CVarDLLookEyeTier.GetValueOnGameThread() * 2 + (QualityAllowsMetaHumanEye() ? 1 : 0);
		if (Key != GLastKey)
		{
			const bool bFirst = GLastKey < 0;
			GLastKey = Key;
			if (!bFirst)
			{
				UDLAppearanceComponent::RefreshEyeTiers();
			}
		}
	}
	FAutoConsoleVariableSink GSink(FConsoleCommandDelegate::CreateStatic(&OnCVarsChanged));

	// sRGB picker colour -> hue (0..1), saturation, value, the way MetaHuman's iris colour picker reads them.
	FLinearColor PickerHSV(const FColor& C)
	{
		const FLinearColor HSV = FLinearColor(C.R / 255.f, C.G / 255.f, C.B / 255.f).LinearRGBToHSV();
		return FLinearColor(HSV.R / 360.f, HSV.G, HSV.B, 1.f);
	}

	float ParentScalar(const UMaterialInterface* Parent, FName Name, float Fallback)
	{
		float V = Fallback;
		if (Parent)
		{
			Parent->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), V);
		}
		return V;
	}
}

void UDLAppearanceComponent::RefreshEyeTiers()
{
	for (TObjectIterator<UDLAppearanceComponent> It; It; ++It)
	{
		if (IsValid(*It) && !It->IsTemplate() && It->EyeMaterials.Num() > 0)
		{
			It->ApplyEyeColor();
		}
	}
}

bool UDLAppearanceComponent::WantsMetaHumanEye() const
{
	const int32 Tier = CVarDLLookEyeTier.GetValueOnGameThread();
	if (Tier <= 0 || !MetaHumanEyeMaterial)
	{
		return false;
	}
	const FDLAppearance& A = Appearance;
	// Only natural eyes: the MetaHuman eye has no pupil shapes, patterns, coloured pupils or glow.
	const bool bNatural = A.PupilShape == EDLPupilShape::Round && A.IrisPattern == EDLIrisPattern::Natural && A.EyeGlow == 0
		&& A.PupilColor.R < 40 && A.PupilColor.G < 40 && A.PupilColor.B < 40;
	return bNatural && (Tier >= 2 || DLEyeTier::QualityAllowsMetaHumanEye());
}

// ===================== Component =====================

UDLAppearanceComponent::UDLAppearanceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// After animation: bone positions of this frame are final.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetIsReplicatedByDefault(true);

	// creator_aaa_eyes: hard references, so the cook keeps both (nothing else references them any more).
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> MHEye(
		TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/MI_eye_eyeball_unified_MH_preset_left.MI_eye_eyeball_unified_MH_preset_left"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> TearLine(
		TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/MI_Face_LacrimalFluid.MI_Face_LacrimalFluid"));
	MetaHumanEyeMaterial = MHEye.Get();
	TearLineMaterial = TearLine.Get();
}

void UDLAppearanceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLAppearanceComponent, Appearance);
}

void UDLAppearanceComponent::BeginPlay()
{
	Super::BeginPlay();
	ApplyAppearance();
}

void UDLAppearanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UStaticMeshComponent* Comp : HairComponents)
	{
		if (Comp)
		{
			Comp->DestroyComponent();
		}
	}
	HairComponents.Reset();
	if (HeadComponent)
	{
		HeadComponent->DestroyComponent();
		HeadComponent = nullptr;
	}
	for (UGroomComponent* Groom : { HairGroom.Get(), BrowsGroom.Get(), BeardGroom.Get() })
	{
		if (Groom)
		{
			Groom->DestroyComponent();
		}
	}
	HairGroom = nullptr;
	BrowsGroom = nullptr;
	BeardGroom = nullptr;
	if (MeshHair)
	{
		MeshHair->DestroyComponent();
		MeshHair = nullptr;
	}
	MeshHairMaterials.Reset();
	DestroyAccessories();
	HairStrandMaterials.Reset();
	BrowsStrandMaterials.Reset();
	BeardStrandMaterials.Reset();
	FaceMaterials.Reset();
	EyeMaterials.Reset();
	EyeIsRight.Reset();
		EyeSlots.Reset();
		EyeSimpleParents.Reset();
	HairMaterials.Reset();
	SkinMaterials.Reset();
	SkinMaterialsMesh = nullptr;
	PreviewIdle = nullptr;
	Super::EndPlay(EndPlayReason);
}

bool UDLAppearanceComponent::IsVisualClient() const
{
	return GetNetMode() != NM_DedicatedServer;
}

void UDLAppearanceComponent::SetTargetMesh(USkeletalMeshComponent* Mesh)
{
	TargetMesh = Mesh;
}

USkeletalMeshComponent* UDLAppearanceComponent::GetTargetMesh() const
{
	if (TargetMesh)
	{
		return TargetMesh;
	}
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		return Character->GetMesh();
	}
	return GetOwner() ? GetOwner()->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

void UDLAppearanceComponent::SetAppearance(const FDLAppearance& NewAppearance)
{
	Appearance = NewAppearance;
	Appearance.Sanitize();
	ApplyAppearance();
}

void UDLAppearanceComponent::OnRep_Appearance()
{
	ApplyAppearance();
}

void UDLAppearanceComponent::ApplyAppearance()
{
	if (!HasBegunPlay())
	{
		return;
	}
	ApplyBodyMesh();
	ApplySlidersOnly();
	if (IsVisualClient())
	{
		ApplySkin();
		ApplyHair();
		ResetJiggle();
	}
	SetComponentTickEnabled(IsVisualClient() && GetTargetMesh() != nullptr);
}

void UDLAppearanceComponent::ApplyBodyMesh()
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (!Mesh)
	{
		return;
	}

	// Best body first: MetaHuman hero, then the generated mannequin body, then the plain mannequin.
	USkeletalMesh* Body = LoadQuiet<USkeletalMesh>(DLCreator::GetHumanBodyMeshPath(Appearance.bFemale));
	USkeletalMesh* HeadMesh = Body ? LoadQuiet<USkeletalMesh>(DLCreator::GetHumanHeadMeshPath(Appearance.bFemale)) : nullptr;
	bHumanBody = Body != nullptr;
	if (!Body)
	{
		Body = LoadQuiet<USkeletalMesh>(DLCreator::GetBodyMeshPath(Appearance.bFemale, false));
	}
	bCreatorBody = Body != nullptr;
	if (!Body)
	{
		Body = LoadQuiet<USkeletalMesh>(DLCreator::GetBodyMeshPath(Appearance.bFemale, true));
	}
	if (!Body)
	{
		return; // packs missing: keep whatever mesh the actor has
	}

	const bool bMeshChanged = Mesh->GetSkeletalMeshAsset() != Body;
	if (bMeshChanged)
	{
		Mesh->ClearMorphTargets();
		Mesh->EmptyOverrideMaterials();
		SkinMaterials.Reset();
		SkinMaterialsMesh = nullptr;
		Mesh->SetSkeletalMeshAsset(Body);
	}

	if (IsVisualClient())
	{
		ApplyHead(HeadMesh);
	}

	if (bPreviewMode)
	{
		UAnimSequence* Idle = LoadQuiet<UAnimSequence>(Appearance.bFemale
			? TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Quinn/MF_Idle.MF_Idle")
			: TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Idle.MM_Idle"));
		if (Idle && (bMeshChanged || PreviewIdle != Idle || Mesh->GetAnimClass() != UDLPreviewAnimInstance::StaticClass()))
		{
			// Native preview instance (not single-node playback) so the leg length slider shows.
			PreviewIdle = Idle;
			Mesh->SetAnimInstanceClass(UDLPreviewAnimInstance::StaticClass());
			if (UDLPreviewAnimInstance* Preview = Cast<UDLPreviewAnimInstance>(Mesh->GetAnimInstance()))
			{
				Preview->Clip = Idle;
			}
		}
	}
	else if (UClass* AnimClass = StaticLoadClass(UAnimInstance::StaticClass(), nullptr, DLCreator::GetBodyAnimClassPath(Appearance.bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		if (Mesh->GetAnimClass() != AnimClass)
		{
			Mesh->SetAnimInstanceClass(AnimClass);
		}
	}
}

void UDLAppearanceComponent::ApplyHead(USkeletalMesh* HeadMesh)
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (!HeadMesh || !Mesh)
	{
		if (HeadComponent)
		{
			HeadComponent->DestroyComponent();
			HeadComponent = nullptr;
		}
		FaceMaterials.Reset();
		EyeMaterials.Reset();
		EyeIsRight.Reset();
		EyeSlots.Reset();
		EyeSimpleParents.Reset();
		return;
	}
	if (!HeadComponent)
	{
		HeadComponent = NewObject<USkeletalMeshComponent>(GetOwner(), TEXT("DLHead"));
		HeadComponent->SetupAttachment(Mesh);
		HeadComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HeadComponent->SetGenerateOverlapEvents(false);
		HeadComponent->bReceivesDecals = false;
		HeadComponent->RegisterComponent();
	}
	if (HeadComponent->GetAttachParent() != Mesh)
	{
		HeadComponent->AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	if (HeadComponent->GetSkeletalMeshAsset() != HeadMesh)
	{
		HeadComponent->SetSkeletalMeshAsset(HeadMesh);
		FaceMaterials.Reset();
		EyeMaterials.Reset();
		EyeIsRight.Reset();
		EyeSlots.Reset();
		EyeSimpleParents.Reset();
	}
	HeadComponent->SetLeaderPoseComponent(Mesh);
	HeadComponent->SetCastShadow(Mesh->CastShadow);
	HeadComponent->SetVisibility(Mesh->IsVisible());
}

// creator_anatomy (Whitie 8 Dec: "make sure all sliders work anatomically correct").
static TAutoConsoleVariable<int32> CVarDLAnatomyGuard(
	TEXT("dl.Creator.AnatomyGuard"), 1,
	TEXT("1 = body/face morphs stay inside the shapes they were made for (no overshoot past +-1), the generated sliders\n")
	TEXT("(chest lift, butt lift, belly, bulge) are limited to the range where they still look natural, and sliders that\n")
	TEXT("fight each other (thin waist on a heavy body, big belly on top of weight, lifting a very large chest) are eased.\n")
	TEXT("0 = the old raw values."));

namespace DLAnatomy
{
	// How far a slider's morph may go (weight at slider +1 / -1). MetaHuman-baked sliders (Weight, Muscle, Shoulders,
	// Chest, ChestSpacing, Waist, Hips, Butt, Thighs, Neck) are real MetaHuman shapes up to +-1 and keep 1. The others
	// are generated by DLCreatorBuild and slide the surface, which looks wrong at the ends.
	struct FRange { EDLBodySlider Slider; float Pos, Neg; float FemalePos = -1.f; };
	const FRange Ranges[] =
	{
		{ EDLBodySlider::ChestLift,    0.6f,  0.6f, 1.0f },   // creator_chest_lift: women's lift is a swing, safe to +1
		{ EDLBodySlider::ButtLift,     0.6f,  0.55f },
		{ EDLBodySlider::Belly,        0.7f,  1.0f },
		{ EDLBodySlider::Bulge,        0.85f, 1.0f, 0.3f },   // on women a small mound only
		{ EDLBodySlider::ArmThickness, 0.8f,  0.8f },
		{ EDLBodySlider::Calves,       0.8f,  0.8f },
		{ EDLBodySlider::HandSize,     0.8f,  0.8f },
		{ EDLBodySlider::FootWidth,    0.7f,  0.7f },
		{ EDLBodySlider::HeadSize,     0.8f,  0.8f },
	};

	float Guard(EDLBodySlider Slider, float Value, const FDLAppearance& A)
	{
		Value = FMath::Clamp(Value, -1.f, 1.f);
		const float Weight = FMath::Max(A.GetSlider(EDLBodySlider::Weight), 0.f);
		const float Chest = FMath::Max(A.GetSlider(EDLBodySlider::Chest), 0.f);
		const float Butt = FMath::Max(A.GetSlider(EDLBodySlider::Butt), 0.f);
		// Sliders that fight each other.
		if (Slider == EDLBodySlider::Waist && Value < 0.f)
		{
			Value *= 1.f - 0.5f * Weight;        // a wasp waist on a heavy body pinches
		}
		if (Slider == EDLBodySlider::Belly && Value > 0.f)
		{
			Value *= 1.f - 0.4f * Weight;        // the MetaHuman weight shape already has the belly
		}
		if (Slider == EDLBodySlider::ChestLift && Value > 0.f)
		{
			Value *= 1.f - 0.35f * Chest;        // lifting a very large chest tears it off the ribcage
		}
		if (Slider == EDLBodySlider::ButtLift && Value > 0.f)
		{
			Value *= 1.f - 0.3f * Butt;
		}
		for (const FRange& R : Ranges)
		{
			if (R.Slider == Slider)
			{
				const float Pos = A.bFemale && R.FemalePos >= 0.f ? R.FemalePos : R.Pos;
				Value *= Value >= 0.f ? Pos : R.Neg;
				break;
			}
		}
		return Value;
	}
}

namespace
{
	// A face slider's value with the mixer sliders (femininity / masculinity, lip fullness) added in.
	float EffectiveFace(const FDLAppearance& Appearance, EDLFaceSlider Slider)
	{
		float V = Appearance.GetFace(Slider);
		for (const EDLFaceSlider Mixer : { EDLFaceSlider::Gender, EDLFaceSlider::LipFullness })
		{
			for (const TPair<EDLFaceSlider, float>& Mix : DLCreator::GetFaceMix(Mixer, Appearance.bFemale).Face)
			{
				V += Mix.Key == Slider ? Mix.Value * Appearance.GetFace(Mixer) : 0.f;
			}
		}
		// creator_anatomy: the face shapes are MetaHuman exports at +-1; past that they were extrapolated.
		const float Limit = CVarDLAnatomyGuard.GetValueOnGameThread() != 0 ? 1.f : 1.25f;
		return FMath::Clamp(V, -Limit, Limit);
	}
}

void UDLAppearanceComponent::ApplySlidersOnly()
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (!Mesh)
	{
		return;
	}

	// Height is a plain scale: the mesh origin is at the feet, so they stay on the ground.
	const float HeightScale = 1.f + 0.10f * Appearance.GetSlider(EDLBodySlider::Height);
	Mesh->SetRelativeScale3D(FVector(HeightScale));

	if (!IsVisualClient())
	{
		return;
	}
	// Mixer sliders (femininity / masculinity, lip fullness) push several body and face morphs at once.
	const float Gender = Appearance.GetFace(EDLFaceSlider::Gender);
	const DLCreator::FFaceMix& GenderMix = DLCreator::GetFaceMix(EDLFaceSlider::Gender, Appearance.bFemale);
	for (const DLCreator::FSliderInfo& Info : DLCreator::GetSliders())
	{
		if (Info.Morph)
		{
			float Value = Appearance.GetSlider(Info.Slider) * Info.MorphScale;
			if (Info.Slider == EDLBodySlider::Neck && !HasHumanBody())
			{
				Value = 0.f; // "Neck length" is bones on the MetaHuman bodies; on the older bodies this morph is neck girth
			}
			for (const TPair<const TCHAR*, float>& Mix : GenderMix.BodyMorphs)
			{
				if (FCString::Strcmp(Mix.Key, Info.Morph) == 0)
				{
					Value = FMath::Clamp(Value + Mix.Value * Gender, -1.25f, 1.25f);
				}
			}
			if (CVarDLAnatomyGuard.GetValueOnGameThread() != 0)
			{
				Value = DLAnatomy::Guard(Info.Slider, Value, Appearance);
			}
			SetSignedMorph(Mesh, FName(Info.Morph), Value);
			if (HeadComponent)
			{
				// The head's neck flap carries copies of the body morphs, so the collar stays seamless.
				SetSignedMorph(HeadComponent, FName(Info.Morph), Value);
			}
			if (MeshHair)
			{
				SetSignedMorph(MeshHair, FName(Info.Morph), Value);   // creator_mesh_hair: copies of the head's and body's morphs
			}
		}
	}
	UpdateAccessoryFit();
	// Face sculpt (morphs on the separate head mesh).
	if (HeadComponent)
	{
		static TArray<FName> FaceMorphs;
		const TArray<DLCreator::FFaceSliderInfo>& Faces = DLCreator::GetFaceSliders();
		if (FaceMorphs.Num() != Faces.Num())
		{
			FaceMorphs.Reset();
			for (const DLCreator::FFaceSliderInfo& Info : Faces)
			{
				FaceMorphs.Add(Info.Name ? FName(FString(TEXT("DL_F_")) + Info.Name) : NAME_None);
			}
		}
		for (int32 i = 0; i < Faces.Num(); ++i)
		{
			if (!FaceMorphs[i].IsNone())
			{
				SetSignedMorph(HeadComponent, FaceMorphs[i], EffectiveFace(Appearance, Faces[i].Slider));
				if (MeshHair)
				{
					SetSignedMorph(MeshHair, FaceMorphs[i], EffectiveFace(Appearance, Faces[i].Slider));
				}
			}
		}
	}
}

void UDLAppearanceComponent::ApplyColorsOnly()
{
	if (!IsVisualClient())
	{
		return;
	}
	ApplySkin();
	const FLinearColor Fallback(0.05f, 0.03f, 0.02f);
	for (int32 i = 0; i < HairMaterials.Num(); ++i)
	{
		if (UMaterialInstanceDynamic* MID = HairMaterials[i])
		{
			const FDLHairPiece* Piece = Appearance.FindHair((EDLHairPart)i);
			const FLinearColor Color = Piece ? FLinearColor::FromSRGBColor(Piece->Color) : Fallback;
			MID->SetVectorParameterValue(HairColorParam, Color);
			MID->SetVectorParameterValue(TEXT("Color"), Color); // engine basic-shape material fallback
		}
	}
	ApplyHairStrandColor();
}

void UDLAppearanceComponent::ApplyHairOnly()
{
	if (IsVisualClient())
	{
		ApplyHair();
		ApplySkin(); // beard choice drives the stubble on MetaHuman faces
	}
}

void UDLAppearanceComponent::ApplySkin()
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const int32 NumSlots = Mesh->GetNumMaterials();
	if (SkinMaterialsMesh != Mesh->GetSkeletalMeshAsset() || SkinMaterials.Num() != NumSlots)
	{
		SkinMaterials.Reset();
		SkinMaterialsMesh = Mesh->GetSkeletalMeshAsset();
		// MetaHuman bodies already carry their realistic skin material; others get ours (or keep their own).
		UMaterialInterface* SkinBase = bHumanBody ? nullptr : LoadQuiet<UMaterialInterface>(SkinMaterialPath);
		for (int32 Slot = 0; Slot < NumSlots; ++Slot)
		{
			UMaterialInterface* Base = SkinBase ? SkinBase : Mesh->GetSkeletalMeshAsset()->GetMaterials().IsValidIndex(Slot)
				? Mesh->GetSkeletalMeshAsset()->GetMaterials()[Slot].MaterialInterface.Get() : Mesh->GetMaterial(Slot);
			UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
			SkinMaterials.Add(MID);
			if (MID)
			{
				Mesh->SetMaterial(Slot, MID);
			}
		}
	}

	// Face: only the skin slots (head_shader, head_LODn_shader) take the colour; eyes and teeth keep theirs.
	if (HeadComponent && HeadComponent->GetSkeletalMeshAsset() && FaceMaterials.Num() == 0)
	{
		const TArray<FSkeletalMaterial>& Slots = HeadComponent->GetSkeletalMeshAsset()->GetMaterials();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			if (Slots[Slot].MaterialSlotName.ToString().StartsWith(TEXT("head")) && Slots[Slot].MaterialInterface)
			{
				UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Slots[Slot].MaterialInterface, this);
				HeadComponent->SetMaterial(Slot, MID);
				FaceMaterials.Add(MID);
			}
		}
		// Eyeballs (eyeLeft_shader, eyeRight_shader): their own material instances, for the eye colour.
		EyeMaterials.Reset();
		EyeIsRight.Reset();
		EyeSlots.Reset();
		EyeSimpleParents.Reset();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			const FString SlotName = Slots[Slot].MaterialSlotName.ToString();
			const bool bRight = SlotName.StartsWith(TEXT("eyeRight"));
			if ((SlotName.StartsWith(TEXT("eyeLeft")) || bRight) && Slots[Slot].MaterialInterface)
			{
				UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Slots[Slot].MaterialInterface, this);
				HeadComponent->SetMaterial(Slot, MID);
				EyeMaterials.Add(MID);
				EyeIsRight.Add(bRight);
				EyeSlots.Add(Slot);
				EyeSimpleParents.Add(Slots[Slot].MaterialInterface);
			}
			// creator_aaa_eyes: the wet line along the lower lid (eyeEdge_shader). Heads built before this pack have
			// it hidden (M_DL_Hide); dl.Look.TearLine 0 keeps what the head has.
			else if (SlotName.StartsWith(TEXT("eyeEdge")) && TearLineMaterial && CVarDLLookTearLine.GetValueOnGameThread() > 0)
			{
				HeadComponent->SetMaterial(Slot, TearLineMaterial);
			}
		}
	}
	ApplyEyeColor();
	ApplyMakeup();

	const FLinearColor Skin = FLinearColor::FromSRGBColor(Appearance.Skin);
	// Facial hair on MetaHuman heroes: strand beards (ApplyGrooms) over a shaved shadow in the face material.
	const TArray<DLCreator::FBeardStyle>& Beards = DLCreator::GetBeardStyles();
	// Looks from before the strand beards (townsfolk) say "beard" with the old beard pieces: they keep what they had,
	// the shaved shadow alone.
	const bool bOldBeard = Appearance.BeardStyle == 0 && !Appearance.bFemale;
	const float Stubble = bOldBeard && Appearance.FindHair(EDLHairPart::Beard) ? 1.f : bOldBeard && Appearance.FindHair(EDLHairPart::Mustache) ? 0.8f
		: Beards.IsValidIndex(Appearance.BeardStyle) ? Beards[Appearance.BeardStyle].Stubble : 0.15f;
	// The scalp under strand hair is shaded with the hair colour, so no skin shows between the strands.
	const TArray<DLCreator::FGroomStyle>& GroomStyles = DLCreator::GetGroomStyles();
	const float Scalp = GroomStyles.IsValidIndex(Appearance.HairStyle) && GroomStyles[Appearance.HairStyle].Name ? GroomStyles[Appearance.HairStyle].Scalp : 0.f;
	// In the colour of the part that covers most of the scalp (the hair colour unless that part has its own).
	const int32 ScalpPart = GroomStyles.IsValidIndex(Appearance.HairStyle) ? GroomStyles[Appearance.HairStyle].ScalpPart : 0;
	const FLinearColor ScalpColor = FLinearColor::FromSRGBColor(Appearance.GetHairPartColor(ScalpPart));
	for (UMaterialInstanceDynamic* MID : FaceMaterials)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(SkinColorParam, Skin);
			MID->SetScalarParameterValue(TEXT("Stubble"), Stubble);
			MID->SetScalarParameterValue(TEXT("ScalpHair"), Scalp);
			MID->SetVectorParameterValue(TEXT("ScalpColor"), ScalpColor);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("DLCreatorShots")))
	{
		UE_LOG(LogTemp, Display, TEXT("DLSkin: skin %s, %d face MIDs, %d body MIDs"), *Skin.ToString(), FaceMaterials.Num(), SkinMaterials.Num());
		for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* M = Mesh->GetMaterial(Slot);
			FLinearColor V(-1, -1, -1);
			if (M)
			{
				M->GetVectorParameterValue(FHashedMaterialParameterInfo(SkinColorParam), V);
			}
			UE_LOG(LogTemp, Display, TEXT("DLSkin: body slot %d %s (base %s) SkinColor %s"), Slot, M ? *M->GetName() : TEXT("none"), M && M->GetBaseMaterial() ? *M->GetBaseMaterial()->GetName() : TEXT("none"), *V.ToString());
		}
	}
	for (UMaterialInstanceDynamic* MID : SkinMaterials)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(SkinColorParam, Skin);
			MID->SetVectorParameterValue(TEXT("Tint"), Skin); // mannequin material fallback
			if (FParse::Param(FCommandLine::Get(), TEXT("DLNoUnderwear"))) // QA: check the painted skin under the base clothing
			{
				MID->SetScalarParameterValue(TEXT("Underwear"), 0.f);
			}
		}
	}
	ApplySkinLook();
}

void UDLAppearanceComponent::ApplySkinLook()
{
	static const FName SmoothName(TEXT("SkinSmooth"));
	static const FName SheenName(TEXT("SkinSheen"));
	static const FName GlowName(TEXT("SkinGlow"));
	static const FName RosyName(TEXT("SkinRosy"));
	const FVector4f Look = DLSkinLook::Current();
	// The same values on the face and the body: their neck blend matches only when both skins have the same finish.
	for (const TArray<TObjectPtr<UMaterialInstanceDynamic>>* List : { &FaceMaterials, &SkinMaterials })
	{
		for (UMaterialInstanceDynamic* MID : *List)
		{
			if (MID)
			{
				MID->SetScalarParameterValue(SmoothName, Look.X);
				MID->SetScalarParameterValue(SheenName, Look.Y);
				MID->SetScalarParameterValue(GlowName, Look.Z);
				MID->SetScalarParameterValue(RosyName, Look.W);
			}
		}
	}
}

void UDLAppearanceComponent::ApplyEyeColor()
{
	// M_DL_Eye (DLCreatorBuild): iris centre and border colours, pattern, pupil shape, sclera, veins and glow.
	static const FName EyeColorName(TEXT("EyeColor"));
	static const FName EyeColor2Name(TEXT("EyeColor2"));
	static const FName IrisBlendName(TEXT("IrisBlend"));
	static const FName IrisSizeName(TEXT("IrisSize"));
	static const FName PupilSizeName(TEXT("PupilSize"));
	static const FName PupilShapeName(TEXT("PupilShape"));
	static const FName IrisPatternName(TEXT("IrisPattern"));
	static const FName PupilColorName(TEXT("PupilColor"));
	static const FName ScleraColorName(TEXT("ScleraColor"));
	static const FName ScleraVeinsName(TEXT("ScleraVeins"));
	static const FName EyeGlowName(TEXT("EyeGlow"));

	const FDLAppearance& A = Appearance;
	const FLinearColor IrisLeft = FLinearColor::FromSRGBColor(A.EyeColor);
	const FLinearColor RimLeft = FLinearColor::FromSRGBColor(A.EyeColor2);
	const FLinearColor IrisRight = A.bHeterochromia ? FLinearColor::FromSRGBColor(A.EyeColorRight) : IrisLeft;
	const FLinearColor RimRight = A.bHeterochromia ? FLinearColor::FromSRGBColor(A.EyeColor2Right) : RimLeft;
	const float IrisS = (A.IrisSize - 128) / 127.f;
	const float PupilS = (A.PupilSize - 128) / 127.f;
	const float IrisSize = 0.92f * (1.f + 0.15f * IrisS);
	const float PupilSize = 0.335f * (1.f + 0.45f * PupilS);
	const FLinearColor Pupil = FLinearColor::FromSRGBColor(A.PupilColor);
	const FLinearColor Sclera = FLinearColor::FromSRGBColor(A.ScleraColor);
	// creator_aaa_eyes: natural eyes on Medium and up get MetaHuman's refractive eye; the rest keep M_DL_Eye. Each eye's
	// MID is remade from the right parent when the tier changes (look change or graphics setting).
	const bool bMetaHuman = WantsMetaHumanEye();
	for (int32 i = 0; i < EyeMaterials.Num(); ++i)
	{
		UMaterialInterface* WantParent = bMetaHuman ? MetaHumanEyeMaterial.Get() : (EyeSimpleParents.IsValidIndex(i) ? EyeSimpleParents[i].Get() : nullptr);
		if (WantParent && EyeMaterials[i] && EyeMaterials[i]->Parent != WantParent && HeadComponent && EyeSlots.IsValidIndex(i))
		{
			UMaterialInstanceDynamic* NewMID = UMaterialInstanceDynamic::Create(WantParent, this);
			HeadComponent->SetMaterial(EyeSlots[i], NewMID);
			EyeMaterials[i] = NewMID;
		}
		UMaterialInstanceDynamic* MID = EyeMaterials[i];
		if (!MID)
		{
			continue;
		}
		const bool bRight = EyeIsRight.IsValidIndex(i) && EyeIsRight[i];
		if (MID->Parent == MetaHumanEyeMaterial && MetaHumanEyeMaterial)
		{
			// MetaHuman unified eye parameters (names read from the preset instance). Sizes are scaled from the preset's
			// own values, so the creator's 50 = the MetaHuman default.
			static const FName PriHue(TEXT("Iris Primary Color Hue")), PriVal(TEXT("Iris Primary Color Value"));
			static const FName SecHue(TEXT("Iris Secondary Color Hue")), SecVal(TEXT("Iris Secondary Color Value"));
			static const FName BlendSwitch(TEXT("Iris Color Blend Switch")), BlendCover(TEXT("Iris Color Blend Coverage"));
			static const FName Saturation(TEXT("Iris Global Saturation")), IrisScale(TEXT("Iris Scale"));
			static const FName Dilation(TEXT("Pupil Dilation")), ScleraMul(TEXT("Sclera Color Multiply"));
			static const FName Veins(TEXT("Sclera Irritation Veins Opacity"));
			UMaterialInterface* P = MetaHumanEyeMaterial;
			const FLinearColor Pri = DLEyeTier::PickerHSV(bRight && A.bHeterochromia ? A.EyeColorRight : A.EyeColor);
			const FLinearColor Sec = DLEyeTier::PickerHSV(bRight && A.bHeterochromia ? A.EyeColor2Right : A.EyeColor2);
			const float Blend = FDLAppearance::Byte01(A.IrisBlend);
			MID->SetScalarParameterValue(PriHue, Pri.R);
			MID->SetScalarParameterValue(PriVal, Pri.B);
			MID->SetScalarParameterValue(SecHue, Blend > 0.f ? Sec.R : Pri.R);
			MID->SetScalarParameterValue(SecVal, Blend > 0.f ? Sec.B : Pri.B);
			MID->SetScalarParameterValue(BlendSwitch, Blend > 0.f ? 1.f : 0.f);
			MID->SetScalarParameterValue(BlendCover, Blend);
			// Grey and pale eyes: the picker's colours are saturated, so low saturation is passed on here.
			const float BaseSat = DLEyeTier::ParentScalar(P, Saturation, 1.f);
			MID->SetScalarParameterValue(Saturation, BaseSat * FMath::Clamp(Pri.G / 0.55f, 0.f, 1.3f));
			MID->SetScalarParameterValue(IrisScale, DLEyeTier::ParentScalar(P, IrisScale, 1.f) * (1.f + 0.12f * IrisS));
			MID->SetScalarParameterValue(Dilation, DLEyeTier::ParentScalar(P, Dilation, 0.5f) * (1.f + 0.45f * PupilS));
			MID->SetVectorParameterValue(ScleraMul, Sclera);
			const float BaseVeins = DLEyeTier::ParentScalar(P, Veins, 0.f);
			MID->SetScalarParameterValue(Veins, FMath::Lerp(BaseVeins, 1.f, FDLAppearance::Byte01(A.ScleraVeins)));
			continue;
		}
		MID->SetVectorParameterValue(EyeColorName, bRight ? IrisRight : IrisLeft);
		MID->SetVectorParameterValue(EyeColor2Name, bRight ? RimRight : RimLeft);
		MID->SetScalarParameterValue(IrisBlendName, FDLAppearance::Byte01(A.IrisBlend));
		MID->SetScalarParameterValue(IrisSizeName, IrisSize);
		MID->SetScalarParameterValue(PupilSizeName, PupilSize);
		MID->SetScalarParameterValue(PupilShapeName, (float)(uint8)A.PupilShape);
		MID->SetScalarParameterValue(IrisPatternName, (float)(uint8)A.IrisPattern);
		MID->SetVectorParameterValue(PupilColorName, Pupil);
		MID->SetVectorParameterValue(ScleraColorName, Sclera);
		MID->SetScalarParameterValue(ScleraVeinsName, FDLAppearance::Byte01(A.ScleraVeins));
		MID->SetScalarParameterValue(EyeGlowName, FDLAppearance::Byte01(A.EyeGlow));
	}
}

void UDLAppearanceComponent::ApplyMakeup()
{
	// Face material (DLCreatorBuild -Makeup): MU_<Layer>Color / Amount / Gloss / Style, layer names in EDLMakeupLayer order.
	struct FLayerParams
	{
		FName Color, Amount, Gloss, Style;
	};
	static const TArray<FLayerParams> Params = []()
	{
		static const TCHAR* Names[] = { TEXT("Lipstick"), TEXT("Blush"), TEXT("Eyeshadow"), TEXT("Eyeliner"), TEXT("Highlighter"), TEXT("Freckles") };
		static_assert((int32)UE_ARRAY_COUNT(Names) == (int32)EDLMakeupLayer::Count, "one parameter name per makeup layer");
		TArray<FLayerParams> Result;
		for (const TCHAR* N : Names)
		{
			Result.Add({ FName(*FString::Printf(TEXT("MU_%sColor"), N)), FName(*FString::Printf(TEXT("MU_%sAmount"), N)),
				FName(*FString::Printf(TEXT("MU_%sGloss"), N)), FName(*FString::Printf(TEXT("MU_%sStyle"), N)) });
		}
		return Result;
	}();
	for (UMaterialInstanceDynamic* MID : FaceMaterials)
	{
		if (!MID)
		{
			continue;
		}
		for (int32 Layer = 0; Layer < Params.Num(); ++Layer)
		{
			const FDLMakeupLayer& L = Appearance.GetMakeup((EDLMakeupLayer)Layer);
			MID->SetVectorParameterValue(Params[Layer].Color, FLinearColor::FromSRGBColor(L.Color));
			MID->SetScalarParameterValue(Params[Layer].Amount, FDLAppearance::Byte01(L.Amount));
			MID->SetScalarParameterValue(Params[Layer].Gloss, FDLAppearance::Byte01(L.Gloss));
			MID->SetScalarParameterValue(Params[Layer].Style, (float)L.Style);
		}
	}
}

void UDLAppearanceComponent::ApplyHair()
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	const int32 NumParts = (int32)EDLHairPart::Count;
	HairComponents.SetNum(NumParts);
	HairMaterials.SetNum(NumParts);
	HairBaseTransforms.SetNum(NumParts);
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const FReferenceSkeleton& RefSkeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const int32 HeadIndex = RefSkeleton.FindBoneIndex(HeadBone);
	if (HeadIndex == INDEX_NONE)
	{
		return;
	}
	const FTransform HeadRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, HeadIndex);

	// Pieces are laid out around the female head centre; move them to this body's head centre and size.
	const float HeadSize = 1.f + DLHair::HeadSizeRange * Appearance.GetSlider(EDLBodySlider::HeadSize);
	const FVector Scale = DLHair::GetHeadScale(Appearance.bFemale) * HeadSize;
	const FVector LayoutCenter = DLHair::GetHeadCenter(true);
	const FVector HeadCenter = DLHair::GetHeadCenter(Appearance.bFemale);

	UMaterialInterface* HairBase = nullptr;
	for (int32 i = 0; i < NumParts; ++i)
	{
		const EDLHairPart Part = (EDLHairPart)i;
		// MetaHuman heroes: the old static beard and mustache pieces do not fit the MetaHuman face (they stuck out
		// in front of the mouth). Their beard shows as shaved stubble in the face material instead (SetStubble).
		const FDLHairPiece* Piece = bHumanBody && DLCreator::GetHairPart(Part).bFacial ? nullptr : Appearance.FindHair(Part);
		UStaticMeshComponent* Comp = HairComponents[i];

		if (!Piece)
		{
			if (Comp)
			{
				Comp->DestroyComponent();
				HairComponents[i] = nullptr;
				HairMaterials[i] = nullptr;
			}
			continue;
		}

		const DLCreator::FHairPartInfo& Info = DLCreator::GetHairPart(Part);
		if (!Comp)
		{
			UStaticMesh* PartMesh = LoadQuiet<UStaticMesh>(*FString::Printf(TEXT("/Game/CharacterCreator/Hair/%s.%s"), Info.MeshName, Info.MeshName));
			if (!PartMesh)
			{
				continue; // hair pieces not imported yet
			}
			Comp = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
			Comp->SetStaticMesh(PartMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetGenerateOverlapEvents(false);
			Comp->SetCanEverAffectNavigation(false);
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->bReceivesDecals = false;
			Comp->SetupAttachment(Mesh, HeadBone);
			Comp->RegisterComponent();
			HairComponents[i] = Comp;

			if (!HairBase)
			{
				HairBase = LoadQuiet<UMaterialInterface>(HairMaterialPath);
			}
			UMaterialInterface* Base = HairBase ? HairBase : PartMesh->GetMaterial(0);
			UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
			HairMaterials[i] = MID;
			if (MID)
			{
				for (int32 Slot = 0; Slot < Comp->GetNumMaterials(); ++Slot)
				{
					Comp->SetMaterial(Slot, MID);
				}
			}
		}

		// Piece space (growth along +Z) -> mesh space -> head bone space.
		const DLHair::FPartFrame& Frame = DLHair::GetFrame(Part);
		const FVector Location = HeadRef.GetLocation() + HeadCenter + (Frame.Location - LayoutCenter) * Scale;
		const FQuat Rotation = Frame.Rotation.Quaternion() * Piece->GetRotationOffset().Quaternion();
		const float Uniform = (Scale.X + Scale.Y + Scale.Z) / 3.f;
		const FTransform MeshSpace(Rotation, Location, FVector(Uniform, Uniform, Uniform * Piece->GetLengthScale()));
		const FTransform Relative = MeshSpace.GetRelativeTransform(HeadRef);
		HairBaseTransforms[i] = Relative;
		Comp->SetRelativeTransform(Relative);
	}

	ApplyGrooms();
	ApplyColorsOnly();
}

UGroomComponent* UDLAppearanceComponent::SetGroom(UGroomComponent* Comp, const TCHAR* Name, bool bFemaleFit, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials, const FDLGroomLook& Look)
{
	UGroomAsset* Groom = Name ? LoadQuiet<UGroomAsset>(*DLCreator::GetGroomPath(Name, bFemaleFit, false)) : nullptr;
	if (!Groom || !HeadComponent)
	{
		if (Comp)
		{
			Comp->DestroyComponent();
		}
		Materials.Reset();
		return nullptr;
	}
	UGroomBindingAsset* Binding = LoadQuiet<UGroomBindingAsset>(*DLCreator::GetGroomPath(Name, bFemaleFit, true));
	if (!Comp)
	{
		Comp = NewObject<UGroomComponent>(GetOwner(), NAME_None, RF_Transient);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->bReceivesDecals = false;
		Comp->SetupAttachment(HeadComponent);
		Comp->RegisterComponent();
	}
	if (Comp->GetAttachParent() != HeadComponent)
	{
		Comp->AttachToComponent(HeadComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	if (Comp->GroomAsset != Groom || Comp->BindingAsset != Binding)
	{
		// The look goes in before the asset: the component then builds its strands once, with these values. Changing
		// the look right after SetGroomAsset, while the binding was still being prepared, made the component build its
		// strands a second time, and such a groom never drew: that is why some styles stayed invisible.
		// No strand physics either: the grooms are built with simulation off (DLCreatorGrooms), the hair is skinned to
		// the head and follows it exactly.
		Comp->GroomGroupsDesc.Reset();
		WriteGroomLook(Groom, Comp->GroomGroupsDesc, Look);
		Comp->SetGroomAsset(Groom, Binding);
		Materials.Reset();
	}
	else if (WriteGroomLook(Groom, Comp->GroomGroupsDesc, Look))
	{
		Comp->UpdateHairGroupsDescAndInvalidateRenderState();
	}
	// A dynamic copy of the MetaHuman hair shader on every slot (the component may still hold copies made for
	// another groom).
	const int32 NumSlots = Comp->GetNumMaterials();
	if (Materials.Num() != NumSlots)
	{
		Materials.Reset();
		UMaterialInterface* Base = LoadQuiet<UMaterialInterface>(StrandMaterialPath);
		for (int32 Slot = 0; Slot < NumSlots; ++Slot)
		{
			UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
			Materials.Add(MID);
			if (MID)
			{
				SetStrandSheen(MID);
				Comp->SetMaterial(Slot, MID);
			}
		}
	}
	Comp->SetCastShadow(HeadComponent->CastShadow);
	return Comp;
}

void UDLAppearanceComponent::ApplyHairLook()
{
	if (!IsVisualClient())
	{
		return;
	}
	// The strands of the existing hair groom (brows and beard looks do not follow the look cvars), then the sheen on
	// every strand material. Nothing is created or destroyed, so gear hiding stays as it is.
	float PartLengths[FDLAppearance::MaxHairParts];
	FDLGroomLook HairLook;
	MakeHairLook(HairLook, PartLengths);
	if (HairGroom && HairGroom->GroomAsset && WriteGroomLook(HairGroom->GroomAsset, HairGroom->GroomGroupsDesc, HairLook))
	{
		HairGroom->UpdateHairGroupsDescAndInvalidateRenderState();
	}
	ApplyMeshHairLook();
	for (const TArray<TObjectPtr<UMaterialInstanceDynamic>>* Materials : { &HairStrandMaterials, &BrowsStrandMaterials, &BeardStrandMaterials })
	{
		for (UMaterialInstanceDynamic* MID : *Materials)
		{
			SetStrandSheen(MID);
		}
	}
}

void UDLAppearanceComponent::MakeHairLook(FDLGroomLook& HairLook, float (&PartLengths)[FDLAppearance::MaxHairParts]) const
{
	const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
	for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
	{
		PartLengths[Part] = Appearance.GetHairPartLengthScale(Part);
	}
	// Porcelain look (dl.Look.HairVolume / dl.Look.HairFlyaways): fuller strands, thicker at the root and finer at the
	// tip, lighter self-shadowing; parts made of flyaways follow their own setting. The baked volume is in the grooms.
	const float Volume = LookValue(CVarDLLookHairVolume, 3.f);
	HairLook = FDLGroomLook();
	HairLook.LengthScales = PartLengths;
	HairLook.WidthScale = Appearance.GetHairThicknessScale() * (1.f + 0.08f * FMath::Min(Volume, 2.f));
	HairLook.HiddenParts = Appearance.HairPartsHidden;
	HairLook.RootScale = 1.f + 0.15f * FMath::Min(Volume, 2.f);
	HairLook.TipScale = 1.f / (1.f + 0.35f * FMath::Min(Volume, 2.f));
	HairLook.ShadowDensity = 1.f / (1.f + 0.25f * Volume);
	HairLook.FlyawayScale = LookValue(CVarDLLookHairFlyaways, 3.f);
	if (Styles.IsValidIndex(Appearance.HairStyle))
	{
		const TArray<const TCHAR*>& Parts = Styles[Appearance.HairStyle].Parts;
		for (int32 Part = 0; Part < FMath::Min(Parts.Num(), 8); ++Part)
		{
			if (Parts[Part] && FCString::Stricmp(Parts[Part], TEXT("Flyaways")) == 0)
			{
				HairLook.FlyawayParts |= (uint8)(1u << Part);
			}
		}
	}
}

void UDLAppearanceComponent::ApplyGrooms()
{
	const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
	// creator_mesh_hair: a mesh hair style has no groom (GroomName() is null for it).
	const DLCreator::FGroomStyle* StyleInfo = Styles.IsValidIndex(Appearance.HairStyle) ? &Styles[Appearance.HairStyle] : nullptr;
	const TCHAR* Style = StyleInfo ? StyleInfo->GroomName() : nullptr;
	float PartLengths[FDLAppearance::MaxHairParts];
	FDLGroomLook HairLook;
	MakeHairLook(HairLook, PartLengths);
	HairGroom = SetGroom(HairGroom, bHumanBody ? Style : nullptr, Appearance.bFemale, HairStrandMaterials, HairLook);
	ApplyMeshHair(bHumanBody && StyleInfo && StyleInfo->IsMeshHair() ? StyleInfo : nullptr);
	FDLGroomLook BrowsLook;
	BrowsLook.WidthScale = 1.3f;
	BrowsGroom = SetGroom(BrowsGroom, (bHumanBody && Appearance.bBrows) ? DLCreator::GetBrowsGroom().Name : nullptr, Appearance.bFemale, BrowsStrandMaterials, BrowsLook);
	// Beards are grown on the male face only.
	const TArray<DLCreator::FBeardStyle>& Beards = DLCreator::GetBeardStyles();
	const TCHAR* Beard = (bHumanBody && !Appearance.bFemale && Beards.IsValidIndex(Appearance.BeardStyle)) ? Beards[Appearance.BeardStyle].Name : nullptr;
	const float BeardLength = Appearance.GetBeardLengthScale();
	FDLGroomLook BeardLook;
	BeardLook.LengthScales = MakeArrayView(&BeardLength, 1);
	BeardGroom = SetGroom(BeardGroom, Beard, false, BeardStrandMaterials, BeardLook);
	if (BeardGroom)
	{
		// For the gear: a hood hides the hair but leaves the beard (UDLGearVisualComponent::ApplyHairMode).
		BeardGroom->ComponentTags.AddUnique(TEXT("DLFacialHair"));
	}
	ApplyAccessories();
}

// ---------- creator_mesh_hair (8 Dec) ----------
// Whitie's hair models as skinned meshes (DLCreatorBuild -MeshHair): SKM_DLH_<Name>_<Female|Male> on the body skeleton.
void UDLAppearanceComponent::ApplyMeshHair(const DLCreator::FGroomStyle* Style)
{
	USkeletalMeshComponent* Body = GetTargetMesh();
	USkeletalMesh* Asset = (Style && Style->Name && Body) ? LoadQuiet<USkeletalMesh>(*DLCreator::GetMeshHairPath(Style->Name, Appearance.bFemale)) : nullptr;
	if (!Asset)
	{
		if (MeshHair)
		{
			MeshHair->DestroyComponent();
			MeshHair = nullptr;
		}
		MeshHairMaterials.Reset();
		return;
	}
	if (!MeshHair)
	{
		MeshHair = NewObject<USkeletalMeshComponent>(GetOwner(), NAME_None, RF_Transient);
		MeshHair->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshHair->SetGenerateOverlapEvents(false);
		MeshHair->SetCanEverAffectNavigation(false);
		MeshHair->bReceivesDecals = false;
		MeshHair->ComponentTags.AddUnique(TEXT("DLMeshHair"));   // UDLGearVisualComponent::ApplyHairMode hides it under hoods and helmets
		MeshHair->SetupAttachment(Body);
		MeshHair->RegisterComponent();
	}
	if (MeshHair->GetAttachParent() != Body)
	{
		// v7 (Whitie 8 Dec, townsfolk with hair hanging below a bald head): the follower draws the leader's bones in
		// its OWN component space, so it must have exactly the body's world transform, scale included (height slider =
		// body scale). NotIncludingScale kept the old world scale on a re-attach.
		MeshHair->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetIncludingScale);
	}
	if (!MeshHair->GetRelativeTransform().Equals(FTransform::Identity, 1.e-4f) || MeshHair->IsUsingAbsoluteScale())
	{
		MeshHair->SetUsingAbsoluteScale(false);
		MeshHair->SetRelativeTransform(FTransform::Identity);
	}
	if (MeshHair->GetSkeletalMeshAsset() != Asset)
	{
		MeshHair->ClearMorphTargets();
		MeshHair->EmptyOverrideMaterials();
		MeshHair->SetSkeletalMeshAsset(Asset);
		MeshHairMaterials.Reset();
	}
	MeshHair->SetLeaderPoseComponent(Body);
	MeshHair->SetCastShadow(Body->CastShadow);
	MeshHair->SetVisibility(Body->IsVisible());
	// A dynamic copy of the style's own material (MI_DLH_<Name>: its textures) on every part slot: each part its colour.
	const int32 NumSlots = MeshHair->GetNumMaterials();
	if (MeshHairMaterials.Num() != NumSlots)
	{
		MeshHairMaterials.Reset();
		for (int32 Slot = 0; Slot < NumSlots; ++Slot)
		{
			UMaterialInterface* Base = Asset->GetMaterials().IsValidIndex(Slot) ? Asset->GetMaterials()[Slot].MaterialInterface.Get() : nullptr;
			UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
			MeshHairMaterials.Add(MID);
			if (MID)
			{
				MeshHair->SetMaterial(Slot, MID);
			}
		}
	}
	// The mesh carries copies of the body's and the head's morphs (sliders, face sculpt, jiggle): take their current
	// weights, so a style picked after the sliders were set fits the head at once.
	for (const TPair<FName, float>& Curve : Body->GetMorphTargetCurves())
	{
		MeshHair->SetMorphTarget(Curve.Key, Curve.Value);
	}
	if (HeadComponent)
	{
		for (const TPair<FName, float>& Curve : HeadComponent->GetMorphTargetCurves())
		{
			MeshHair->SetMorphTarget(Curve.Key, Curve.Value);
		}
	}
	ApplyMeshHairLook();
}

void UDLAppearanceComponent::SetMeshHairSway(const FVector& WorldOffsetCm, float IdleCm)
{
	static const FName SwayParam(TEXT("SwayOffset")), IdleParam(TEXT("SwayIdle"));
	for (UMaterialInstanceDynamic* MID : MeshHairMaterials)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(SwayParam, FLinearColor((float)WorldOffsetCm.X, (float)WorldOffsetCm.Y, (float)WorldOffsetCm.Z, 0.f));
			MID->SetScalarParameterValue(IdleParam, IdleCm);
		}
	}
}

void UDLAppearanceComponent::ApplyMeshHairLook()
{
	const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
	USkeletalMesh* Asset = MeshHair ? MeshHair->GetSkeletalMeshAsset() : nullptr;
	if (!Asset || !Styles.IsValidIndex(Appearance.HairStyle) || !Styles[Appearance.HairStyle].IsMeshHair())
	{
		return;
	}
	const DLCreator::FGroomStyle& Style = Styles[Appearance.HairStyle];
	// Volume: the thickness slider (0.6x .. 1.8x) swells or slims the hair along its normals.
	MeshHair->SetMorphTarget(TEXT("DLH_Volume"), FMath::Clamp((Appearance.GetHairThicknessScale() - 1.f) / 0.8f, -0.6f, 1.f));
	// Every part of the style: its length (morph, 0 = as made, 1 = cut to ~3 cm), colour and whether it is drawn.
	// The style's parts are matched to the mesh's slots by name: a sex whose fit has no such part just ignores it.
	const FSkeletalMeshRenderData* Render = Asset->GetResourceForRendering();
	for (int32 Part = 0; Part < FMath::Min(Style.Parts.Num(), (int32)FDLAppearance::MaxHairParts); ++Part)
	{
		const TCHAR* Label = Style.Parts[Part];
		if (!Label)
		{
			continue;
		}
		const float Cut = FMath::Clamp((1.f - Appearance.GetHairPartLengthScale(Part)) / 0.9f, 0.f, 1.f);
		MeshHair->SetMorphTarget(DLCreator::GetMeshHairLengthMorph(Label), Cut);
		const int32 Slot = MeshHair->GetMaterialIndex(FName(Label));
		if (Slot == INDEX_NONE)
		{
			continue;
		}
		if (UMaterialInstanceDynamic* MID = MeshHairMaterials.IsValidIndex(Slot) ? MeshHairMaterials[Slot].Get() : nullptr)
		{
			MID->SetVectorParameterValue(HairColorParam, FLinearColor::FromSRGBColor(Appearance.GetHairPartColor(Part)));
		}
		const bool bShow = (Appearance.HairPartsHidden & (1u << Part)) == 0;
		if (Render)
		{
			for (int32 LOD = 0; LOD < Render->LODRenderData.Num(); ++LOD)
			{
				const TArray<FSkelMeshRenderSection>& Sections = Render->LODRenderData[LOD].RenderSections;
				for (int32 Section = 0; Section < Sections.Num(); ++Section)
				{
					if (Sections[Section].MaterialIndex == Slot)
					{
						MeshHair->ShowMaterialSection(Slot, Section, bShow, LOD);
					}
				}
			}
		}
	}
}

void UDLAppearanceComponent::SetGearAccessories(uint8 Bits)
{
	if (Bits != GearAccessories)
	{
		GearAccessories = Bits;
		ApplyAccessories();
	}
}

void UDLAppearanceComponent::DestroyAccessories()
{
	for (UStaticMeshComponent* Comp : AccessoryComponents)
	{
		if (Comp)
		{
			Comp->DestroyComponent();
		}
	}
	AccessoryComponents.Reset();
	AccessoryPieces.Reset();
}

void UDLAppearanceComponent::ApplyAccessories()
{
	DestroyAccessories();
	if (!bHumanBody || !HeadComponent || !IsVisualClient())
	{
		return;
	}
	const TArray<DLCreator::FAccessory>& Table = DLCreator::GetAccessories();
	for (int32 i = 0; i < Table.Num(); ++i)
	{
		if (((Appearance.Accessories | GearAccessories) & (1u << i)) == 0)
		{
			continue;
		}
		for (const TCHAR* Piece : Table[i].Pieces)
		{
			UStaticMesh* StaticMesh = LoadObject<UStaticMesh>(nullptr, *DLCreator::GetAccessoryMeshPath(Piece), nullptr, LOAD_NoWarn | LOAD_Quiet);
			const FName Socket(FString(TEXT("DL_")) + Piece);
			if (!StaticMesh || !HeadComponent->DoesSocketExist(Socket))
			{
				continue;
			}
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
			Comp->SetStaticMesh(StaticMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(HeadComponent->CastShadow);
			Comp->SetupAttachment(HeadComponent, Socket);
			Comp->RegisterComponent();
			AccessoryComponents.Add(Comp);
			AccessoryPieces.Add(FName(Piece));
		}
	}
	UpdateAccessoryFit();
}

namespace
{
	struct FAccessorySliderFit
	{
		bool bFemale;
		const TCHAR* Piece;
		const TCHAR* Slider;
		float Pos[5];
		float Neg[5];
	};
	const FAccessorySliderFit GAccessorySliderFit[] =
	{
#include "CharacterCreator/DLAccessoryFit.inl"
		{ false, nullptr, nullptr, {}, {} }
	};

	// How far each hairstyle stands off the scalp (cm), for bands and pieces resting on the hair. The fitted places
	// (Tools/blender/fit_accessories.py) leave 1.2 cm. Estimates from the look of each groom.
	float HairThickness(uint8 Style)
	{
		// bald, braided ponytail, shaggy, bob with fringe, long curls, then the grown styles: buzz, crop, slicked, long,
		// waves, mohawk, undercut, tight curls, high ponytail, twin tails, top knot
		static const float Table[] = { 0.f, 0.6f, 2.0f, 1.6f, 2.8f, 0.3f, 0.8f, 0.8f, 1.0f, 1.2f, 0.4f, 0.6f, 3.0f, 0.5f, 0.5f, 0.5f };
		return Style < UE_ARRAY_COUNT(Table) ? Table[Style] : 1.2f;
	}
}

void UDLAppearanceComponent::UpdateAccessoryFit()
{
	if (!HeadComponent || AccessoryComponents.Num() == 0)
	{
		return;
	}
	const USkeletalMesh* HeadMesh = HeadComponent->GetSkeletalMeshAsset();
	if (!HeadMesh)
	{
		return;
	}
	const TArray<DLCreator::FFaceSliderInfo>& Faces = DLCreator::GetFaceSliders();
	const float Hair = HairThickness(Appearance.HairStyle) - 1.2f;
	for (int32 c = 0; c < AccessoryComponents.Num(); ++c)
	{
		UStaticMeshComponent* Comp = AccessoryComponents[c];
		const FName Piece = AccessoryPieces.IsValidIndex(c) ? AccessoryPieces[c] : NAME_None;
		const USkeletalMeshSocket* Socket = HeadMesh->FindSocket(FName(TEXT("DL_") + Piece.ToString()));
		if (!Comp || !Socket)
		{
			continue;
		}
		// Change in head mesh space (cm) and of the band's width / depth.
		FVector Move = FVector::ZeroVector;
		float Width = 0.f, Depth = 0.f;
		const FString PieceName = Piece.ToString();
		for (const FAccessorySliderFit& Row : GAccessorySliderFit)
		{
			if (!Row.Piece || Row.bFemale != Appearance.bFemale || PieceName != Row.Piece)
			{
				continue;
			}
			for (const DLCreator::FFaceSliderInfo& Info : Faces)
			{
				if (Info.Name && FCString::Strcmp(Info.Name, Row.Slider) == 0)
				{
					const float V = EffectiveFace(Appearance, Info.Slider);
					const float* D = V >= 0.f ? Row.Pos : Row.Neg;
					const float A = FMath::Abs(V);
					Move += FVector(D[0], D[1], D[2]) * A;
					Width += D[3] * A;
					Depth += D[4] * A;
					break;
				}
			}
		}
		// Hair: bands and the crown sit on it, the pin lies on it.
		if (PieceName == TEXT("Circlet") || PieceName == TEXT("BoneCrown"))
		{
			Width += 2.f * Hair / 15.f;
			Depth += 2.f * Hair / 19.f;
			Move.Z += PieceName == TEXT("BoneCrown") ? 0.5f * Hair : 0.f;
		}
		else if (PieceName == TEXT("HairPin"))
		{
			Move += FVector(-0.57f, -0.82f, 0.f) * Hair; // its outward direction behind the right ear
		}

		// Socket in component space (reference pose), then the same socket moved and resized, relative to the socket.
		const FReferenceSkeleton& Ref = HeadMesh->GetRefSkeleton();
		const int32 Bone = Ref.FindBoneIndex(Socket->BoneName);
		if (Bone == INDEX_NONE)
		{
			continue;
		}
		const FTransform SocketCS = Socket->GetSocketLocalTransform() * FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Bone);
		FTransform Wanted = SocketCS;
		Wanted.AddToTranslation(Move);
		Wanted.SetScale3D(SocketCS.GetScale3D() * FVector(1.f + Width, 1.f + Depth, 1.f));
		Comp->SetRelativeTransform(Wanted.GetRelativeTransform(SocketCS));
	}
}

void UDLAppearanceComponent::ApplyHairStrandColor()
{
	// Hair: a slot takes the colour of the part that is drawn with it; a slot that several parts share takes the hair
	// colour.
	if (HairGroom && HairGroom->GroomAsset)
	{
		const TArray<FHairGroupsRendering>& Rendering = HairGroom->GroomAsset->GetHairGroupsRendering();
		for (int32 Slot = 0; Slot < HairStrandMaterials.Num(); ++Slot)
		{
			int32 Part = INDEX_NONE, Users = 0;
			for (int32 Group = 0; Group < Rendering.Num(); ++Group)
			{
				if (FMath::Max(HairGroom->GetMaterialIndex(Rendering[Group].MaterialSlotName), 0) == Slot)
				{
					Part = Group;
					++Users;
				}
			}
			SetStrandColor(HairStrandMaterials[Slot], Users == 1 ? Appearance.GetHairPartColor(Part) : Appearance.HairColor);
			SetStrandSheen(HairStrandMaterials[Slot]);
		}
	}
	for (UMaterialInstanceDynamic* MID : BrowsStrandMaterials)
	{
		const FColor Brow = Appearance.GetBrowColor();
		const float Shade = (Appearance.FacialOwnColor & FDLAppearance::BrowOwnColorBit) ? 1.f : 0.6f; // a picked colour stays as picked
		SetStrandColor(MID, FColor((uint8)(Brow.R * Shade), (uint8)(Brow.G * Shade), (uint8)(Brow.B * Shade)));
		SetStrandSheen(MID);
	}
	for (UMaterialInstanceDynamic* MID : BeardStrandMaterials)
	{
		SetStrandColor(MID, Appearance.GetBeardColor());
		SetStrandSheen(MID);
	}
	ApplyMeshHairLook();   // creator_mesh_hair: part colours of the mesh hair
}


// ===================== Jiggle =====================

void UDLAppearanceComponent::SetupSpring(FJiggleSpring& Spring, FName Bone, const FVector& MeshSpaceOffset, float Stiffness, float DampingRatio)
{
	Spring = FJiggleSpring();
	Spring.Bone = Bone;
	Spring.Stiffness = Stiffness;
	Spring.DampingRatio = DampingRatio;

	// The anchor is given in mesh space next to the bone; store it in the bone's own space so it follows the animation.
	const USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (Mesh && Mesh->GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& RefSkeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 Index = RefSkeleton.FindBoneIndex(Bone);
		if (Index != INDEX_NONE)
		{
			const FTransform BoneRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, Index);
			Spring.LocalAnchor = BoneRef.InverseTransformPosition(BoneRef.GetLocation() + MeshSpaceOffset);
		}
		else
		{
			Spring.Bone = NAME_None;
		}
	}
}

void UDLAppearanceComponent::ResetJiggle()
{
	// Anchors sit a little out from the bone so that turning the body swings them too.
	if (CVarDLJiggleCalm.GetValueOnGameThread() != 0)
	{
		// Calm: higher stiffness (shorter, quicker motion) and damping near 0.5 (settles in about one swing).
		SetupSpring(ChestSpring, TEXT("spine_05"), FVector(0.f, 12.f, -4.f), 300.f, 0.45f);
		SetupSpring(ButtSpring,  TEXT("pelvis"),   FVector(0.f, -11.f, -6.f), 450.f, 0.55f);
		SetupSpring(BulgeSpring, TEXT("pelvis"),   FVector(0.f, 9.f, -9.f), 500.f, 0.6f);
	}
	else
	{
		SetupSpring(ChestSpring, TEXT("spine_05"), FVector(0.f, 12.f, -4.f), 190.f, 0.17f);
		SetupSpring(ButtSpring,  TEXT("pelvis"),   FVector(0.f, -11.f, -6.f), 260.f, 0.24f);
		SetupSpring(BulgeSpring, TEXT("pelvis"),   FVector(0.f, 9.f, -9.f), 230.f, 0.20f);
	}
	SetupSpring(HairSpring,  HeadBone,         FVector(0.f, -6.f, 4.f), 70.f, 0.35f);
}

void UDLAppearanceComponent::StepSpring(FJiggleSpring& Spring, float DeltaTime, float StiffnessScale)
{
	const USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (Spring.Bone.IsNone() || !Mesh)
	{
		Spring.Offset = FVector::ZeroVector;
		return;
	}
	const FTransform BoneWorld = Mesh->GetSocketTransform(Spring.Bone, RTS_World);
	const FVector Anchor = BoneWorld.TransformPosition(Spring.LocalAnchor);

	// First frame, or a teleport / respawn: start at rest.
	if (!Spring.bInitialized || FVector::DistSquared(Anchor, Spring.Position) > FMath::Square(80.f))
	{
		Spring.Position = Anchor;
		Spring.Velocity = FVector::ZeroVector;
		Spring.bInitialized = true;
	}

	const float K = Spring.Stiffness * StiffnessScale;
	const float C = 2.f * Spring.DampingRatio * FMath::Sqrt(K);
	// Fixed small steps keep the spring stable at low frame rates.
	float Remaining = FMath::Min(DeltaTime, 0.1f);
	while (Remaining > KINDA_SMALL_NUMBER)
	{
		const float Step = FMath::Min(Remaining, 1.f / 120.f);
		const FVector Accel = (Anchor - Spring.Position) * K - Spring.Velocity * C;
		Spring.Velocity += Accel * Step;
		Spring.Position += Spring.Velocity * Step;
		Remaining -= Step;
	}

	// Result in mesh space, without the height scale.
	const FTransform& MeshWorld = Mesh->GetComponentTransform();
	const float Scale = FMath::Max(MeshWorld.GetScale3D().Z, 0.01f);
	Spring.Offset = MeshWorld.InverseTransformVectorNoScale(Spring.Position - Anchor) / Scale;
}

void UDLAppearanceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickJiggle(DeltaTime);
}

void UDLAppearanceComponent::TickJiggle(float DeltaTime)
{
	USkeletalMeshComponent* Mesh = GetTargetMesh();
	if (!Mesh)
	{
		return;
	}

	// Range check a few times a second, not every frame.
	JiggleSleepCheck -= DeltaTime;
	if (JiggleSleepCheck <= 0.f)
	{
		JiggleSleepCheck = 0.25f;
		bJiggleInRange = false;
		const float MaxDistSq = FMath::Square(CVarDLJiggleDistance.GetValueOnGameThread());
		const FVector Here = Mesh->GetComponentLocation();
		const UWorld* World = GetWorld();
		if (World && World->ViewLocationsRenderedLastFrame.Num() > 0)
		{
			for (const FVector& View : World->ViewLocationsRenderedLastFrame)
			{
				if (FVector::DistSquared(View, Here) < MaxDistSq)
				{
					bJiggleInRange = true;
					break;
				}
			}
		}
		else
		{
			bJiggleInRange = true;
		}
	}

	// The creator no longer shows a jiggle slider: heroes all use one fixed strength (the old default, 1.25x).
	// The saved value is only read as an off switch: -1 (townsfolk, or an old hero saved at the very minimum) stays off.
	const float Strength = Appearance.GetSlider(EDLBodySlider::Jiggle) <= -0.99f ? 0.f : CVarDLJiggleStrength.GetValueOnGameThread();
	const bool bActive = bCreatorBody && Strength > 0.01f && bJiggleInRange
		&& CVarDLJiggle.GetValueOnGameThread() != 0 && Mesh->WasRecentlyRendered(0.3f);

	if (!bActive)
	{
		if (!bJiggleZeroed)
		{
			for (const FName& Morph : { JChestUp, JChestSide, JChestFwd, JButtUp, JButtSide, JBulgeUp, JBulgeSide })
			{
				SetSignedMorph(Mesh, Morph, 0.f);
				if (HeadComponent)
				{
					SetSignedMorph(HeadComponent, Morph, 0.f);
				}
				if (MeshHair)
				{
					SetSignedMorph(MeshHair, Morph, 0.f);
				}
			}
			for (int32 i = 0; i < HairComponents.Num(); ++i)
			{
				if (HairComponents[i] && HairBaseTransforms.IsValidIndex(i))
				{
					HairComponents[i]->SetRelativeTransform(HairBaseTransforms[i]);
				}
			}
			ChestSpring.bInitialized = ButtSpring.bInitialized = BulgeSpring.bInitialized = HairSpring.bInitialized = false;
			SetMeshHairSway(FVector::ZeroVector, 0.f);
			bJiggleZeroed = true;
		}
		return;
	}
	bJiggleZeroed = false;

	// Bigger = heavier: slower and with more travel.
	const float Chest01 = Appearance.GetSlider01(EDLBodySlider::Chest);
	const float Butt01 = Appearance.GetSlider01(EDLBodySlider::Butt);
	const float Bulge01 = Appearance.GetSlider01(EDLBodySlider::Bulge);

	StepSpring(ChestSpring, DeltaTime, 1.f / (1.f + 0.7f * Chest01));
	StepSpring(ButtSpring, DeltaTime, 1.f / (1.f + 0.5f * Butt01));
	StepSpring(BulgeSpring, DeltaTime, 1.f / (1.f + 0.5f * Bulge01));
	StepSpring(HairSpring, DeltaTime, 1.f);

	const bool bCalm = CVarDLJiggleCalm.GetValueOnGameThread() != 0;
	const float MaxWeight = bCalm ? MaxJiggleWeightCalm : MaxJiggleWeight;
	auto Weight = [MaxWeight](float OffsetCm, float Gain)
	{
		return FMath::Clamp(OffsetCm * Gain / JiggleMorphCm, -MaxWeight, MaxWeight);
	};

	// Calm gains: bigger sizes still move a little more, but far less than before (old: chest 0.35+1.0x, butt
	// 0.35+0.9x, belly 0.25+1.0x).
	const float ChestGain = Strength * FMath::Max(CVarDLJiggleChest.GetValueOnGameThread(), 0.f) * (bCalm ? 0.25f + 0.5f * Chest01 : 0.35f + 1.0f * Chest01);
	// creator_mesh_hair: long mesh hair lying on the chest bounces with it (it carries copies of the chest morphs).
	for (USkeletalMeshComponent* Target : { static_cast<USkeletalMeshComponent*>(Mesh), HeadComponent.Get(), MeshHair.Get() })
	{
		if (Target)
		{
			SetSignedMorph(Target, JChestUp, Weight(ChestSpring.Offset.Z, ChestGain));
			SetSignedMorph(Target, JChestSide, Weight(ChestSpring.Offset.X, ChestGain));
			SetSignedMorph(Target, JChestFwd, Weight(ChestSpring.Offset.Y, ChestGain * 0.6f));
		}
	}

	const float ButtGain = Strength * FMath::Max(CVarDLJiggleButt.GetValueOnGameThread(), 0.f) * (bCalm ? 0.15f + 0.35f * Butt01 : 0.35f + 0.9f * Butt01);
	SetSignedMorph(Mesh, JButtUp, Weight(ButtSpring.Offset.Z, ButtGain));
	SetSignedMorph(Mesh, JButtSide, Weight(ButtSpring.Offset.X, ButtGain));

	const float BulgeGain = Strength * FMath::Max(CVarDLJiggleBelly.GetValueOnGameThread(), 0.f) * (bCalm ? 0.08f + 0.25f * Bulge01 : 0.25f + 1.0f * Bulge01);
	SetSignedMorph(Mesh, JBulgeUp, Weight(BulgeSpring.Offset.Z, BulgeGain));
	SetSignedMorph(Mesh, JBulgeSide, Weight(BulgeSpring.Offset.X, BulgeGain));

	// creator_mesh_hair v7: mesh hair trails the head spring (mesh space -> world), capped at 14 cm at the tips.
	{
		const float Sway = FMath::Clamp(CVarDLMeshHairSway.GetValueOnGameThread(), 0.f, 2.f);
		const FVector World = Mesh->GetComponentTransform().TransformVectorNoScale(HairSpring.Offset) * (2.2f * Sway * FMath::Clamp(Strength, 0.4f, 1.5f));
		SetMeshHairSway(World.GetClampedToMaxSize(14.f * FMath::Max(Sway, 0.01f)), 0.7f * Sway);
	}

	// Long hair pieces lag behind the head: tilt them against the spring offset.
	if (HairComponents.Num() > 0 && !HairSpring.Offset.IsNearlyZero(0.01f))
	{
		const FReferenceSkeleton& RefSkeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 HeadIndex = RefSkeleton.FindBoneIndex(HeadBone);
		const FQuat HeadRefRotation = HeadIndex != INDEX_NONE
			? FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, HeadIndex).GetRotation()
			: FQuat::Identity;
		for (int32 i = 0; i < HairComponents.Num(); ++i)
		{
			UStaticMeshComponent* Comp = HairComponents[i];
			if (!Comp || !HairBaseTransforms.IsValidIndex(i) || !DLCreator::GetHairPart((EDLHairPart)i).bSways)
			{
				continue;
			}
			const DLHair::FPartFrame& Frame = DLHair::GetFrame((EDLHairPart)i);
			const float Length = FMath::Max(Frame.Length * HairBaseTransforms[i].GetScale3D().Z, 5.f);
			// Swing = rotation that moves the tip by the spring offset (mesh space), expressed in head bone space.
			const FVector GrowthMesh = (HeadRefRotation * HairBaseTransforms[i].GetRotation()).GetAxisZ();
			const FVector Tip = GrowthMesh * Length + HairSpring.Offset * FMath::Clamp(Strength, 0.4f, 1.5f);
			const FQuat SwingMesh = FQuat::FindBetweenVectors(GrowthMesh, Tip);
			const FQuat SwingHead = HeadRefRotation.Inverse() * SwingMesh * HeadRefRotation;
			FTransform Swung = HairBaseTransforms[i];
			Swung.SetRotation(SwingHead * Swung.GetRotation());
			Comp->SetRelativeTransform(Swung);
		}
	}
}
