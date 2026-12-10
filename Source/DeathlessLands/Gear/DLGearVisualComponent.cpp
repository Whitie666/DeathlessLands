#include "Gear/DLGearVisualComponent.h"
#include "Gear/DLGearVisualSettings.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Actor.h"
#include "GroomAsset.h"
#include "GroomComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLGear, Log, All);

namespace
{
	// Material parameters every gear material understands (M_DL_Gear and its instances). Other materials ignore them.
	const FName GearP_Primary(TEXT("GearPrimary")), GearP_Secondary(TEXT("GearSecondary")), GearP_Metal(TEXT("GearMetal"));
	const FName GearP_Emissive(TEXT("GearEmissive")), GearP_Glow(TEXT("GearGlow")), GearP_Wear(TEXT("GearWear"));

	// Rarity colours (Whitie, 4 Dec 2026): Common white, Magic blue, Rare green, Epic purple, Heroic yellow, Legendary orange-red.
	const TCHAR* GearRarityHex[] = { TEXT("EDEDED"), TEXT("3F8CFF"), TEXT("4FD34A"), TEXT("B24DFF"), TEXT("FFD23F"), TEXT("FF6A1F") };

	const TCHAR* GearJiggleMorphs[] = { TEXT("DLJ_Chest_Up"), TEXT("DLJ_Chest_Side"), TEXT("DLJ_Chest_Fwd"), TEXT("DLJ_Butt_Up"), TEXT("DLJ_Butt_Side"), TEXT("DLJ_Bulge_Up"), TEXT("DLJ_Bulge_Side") };

	struct FGearBodyRegionParam { EDLBodyRegion Region; FName Param; };
	const FGearBodyRegionParam GearRegionParams[] =
	{
		{ EDLBodyRegion::Scalp, TEXT("DLHide_Scalp") }, { EDLBodyRegion::Torso, TEXT("DLHide_Torso") },
		{ EDLBodyRegion::UpperArms, TEXT("DLHide_UpperArms") }, { EDLBodyRegion::Forearms, TEXT("DLHide_Forearms") },
		{ EDLBodyRegion::Hands, TEXT("DLHide_Hands") }, { EDLBodyRegion::Hips, TEXT("DLHide_Hips") },
		{ EDLBodyRegion::Thighs, TEXT("DLHide_Thighs") }, { EDLBodyRegion::Shins, TEXT("DLHide_Shins") },
		{ EDLBodyRegion::Feet, TEXT("DLHide_Feet") },
	};

	// Asset paths that failed to load once: not asked for again this run (game thread only). A model imported while the
	// editor runs is picked up after an editor restart.
	TSet<FSoftObjectPath> GMissingGearAssets;

	// Same result on every machine and every run (FName hashes are not).
	uint32 GearMix(uint32 Seed, uint32 Salt)
	{
		uint32 H = Seed ^ (Salt * 0x9E3779B9u);
		H ^= H >> 16; H *= 0x85EBCA6Bu; H ^= H >> 13; H *= 0xC2B2AE35u; H ^= H >> 16;
		return H;
	}

	uint32 GearStableHash(const FName& Name)
	{
		return FCrc::StrCrc32(*Name.ToString().ToLower());
	}

	float GearUnit01(uint32 Hash) { return (Hash & 0xFFFFFF) / float(0x1000000); }

	FLinearColor GearHexColor(const FString& Hex)
	{
		return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
	}

	// Every body morph the pieces follow: slider morphs and their "_Neg" twins, in a fixed order.
	const TArray<FName>& GearSliderMorphNames()
	{
		static TArray<FName> Names;
		if (Names.Num() == 0)
		{
			for (const DLCreator::FSliderInfo& Info : DLCreator::GetSliders())
			{
				if (Info.Morph)
				{
					Names.Add(FName(Info.Morph));
					Names.Add(FName(*(FString(Info.Morph) + TEXT("_Neg"))));
				}
			}
		}
		return Names;
	}

	const TArray<FName>& GearJiggleMorphNames()
	{
		static TArray<FName> Names;
		if (Names.Num() == 0)
		{
			for (const TCHAR* M : GearJiggleMorphs)
			{
				Names.Add(FName(M));
				Names.Add(FName(*(FString(M) + TEXT("_Neg"))));
			}
		}
		return Names;
	}

	template <typename RowType, typename Pred>
	const RowType* GearWeightedPick(const UDataTable* Table, uint32 Hash, FName& OutName, Pred Accept)
	{
		if (!Table || !Table->GetRowStruct() || !Table->GetRowStruct()->IsChildOf(RowType::StaticStruct()))
		{
			return nullptr;   // missing table, or imported with the wrong row struct
		}
		TArray<TPair<FName, const RowType*>> Rows;
		float Total = 0.f;
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const RowType* Row = reinterpret_cast<const RowType*>(Pair.Value);
			if (Row && Row->Weight > 0.f && Accept(*Row))
			{
				Rows.Emplace(Pair.Key, Row);
				Total += Row->Weight;
			}
		}
		if (Rows.Num() == 0)
		{
			return nullptr;
		}
		// Row map order is not promised to be the same everywhere; names are.
		Rows.Sort([](const TPair<FName, const RowType*>& A, const TPair<FName, const RowType*>& B) { return A.Key.LexicalLess(B.Key); });
		float Roll = GearUnit01(Hash) * Total;
		for (const TPair<FName, const RowType*>& Pair : Rows)
		{
			Roll -= Pair.Value->Weight;
			if (Roll < 0.f)
			{
				OutName = Pair.Key;
				return Pair.Value;
			}
		}
		OutName = Rows.Last().Key;
		return Rows.Last().Value;
	}
}

// ===================== Types =====================

bool FDLGearPieceDesc::ParseBaseId(FName BaseId, EDLGearSlot& OutSlot, EDLArmorClass& OutClass)
{
	// "Base_<Slot>_<Class>"
	TArray<FString> Parts;
	BaseId.ToString().ParseIntoArray(Parts, TEXT("_"));
	if (Parts.Num() != 3 || Parts[0] != TEXT("Base"))
	{
		return false;
	}
	static const TCHAR* SlotNames[] = { TEXT("Helmet"), TEXT("Shoulders"), TEXT("Chest"), TEXT("Hands"), TEXT("Legs"), TEXT("Boots"), TEXT("Coat"), TEXT("Underwear") };
	static const TCHAR* ClassNames[] = { TEXT("Cloth"), TEXT("Leather"), TEXT("Mail"), TEXT("Plate") };
	int32 SlotIndex = INDEX_NONE, ClassIndex = INDEX_NONE;
	for (int32 i = 0; i < UE_ARRAY_COUNT(SlotNames); ++i) { if (Parts[1] == SlotNames[i]) { SlotIndex = i; } }
	for (int32 i = 0; i < UE_ARRAY_COUNT(ClassNames); ++i) { if (Parts[2] == ClassNames[i]) { ClassIndex = i; } }
	if (SlotIndex == INDEX_NONE || ClassIndex == INDEX_NONE)
	{
		return false;
	}
	OutSlot = (EDLGearSlot)SlotIndex;
	OutClass = (EDLArmorClass)ClassIndex;
	return true;
}

// ===================== Look resolution =====================

bool UDLGearVisualComponent::ResolveLook(const FDLGearPieceDesc& Piece, FDLGearResolvedLook& OutLook)
{
	OutLook = FDLGearResolvedLook();
	const UDLGearVisualSettings* S = UDLGearVisualSettings::Get();
	const UDataTable* Looks = S->Looks.LoadSynchronous();
	const UDataTable* Palettes = S->Palettes.LoadSynchronous();
	if (!Looks)
	{
		return false;
	}

	// Pieces of one armor set share a style and colours so the set reads as a set; loose items go by their own seed.
	const bool bSet = !Piece.SetId.IsNone();
	const uint32 StyleSeed = bSet ? GearStableHash(Piece.SetId) : (uint32)Piece.LookSeed;
	const uint32 SlotSalt = (uint32)Piece.Slot + 1;

	// Rows the gear build made a model for (Ready or NeedsReview). Rows still waiting for a model (NeedsMesh,
	// NeedsImport, BuildAtPC, NeedsFit, Failed) point at assets that do not exist and would show nothing, so they are
	// only used when a slot and class has no built row at all. The table is the same on server and clients, so the
	// pick stays the same everywhere.
	auto Built = [](const FDLGearLookRow& R)
	{
		return R.Status == FName(TEXT("Ready")) || R.Status == FName(TEXT("NeedsReview"));
	};
	FName LookName;
	const FDLGearLookRow* Row = nullptr;
	if (bSet)
	{
		// Models made for this set, if any exist.
		Row = GearWeightedPick<FDLGearLookRow>(Looks, GearMix(StyleSeed, 11), LookName, [&](const FDLGearLookRow& R)
		{
			return R.Slot == Piece.Slot && R.ArmorClass == Piece.ArmorClass && R.SetId == Piece.SetId && Built(R);
		});
	}
	if (!Row)
	{
		// General pool. The style is picked without the slot in the hash, so a set's seven pieces land on the same style.
		Row = GearWeightedPick<FDLGearLookRow>(Looks, GearMix(StyleSeed, bSet ? 11 : 11 + SlotSalt), LookName, [&](const FDLGearLookRow& R)
		{
			return R.Slot == Piece.Slot && R.ArmorClass == Piece.ArmorClass && R.SetId.IsNone()
				&& Piece.Rarity >= R.MinRarity && Piece.Rarity <= R.MaxRarity && Built(R);
		});
	}
	if (!Row)
	{
		// Nothing for this rarity yet: any model of the right slot and class beats an invisible item.
		Row = GearWeightedPick<FDLGearLookRow>(Looks, GearMix(StyleSeed, 11), LookName, [&](const FDLGearLookRow& R)
		{
			return R.Slot == Piece.Slot && R.ArmorClass == Piece.ArmorClass && R.SetId.IsNone() && Built(R);
		});
	}
	if (!Row)
	{
		// No built model at all for this slot and class (gear build not run yet): the old pick, by table data only.
		Row = GearWeightedPick<FDLGearLookRow>(Looks, GearMix(StyleSeed, 11 + SlotSalt), LookName, [&](const FDLGearLookRow& R)
		{
			return R.Slot == Piece.Slot && R.ArmorClass == Piece.ArmorClass
				&& (R.SetId.IsNone() ? Piece.Rarity >= R.MinRarity && Piece.Rarity <= R.MaxRarity : R.SetId == Piece.SetId);
		});
	}
	if (!Row)
	{
		return false;
	}
	OutLook.LookRow = LookName;

	FName PaletteName;
	const FDLGearPaletteRow* Palette = GearWeightedPick<FDLGearPaletteRow>(Palettes, GearMix(StyleSeed, 23), PaletteName, [&](const FDLGearPaletteRow& R)
	{
		return R.PaletteGroup == Row->PaletteGroup && Piece.Rarity >= R.MinRarity;
	});
	if (Palette)
	{
		OutLook.PaletteRow = PaletteName;
		OutLook.Primary = GearHexColor(Palette->Primary);
		OutLook.Secondary = GearHexColor(Palette->Secondary);
		OutLook.Metal = GearHexColor(Palette->Metal);
	}
	// A small per-item shift so two items with the same palette are still told apart.
	const float Shade = 0.88f + 0.24f * GearUnit01(GearMix((uint32)Piece.LookSeed, 37));
	OutLook.Primary = (OutLook.Primary * Shade).GetClamped();
	OutLook.Primary.A = OutLook.Secondary.A = OutLook.Metal.A = 1.f;

	const int32 RarityIndex = FMath::Clamp((int32)Piece.Rarity, 0, 5);
	OutLook.Emissive = GearHexColor(GearRarityHex[RarityIndex]);
	const float BaseGlow = S->RarityGlow.IsValidIndex(RarityIndex) ? S->RarityGlow[RarityIndex] : 0.f;
	OutLook.Glow = FMath::Clamp(BaseGlow + S->GlowPerEnchantLevel * FMath::Max(Piece.EnchantLevel, 0), 0.f, S->MaxGlow);
	// Common gear is battered, legendary gear is pristine.
	OutLook.Wear = FMath::Clamp(0.75f - 0.15f * RarityIndex + 0.2f * (GearUnit01(GearMix((uint32)Piece.LookSeed, 41)) - 0.5f), 0.f, 1.f);
	return true;
}

// ===================== Component =====================

UDLGearVisualComponent::UDLGearVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// After animation and after the appearance component has set this frame's body morphs.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UDLGearVisualComponent::EnsureTables()
{
	const UDLGearVisualSettings* S = UDLGearVisualSettings::Get();
	if (!LooksTable) { LooksTable = S->Looks.LoadSynchronous(); }
	if (!PalettesTable) { PalettesTable = S->Palettes.LoadSynchronous(); }
}

bool UDLGearVisualComponent::IsVisual() const
{
	return GetNetMode() != NM_DedicatedServer;
}

void UDLGearVisualComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UDLAppearanceComponent* Appearance = GetOwner()->FindComponentByClass<UDLAppearanceComponent>())
	{
		AddTickPrerequisiteComponent(Appearance);
	}
	SetComponentTickEnabled(IsVisual());
}

void UDLGearVisualComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (FSlotVisual& V : Slots)
	{
		DestroySlot(V);
	}
	Super::EndPlay(EndPlayReason);
}

void UDLGearVisualComponent::SetBodyMesh(USkeletalMeshComponent* Body)
{
	BodyOverride = Body;
}

USkeletalMeshComponent* UDLGearVisualComponent::GetBody() const
{
	if (BodyOverride)
	{
		return BodyOverride;
	}
	if (const UDLAppearanceComponent* Appearance = GetOwner()->FindComponentByClass<UDLAppearanceComponent>())
	{
		return Appearance->GetTargetMesh();
	}
	return GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
}

bool UDLGearVisualComponent::IsFemaleBody() const
{
	const UDLAppearanceComponent* Appearance = GetOwner()->FindComponentByClass<UDLAppearanceComponent>();
	return Appearance ? Appearance->GetAppearance().bFemale : true;
}

// ---------- what is worn ----------

void UDLGearVisualComponent::SetPieces(const TArray<FDLGearPieceDesc>& Pieces)
{
	bool bSeen[(int32)EDLGearSlot::Count] = {};
	for (const FDLGearPieceDesc& Piece : Pieces)
	{
		const int32 Index = (int32)Piece.Slot;
		if (Index < (int32)EDLGearSlot::Count && !bSeen[Index])
		{
			bSeen[Index] = true;
			SetPiece(Piece);
		}
	}
	for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
	{
		if (!bSeen[i])
		{
			ClearSlot((EDLGearSlot)i);
		}
	}
}

void UDLGearVisualComponent::SetPiece(const FDLGearPieceDesc& Piece)
{
	if ((int32)Piece.Slot >= (int32)EDLGearSlot::Count)
	{
		return;
	}
	FSlotVisual& V = Slots[(int32)Piece.Slot];
	if (V.bWorn && V.Desc == Piece)
	{
		return;
	}
	V.bWorn = true;
	V.Desc = Piece;
	RebuildSlot(Piece.Slot);
}

void UDLGearVisualComponent::ClearSlot(EDLGearSlot Slot)
{
	FSlotVisual& V = Slots[(int32)Slot];
	if (!V.bWorn)
	{
		return;
	}
	V.bWorn = false;
	DestroySlot(V);
	RefreshDerived();
	OnGearVisualsChanged.Broadcast();
}

void UDLGearVisualComponent::ClearAll()
{
	for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
	{
		ClearSlot((EDLGearSlot)i);
	}
}

bool UDLGearVisualComponent::GetWorn(EDLGearSlot Slot, FDLGearPieceDesc& OutPiece) const
{
	const FSlotVisual& V = Slots[(int32)Slot];
	OutPiece = V.Desc;
	return V.bWorn;
}

// ---------- building a slot ----------

void UDLGearVisualComponent::DestroySlot(FSlotVisual& V)
{
	++V.Generation;
	if (V.Loading.IsValid())
	{
		V.Loading->CancelHandle();
		V.Loading.Reset();
	}
	if (USkeletalMeshComponent* Comp = V.Deform.Get())
	{
		Comp->DestroyComponent();
	}
	for (const TWeakObjectPtr<UStaticMeshComponent>& Rigid : V.Rigid)
	{
		if (UStaticMeshComponent* Comp = Rigid.Get())
		{
			Comp->DestroyComponent();
		}
	}
	V.Deform.Reset();
	V.Rigid.Reset();
	V.RigidSockets.Reset();
	V.RigidFit.Reset();
	V.Row = nullptr;
	V.Requested.Reset();
	V.bBuilt = false;
}

static TAutoConsoleVariable<int32> CVarGearSyncLoad(TEXT("dl.Gear.SyncLoad"), 0, TEXT("Load worn gear models synchronously (testing)."));

void UDLGearVisualComponent::RebuildSlot(EDLGearSlot Slot)
{
	FSlotVisual& V = Slots[(int32)Slot];
	DestroySlot(V);
	RefreshDerived();   // the old piece is gone: give its skin and hair back while the new model streams in
	UE_LOG(LogDLGear, Log, TEXT("DLTEST Gear rebuild slot=%d class=%d worn=%d visual=%d body=%s"), (int32)Slot, (int32)V.Desc.ArmorClass,
		(int32)V.bWorn, (int32)IsVisual(), GetBody() && GetBody()->GetSkeletalMeshAsset() ? *GetBody()->GetSkeletalMeshAsset()->GetName() : TEXT("none"));
	if (!V.bWorn || !IsVisual())
	{
		return;
	}
	if (!LastBodyAsset)
	{
		// Remember which body these pieces are built for, so the first tick does not rebuild them all.
		if (const USkeletalMeshComponent* Body = GetBody()) { LastBodyAsset = Body->GetSkeletalMeshAsset(); }
	}
	EnsureTables();
	if (!ResolveLook(V.Desc, V.Look))
	{
		UE_LOG(LogDLGear, Warning, TEXT("No look for slot %d class %d"), (int32)V.Desc.Slot, (int32)V.Desc.ArmorClass);
		return;
	}
	const FDLGearLookRow* Found = LooksTable ? LooksTable->FindRow<FDLGearLookRow>(V.Look.LookRow, TEXT("DLGear"), false) : nullptr;
	if (!Found)
	{
		return;
	}
	V.RowData = *Found;
	UE_LOG(LogDLGear, Log, TEXT("DLTEST Gear look %s male=%s female=%s rigid=%s"), *V.Look.LookRow.ToString(),
		*Found->MeshMale.ToSoftObjectPath().ToString(), *Found->MeshFemale.ToSoftObjectPath().ToString(), *Found->RigidMesh.ToSoftObjectPath().ToString());
	V.Row = &V.RowData;

	// Ask for every model of the piece, also ones already in memory, so the handle keeps all of them alive until the build.
	TArray<FSoftObjectPath> ToLoad;
	bool bAllInMemory = true;
	auto Want = [&](const FSoftObjectPath& Path)
	{
		if (Path.IsNull() || GMissingGearAssets.Contains(Path))
		{
			return;
		}
		ToLoad.Add(Path);
		bAllInMemory &= Path.ResolveObject() != nullptr;
	};
	Want((IsFemaleBody() ? V.Row->MeshFemale : V.Row->MeshMale).ToSoftObjectPath());
	Want(V.Row->RigidMesh.ToSoftObjectPath());
	V.Requested = ToLoad;

	const int32 Generation = V.Generation;
	if (ToLoad.Num() == 0 || bAllInMemory)
	{
		OnSlotLoaded(Slot, Generation);
	}
	else if (bPreviewMode || CVarGearSyncLoad.GetValueOnGameThread() != 0)
	{
		// Creator and inventory preview: the player is looking straight at it, so no pop-in.
		UAssetManager::GetStreamableManager().RequestSyncLoad(ToLoad);
		OnSlotLoaded(Slot, Generation);
	}
	else
	{
		V.LoadStart = FPlatformTime::Seconds();
		V.Loading = UAssetManager::GetStreamableManager().RequestAsyncLoad(ToLoad,
			FStreamableDelegate::CreateUObject(this, &UDLGearVisualComponent::OnSlotLoaded, Slot, Generation));
	}
}

void UDLGearVisualComponent::OnSlotLoaded(EDLGearSlot Slot, int32 Generation)
{
	FSlotVisual& V = Slots[(int32)Slot];
	UE_LOG(LogDLGear, Log, TEXT("DLTEST Gear loaded slot=%d gen=%d/%d worn=%d row=%d"), (int32)Slot, Generation, V.Generation, (int32)V.bWorn, V.Row ? 1 : 0);
	if (V.Generation != Generation || !V.bWorn || !V.Row)
	{
		return;   // the slot changed again while this was loading
	}
	for (const FSoftObjectPath& Path : V.Requested)
	{
		if (!Path.ResolveObject())
		{
			if (!GMissingGearAssets.Contains(Path))
			{
				UE_LOG(LogDLGear, Warning, TEXT("Gear model %s is missing; not asked for again this run"), *Path.ToString());
			}
			GMissingGearAssets.Add(Path);
		}
	}
	V.Loading.Reset();
	BuildSlotComponents(Slot);
	RefreshDerived();
	LastSliderWeights.Reset();   // forces the slider morphs and socket fit onto the new piece next tick
	LastJiggleWeights.Reset();
	OnGearVisualsChanged.Broadcast();
}

void UDLGearVisualComponent::BuildSlotComponents(EDLGearSlot Slot)
{
	FSlotVisual& V = Slots[(int32)Slot];
	USkeletalMeshComponent* Body = GetBody();
	if (!Body || !V.Row)
	{
		return;
	}
	AActor* Owner = GetOwner();

	if (USkeletalMesh* Mesh = (IsFemaleBody() ? V.Row->MeshFemale : V.Row->MeshMale).Get())
	{
		USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(Owner, NAME_None, RF_Transient);
		Comp->SetupAttachment(Body);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->bReceivesDecals = false;
		Comp->RegisterComponent();
		Comp->SetSkeletalMeshAsset(Mesh);
		// Bones come from the body: no animation is evaluated for the piece.
		Comp->SetLeaderPoseComponent(Body);
		Comp->bUseBoundsFromLeaderPoseComponent = true;
		Comp->SetCastShadow(Body->CastShadow);
		Comp->SetTranslucentSortPriority(V.Row->Layer);
		V.Deform = Comp;
	}

	if (UStaticMesh* Mesh = V.Row->RigidMesh.Get())
	{
		for (const FName& Socket : V.Row->RigidSockets)
		{
			if (!Body->DoesSocketExist(Socket))
			{
				UE_LOG(LogDLGear, Verbose, TEXT("Body has no socket %s (run the DLGearBuild commandlet)"), *Socket.ToString());
				continue;
			}
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
			Comp->SetStaticMesh(Mesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetGenerateOverlapEvents(false);
			Comp->bReceivesDecals = false;
			Comp->SetCastShadow(Body->CastShadow);
			Comp->SetupAttachment(Body, Socket);
			Comp->RegisterComponent();
			if (V.Row->bMirrorRightSide && Socket.ToString().EndsWith(TEXT("_r")))
			{
				Comp->SetRelativeScale3D(FVector(1.f, -1.f, 1.f));
			}
			V.Rigid.Add(Comp);
			V.RigidSockets.Add(Socket);
			// rebuild fit (10 Dec): some generated parts came out at the wrong size or lying the wrong way on the new
			// body (Templar helmet ~2x a head, Templar pauldrons standing upright like shields).
			float Fit = 1.f;
			{
				const FVector Ext = Mesh->GetBoundingBox().GetExtent();
				const FString S = Socket.ToString();
				if (S == TEXT("DLG_Head"))
				{
					const float Half = FMath::Max(Ext.X, Ext.Y);
					if (Half > 14.f) { Fit = 12.5f / Half; }
				}
				else if (S.StartsWith(TEXT("DLG_Shoulder")))
				{
					// A pauldron is a cap: its thinnest side goes up, over the shoulder.
					if (Ext.X < Ext.Y && Ext.X < Ext.Z) { Comp->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); }
					else if (Ext.Y < Ext.X && Ext.Y < Ext.Z) { Comp->SetRelativeRotation(FRotator(0.f, 0.f, -90.f)); }
					const float Big = FMath::Max3(Ext.X, Ext.Y, Ext.Z);
					if (Big > 11.f) { Fit = 10.f / Big; }
				}
			}
			V.RigidFit.Add(Fit);
			Comp->SetRelativeScale3D(Comp->GetRelativeScale3D() * Fit);

		}
	}
	V.bBuilt = true;
	UE_LOG(LogDLGear, Log, TEXT("DLTEST Gear built slot=%d deform=%d rigid=%d"), (int32)Slot, V.Deform.IsValid() ? 1 : 0, V.Rigid.Num());
	ApplyLookMaterials(V);
}

void UDLGearVisualComponent::ApplyLookMaterials(FSlotVisual& V)
{
	auto Paint = [&](UMeshComponent* Comp)
	{
		if (!Comp)
		{
			return;
		}
		for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
		{
			if (UMaterialInstanceDynamic* MID = Comp->CreateDynamicMaterialInstance(i))
			{
				MID->SetVectorParameterValue(GearP_Primary, V.Look.Primary);
				MID->SetVectorParameterValue(GearP_Secondary, V.Look.Secondary);
				MID->SetVectorParameterValue(GearP_Metal, V.Look.Metal);
				MID->SetVectorParameterValue(GearP_Emissive, V.Look.Emissive);
				MID->SetScalarParameterValue(GearP_Glow, V.Look.Glow);
				MID->SetScalarParameterValue(GearP_Wear, V.Look.Wear);   // the MID lives in the component's OverrideMaterials
			}
		}
	};
	Paint(V.Deform.Get());
	for (const TWeakObjectPtr<UStaticMeshComponent>& Rigid : V.Rigid)
	{
		Paint(Rigid.Get());
	}
}

// ---------- things that depend on the whole outfit ----------

void UDLGearVisualComponent::RefreshDerived()
{
	int32 Regions = 0;
	EDLGearHairMode Hair = EDLGearHairMode::Show;
	bool bSoftTop = false;      // a drawn soft chest or coat covers the torso
	bool bSoftBottom = false;   // drawn soft legs cover the hips
	USkeletalMeshComponent* Body = GetBody();
	const bool bBodyVisible = !Body || Body->IsVisible();
	for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
	{
		FSlotVisual& V = Slots[i];
		const bool bShow = !bSlotHidden[i] && bBodyVisible;
		if (USkeletalMeshComponent* Comp = V.Deform.Get()) { Comp->SetVisibility(bShow); }
		for (const TWeakObjectPtr<UStaticMeshComponent>& Rigid : V.Rigid)
		{
			if (UStaticMeshComponent* Comp = Rigid.Get()) { Comp->SetVisibility(bShow); }
		}
		// Only pieces that are really drawn may hide skin or hair: a missing model must never leave a hole in the body.
		const bool bDrawn = V.bWorn && V.bBuilt && V.Row && (V.Deform.IsValid() || V.Rigid.Num() > 0);
		if (bDrawn && !bSlotHidden[i])
		{
			// A soft region is hidden only by a soft piece; a lone rigid plate does not cover the skin around it.
			if (V.Deform.IsValid() || i == (int32)EDLGearSlot::Helmet)
			{
				int32 Hide = V.Row->HideBodyRegions;
				// rebuild fit (10 Dec): most look rows still carry 0 here, so skin poked through boots, gloves and
				// sleeves. A drawn soft piece hides at least the skin it is built to cover.
				if (Hide == 0 && V.Deform.IsValid())
				{
					switch ((EDLGearSlot)i)
					{
					case EDLGearSlot::Boots: Hide = (int32)EDLBodyRegion::Feet; break;
					case EDLGearSlot::Hands: Hide = (int32)EDLBodyRegion::Hands; break;
					case EDLGearSlot::Legs: Hide = (int32)EDLBodyRegion::Thighs | (int32)EDLBodyRegion::Hips; break;
					// Chest: no default. The ROG chest pieces are harnesses over bare skin (Whitie 10 Dec: torso went missing).
					default: break;
					}
				}
				Regions |= Hide;
			}
			Hair = (EDLGearHairMode)FMath::Max((int32)Hair, (int32)V.Row->HairMode);
			if (V.Deform.IsValid())
			{
				bSoftTop |= (i == (int32)EDLGearSlot::Chest || i == (int32)EDLGearSlot::Coat);
				bSoftBottom |= (i == (int32)EDLGearSlot::Legs);
			}
		}
	}
	// Base underwear sits a few millimetres off the skin: armour over the torso or hips would let it poke through, so it
	// goes away under them (the body's painted underwear is still there underneath).
	// underwear_under_clothes (7 Dec): also when soft clothes cover both torso and hips, whatever the look rows'
	// HideBodyRegions say (live soft rows still have 0 from the 6 Dec interim): the Clara bodysuit covers the whole
	// torso, and at the same few millimetres as the clothes it showed through them in dark patches.
	if ((Regions & ((int32)EDLBodyRegion::Torso | (int32)EDLBodyRegion::Hips)) || (bSoftTop && bSoftBottom))
	{
		if (USkeletalMeshComponent* Comp = Slots[(int32)EDLGearSlot::Underwear].Deform.Get()) { Comp->SetVisibility(false); }
	}
	HiddenRegions = Regions;
	HairMode = Hair;
	ApplyHiddenRegions();
	ApplyHairMode();
}

void UDLGearVisualComponent::ApplyHiddenRegions()
{
	USkeletalMeshComponent* Body = GetBody();
	if (!Body || !IsVisual() || AppliedHiddenRegions == HiddenRegions)
	{
		return;
	}
	// The body skin material hides each region when its parameter is 1 (see README, "Body under armor").
	for (const FGearBodyRegionParam& R : GearRegionParams)
	{
		if (R.Region != EDLBodyRegion::Scalp)
		{
			Body->SetScalarParameterValueOnMaterials(R.Param, (HiddenRegions & (int32)R.Region) ? 1.f : 0.f);
		}
	}
	// The scalp is on the separate head mesh ("DLHead", made by UDLAppearanceComponent): DLHide_Scalp lives on its face materials.
	const float Scalp = (HiddenRegions & (int32)EDLBodyRegion::Scalp) ? 1.f : 0.f;
	TInlineComponentArray<USkeletalMeshComponent*> Skinned(GetOwner());
	for (USkeletalMeshComponent* Mesh : Skinned)
	{
		if (Mesh != Body && Mesh->GetFName() == FName(TEXT("DLHead")))
		{
			Mesh->SetScalarParameterValueOnMaterials(TEXT("DLHide_Scalp"), Scalp);
		}
	}
	AppliedHiddenRegions = HiddenRegions;
}

void UDLGearVisualComponent::ApplyHairMode()
{
	if (!IsVisual())
	{
		return;
	}
	AActor* Owner = GetOwner();
	const FString Brows = DLCreator::GetBrowsGroom().Name ? FString(DLCreator::GetBrowsGroom().Name) : FString();

	TInlineComponentArray<UGroomComponent*> Grooms(Owner);
	for (UGroomComponent* Groom : Grooms)
	{
		const bool bBrows = !Brows.IsEmpty() && Groom->GroomAsset && Groom->GroomAsset->GetName().Contains(Brows);
		// Strand beards (UDLAppearanceComponent::ApplyGrooms): like the beard pieces below, a hood (HideTop) leaves them.
		const bool bFacial = Groom->ComponentHasTag(TEXT("DLFacialHair"));
		Groom->SetHiddenInGame(!bBrows && (bFacial ? HairMode == EDLGearHairMode::HideAll : HairMode != EDLGearHairMode::Show));
	}

	// creator_mesh_hair (8 Dec): mesh hair styles are skinned meshes tagged DLMeshHair (UDLAppearanceComponent::ApplyMeshHair):
	// hidden like strand hair under hoods and helmets.
	TInlineComponentArray<USkeletalMeshComponent*> SkinnedHair(Owner);
	for (USkeletalMeshComponent* Comp : SkinnedHair)
	{
		if (Comp->ComponentHasTag(TEXT("DLMeshHair")))
		{
			Comp->SetHiddenInGame(HairMode != EDLGearHairMode::Show);
		}
	}

	// Head accessories from the creator sit on DL_<Piece> sockets of the head mesh. Horns and circlets would poke
	// through a hood or helm; earrings and masks stay under a hood.
	TInlineComponentArray<UStaticMeshComponent*> Statics(Owner);
	for (UStaticMeshComponent* Comp : Statics)
	{
		const FString Socket = Comp->GetAttachSocketName().ToString();
		// Facial hair pieces from the creator hang on the body's "head" bone (UDLAppearanceComponent::ApplyHair).
		if (Socket == TEXT("head") && Comp->GetStaticMesh() && Comp->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Hair_")))
		{
			Comp->SetHiddenInGame(HairMode == EDLGearHairMode::HideAll);   // a hood (HideTop) leaves the beard
			continue;
		}
		if (!Socket.StartsWith(TEXT("DL_")) || Socket.StartsWith(TEXT("DLG_")))
		{
			continue;
		}
		const bool bSmall = Socket.Contains(TEXT("Earring")) || Socket.Contains(TEXT("Masquerade"));
		const bool bHide = HairMode == EDLGearHairMode::HideAll || (HairMode == EDLGearHairMode::HideTop && !bSmall);
		Comp->SetHiddenInGame(bHide);
	}
}

void UDLGearVisualComponent::SetSlotShown(EDLGearSlot Slot, bool bShown)
{
	const int32 Index = (int32)Slot;
	if (Index >= (int32)EDLGearSlot::Count || bSlotHidden[Index] == !bShown)
	{
		return;
	}
	bSlotHidden[Index] = !bShown;
	RefreshDerived();
}

// ---------- following the body ----------

void UDLGearVisualComponent::CopyBodyMorphs(bool bSliders, bool bJiggle)
{
	// Called every frame while soft pieces are worn (see TickComponent). Only non-zero weights are written; a weight that
	// drops to zero is written once as zero so the piece lets go of it.
	USkeletalMeshComponent* Body = GetBody();
	if (!Body)
	{
		return;
	}
	// Jiggle. Everything over a bouncing area has to move like what is under it, or one pokes through the other.
	// While the skin there is hidden (a piece covers it completely), all pieces follow as much as the stiffest of them:
	// cloth swings with the body, leather less, steel not at all. While the skin shows, they follow it fully.
	float ChestFollow = 1.f, SeatFollow = 1.f;
	if (bJiggle)
	{
		for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
		{
			const FSlotVisual& V = Slots[i];
			if (!V.Deform.IsValid() || !V.Row || bSlotHidden[i])
			{
				continue;
			}
			const float Own = FMath::Clamp(V.Row->JiggleFollow, 0.f, 1.f);
			const bool bCoat = i == (int32)EDLGearSlot::Coat;
			if (bCoat || i == (int32)EDLGearSlot::Chest) { ChestFollow = FMath::Min(ChestFollow, Own); }
			if (bCoat || i == (int32)EDLGearSlot::Legs) { SeatFollow = FMath::Min(SeatFollow, Own); }
		}
		if ((HiddenRegions & (int32)EDLBodyRegion::Torso) == 0) { ChestFollow = 1.f; }
		if ((HiddenRegions & (int32)EDLBodyRegion::Hips) == 0) { SeatFollow = 1.f; }
	}
	for (FSlotVisual& V : Slots)
	{
		USkeletalMeshComponent* Comp = V.Deform.Get();
		if (!Comp || !V.Row)
		{
			continue;
		}
		if (bSliders)
		{
			for (const FName& Name : GearSliderMorphNames())
			{
				const float W = Body->GetMorphTarget(Name);
				if (!FMath::IsNearlyZero(W) || !FMath::IsNearlyZero(Comp->GetMorphTarget(Name)))
				{
					Comp->SetMorphTarget(Name, W);
				}
			}
		}
		if (bJiggle)
		{
			for (const FName& Name : GearJiggleMorphNames())
			{
				const float Follow = Name.ToString().StartsWith(TEXT("DLJ_Chest")) ? ChestFollow : SeatFollow;
				const float BodyW = Body->GetMorphTarget(Name);   // never negative: the appearance component uses _Neg twins
				// A follower may take the body's weight for a same-named morph unless it has a non-zero weight of its own,
				// so "no jiggle" is written as a tiny own weight instead of zero.
				Comp->SetMorphTarget(Name, FMath::IsNearlyZero(BodyW) ? 0.f : FMath::Max(BodyW * Follow, 0.001f));
			}
		}
	}
}

void UDLGearVisualComponent::ApplySocketFit()
{
	bool bAnyRigid = false;
	for (const FSlotVisual& V : Slots) { bAnyRigid |= V.Rigid.Num() > 0; }
	if (!bAnyRigid)
	{
		return;
	}
	if (!SocketFitTable && !bSocketFitTried)
	{
		bSocketFitTried = true;   // written by DLGearBuild and may not exist yet: ask once per hero, not on every slider tick
		SocketFitTable = UDLGearVisualSettings::Get()->SocketFit.LoadSynchronous();
	}
	USkeletalMeshComponent* Body = GetBody();
	const UDataTable* Fit = SocketFitTable;
	if (!Body || !Fit)
	{
		return;
	}
	const TCHAR* Sex = IsFemaleBody() ? TEXT("F_") : TEXT("M_");
	for (FSlotVisual& V : Slots)
	{
		for (int32 i = 0; i < V.Rigid.Num(); ++i)
		{
			UStaticMeshComponent* Comp = V.Rigid[i].Get();
			if (!Comp || !V.RigidSockets.IsValidIndex(i))
			{
				continue;
			}
			const FDLGearSocketFitRow* Row = Fit->FindRow<FDLGearSocketFitRow>(FName(*(FString(Sex) + V.RigidSockets[i].ToString())), TEXT("DLGear"), false);
			if (!Row)
			{
				continue;
			}
			FVector Offset = FVector::ZeroVector;
			float Scale = 1.f;
			for (const TPair<FName, FVector>& Pair : Row->Offset) { Offset += Pair.Value * Body->GetMorphTarget(Pair.Key); }
			for (const TPair<FName, float>& Pair : Row->Scale) { Scale += Pair.Value * Body->GetMorphTarget(Pair.Key); }
			Scale = FMath::Clamp(Scale, 0.7f, 1.6f) * (V.RigidFit.IsValidIndex(i) ? V.RigidFit[i] : 1.f);
			const bool bMirrored = Comp->GetRelativeScale3D().Y < 0.f;
			Comp->SetRelativeLocation(Offset);
			Comp->SetRelativeScale3D(FVector(Scale, bMirrored ? -Scale : Scale, Scale));
		}
	}
}

void UDLGearVisualComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	USkeletalMeshComponent* Body = GetBody();
	if (!Body)
	{
		return;
	}

	// rebuild fit (10 Dec): in the new project async gear loads never called back, so heroes stayed bare. A load
	// still pending after 1.5 s is finished synchronously.
	for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
	{
		FSlotVisual& V = Slots[i];
		if (V.Loading.IsValid() && !V.bBuilt && V.bWorn && FPlatformTime::Seconds() - V.LoadStart > 1.5)
		{
			const int32 Gen = V.Generation;
			const TArray<FSoftObjectPath> Paths = V.Requested;
			V.Loading->CancelHandle();
			V.Loading.Reset();
			UAssetManager::GetStreamableManager().RequestSyncLoad(Paths);
			UE_LOG(LogDLGear, Log, TEXT("Gear slot %d: async load stuck, loaded synchronously"), i);
			OnSlotLoaded((EDLGearSlot)i, Gen);
		}
	}

	// The creator can swap the body (female <-> male): every piece has a model per sex.
	UObject* BodyAsset = Body->GetSkeletalMeshAsset();
	if (BodyAsset != LastBodyAsset)
	{
		LastBodyAsset = BodyAsset;
		AppliedHiddenRegions = -1;
		for (int32 i = 0; i < (int32)EDLGearSlot::Count; ++i)
		{
			if (Slots[i].bWorn)
			{
				RebuildSlot((EDLGearSlot)i);
			}
		}
	}

	bool bAny = false, bAnySoftJiggle = false;
	for (const FSlotVisual& V : Slots)
	{
		bAny |= V.bBuilt;
		bAnySoftJiggle |= V.Deform.IsValid() && V.Row;
	}
	if (!bAny)
	{
		return;
	}

	// Slider morphs change only in the creator: copy them when they differ from what the pieces already have.
	const TArray<FName>& Names = GearSliderMorphNames();
	bool bSlidersChanged = LastSliderWeights.Num() != Names.Num();
	LastSliderWeights.SetNumZeroed(Names.Num());
	for (int32 i = 0; i < Names.Num(); ++i)
	{
		const float W = Body->GetMorphTarget(Names[i]);
		bSlidersChanged |= !FMath::IsNearlyEqual(W, LastSliderWeights[i], 1e-4f);
		LastSliderWeights[i] = W;
	}
	// A piece that follows the body (leader pose) loses its own morph weights on every pose update, so the body's slider
	// and jiggle weights are written onto every soft piece on every frame, after the body's animation (TG_PostUpdateWork).
	// Writing them only when they changed (as before) left the pieces in their base shape: clothes did not grow with the
	// body sliders. For the same reason this component must tick every frame while it shows a soft piece, whatever tick
	// interval its owner asked for; the rest of the work below keeps its own timers.
	if (bAnySoftJiggle)
	{
		if (GetComponentTickInterval() > 0.f)
		{
			SetComponentTickInterval(0.f);
		}
		CopyBodyMorphs(true, true);
	}
	if (bSlidersChanged)
	{
		ApplySocketFit();
	}

	// The appearance component rebuilds hair and skin materials when the look changes; put our hiding back on top.
	HairRecheck -= DeltaTime;
	if (HairRecheck <= 0.f)
	{
		HairRecheck = 0.5f;
		AppliedHiddenRegions = -1;
		RefreshDerived();
	}
}
