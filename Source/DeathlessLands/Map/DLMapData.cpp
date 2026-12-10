// DeathlessLands - map_journal pack. See header.
#include "Map/DLMapData.h"

#include "HUD/DLMinimapWidget.h"   // UDLMapTileSet
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDTypes.h"
#include "HUD/DLHUDAdapters.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Quests/DLExplorationComponent.h"

#include "Blueprint/UserWidget.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "TextureResource.h"
#include "RenderingThread.h"

#define LOCTEXT_NAMESPACE "DLMapData"

namespace DLMapDataPrivate
{
	constexpr double FogRebuildSeconds = 1.0;
	constexpr int32 IconSize = 64;

	// Parchment-and-ink palette (sRGB), one per region, cycled. Muted so markers stay readable on top.
	static const FColor RegionPalette[] = {
		FColor(150, 138, 98), FColor(112, 128, 86), FColor(132, 110, 88), FColor(98, 118, 104),
		FColor(146, 124, 82), FColor(120, 104, 120), FColor(104, 124, 96), FColor(140, 116, 100),
		FColor(126, 132, 96), FColor(110, 112, 128), FColor(152, 128, 104), FColor(96, 110, 92),
		FColor(136, 120, 120), FColor(118, 132, 110), FColor(144, 132, 112), FColor(108, 100, 96),
	};
	static const FColor SeaDeep(22, 34, 52);
	static const FColor SeaShore(44, 66, 88);
	static const FColor Coast(58, 46, 30);
	static const FColor PlainLand(104, 112, 90);

	static FColor Scale(const FColor& C, float F)
	{
		return FColor(uint8(FMath::Clamp(C.R * F, 0.f, 255.f)), uint8(FMath::Clamp(C.G * F, 0.f, 255.f)), uint8(FMath::Clamp(C.B * F, 0.f, 255.f)), C.A);
	}

	/** Anti-aliased shapes for marker icons (white, alpha = coverage). */
	static TArray<FColor> MakeShape(int32 N, TFunctionRef<float(float X, float Y)> Coverage)
	{
		TArray<FColor> P;
		P.SetNumUninitialized(N * N);
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				// 4x supersampling
				float A = 0.f;
				for (int32 S = 0; S < 4; ++S)
				{
					const float SX = (X + 0.25f + 0.5f * (S & 1)) / N * 2.f - 1.f;
					const float SY = (Y + 0.25f + 0.5f * (S >> 1)) / N * 2.f - 1.f;
					A += Coverage(SX, SY);
				}
				P[Y * N + X] = FColor(255, 255, 255, uint8(FMath::Clamp(A * 0.25f, 0.f, 1.f) * 255.f));
			}
		}
		return P;
	}
}
using namespace DLMapDataPrivate;

UDLMapDataSubsystem* UDLMapDataSubsystem::Get(const UObject* WorldContextOrWidget)
{
	const UUserWidget* W = Cast<UUserWidget>(WorldContextOrWidget);
	const ULocalPlayer* LP = W ? W->GetOwningLocalPlayer() : nullptr;
	if (!LP)
	{
		const UWorld* World = WorldContextOrWidget ? WorldContextOrWidget->GetWorld() : nullptr;
		LP = World ? World->GetFirstLocalPlayerFromController() : nullptr;
	}
	return LP ? LP->GetSubsystem<UDLMapDataSubsystem>() : nullptr;
}

void UDLMapDataSubsystem::Deinitialize()
{
	if (bFogBound)
	{
		const ULocalPlayer* LP = GetLocalPlayer();
		if (const UWorld* World = LP ? LP->GetWorld() : nullptr) DLHUDAdapters::UnbindFogUpdated(World, this);
		bFogBound = false;
	}
	Super::Deinitialize();
}

UDLExplorationComponent* UDLMapDataSubsystem::GetExploration() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	const UWorld* World = LP ? LP->GetWorld() : nullptr;
	return World ? UDLExplorationComponent::GetLocal(World) : nullptr;
}

void UDLMapDataSubsystem::Update()
{
	const double Now = FPlatformTime::Seconds();
	if (!bFogBound && Now - LastBindTry > 1.0)
	{
		LastBindTry = Now;
		const ULocalPlayer* LP = GetLocalPlayer();
		const UWorld* World = LP ? LP->GetWorld() : nullptr;
		if (World && DLHUDAdapters::BindFogUpdated(World, this, GET_FUNCTION_NAME_CHECKED(UDLMapDataSubsystem, HandleFogUpdated)))
		{
			bFogBound = true;
			bFogDirty = true;
		}
	}
	if (bFogDirty && Now - LastFogBuild >= FogRebuildSeconds && (BaseTexture || VeilTexture))
	{
		RebuildFogTextures();
	}
}

void UDLMapDataSubsystem::HandleFogUpdated()
{
	bFogDirty = true;
}

// ------------------------------------------------------------------------------------------------ tiles

UDLMapTileSet* UDLMapDataSubsystem::GetTileSet()
{
	if (!bTileSetChecked)
	{
		bTileSetChecked = true;
		const TSoftObjectPtr<UDLMapTileSet>& Soft = UDLHUDSettings::Get()->MapTiles;
		UDLMapTileSet* Baked = Soft.IsNull() ? nullptr : Soft.LoadSynchronous();
		bBaked = Baked != nullptr;
		TileSet = Baked ? Baked : NewObject<UDLMapTileSet>(this, TEXT("DL_MapTiles_Default"));
		if (!bBaked)
		{
			UE_LOG(LogTemp, Log, TEXT("DLMap: no baked map tiles (%s): drawing the region overview. Run Tools\\map\\Run_MapBake.bat to bake them."), *Soft.ToString());
		}
	}
	return TileSet;
}

bool UDLMapDataSubsystem::HasBakedTiles()
{
	GetTileSet();
	return bBaked;
}

FVector2D UDLMapDataSubsystem::WorldToMap(const FVector& WorldCm)
{
	return GetTileSet()->WorldToMap(WorldCm);
}

FVector UDLMapDataSubsystem::MapToWorld(const FVector2D& MapMeters)
{
	const UDLMapTileSet* T = GetTileSet();
	return FVector(T->WorldOriginCm.X + MapMeters.X * 100.0, T->WorldOriginCm.Y + MapMeters.Y * 100.0, 0.0);
}

float UDLMapDataSubsystem::GetWorldSizeMeters()
{
	return GetTileSet()->WorldSizeMeters;
}

// ------------------------------------------------------------------------------------------------ textures

UTexture2D* UDLMapDataSubsystem::MakeTexture(int32 W, int32 H, const TArray<FColor>& Pixels, bool bSRGB, const TCHAR* Name)
{
	UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, FName(Name));
	if (!Tex) return nullptr;
	Tex->SRGB = bSRGB;
	Tex->Filter = TF_Bilinear;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;
	Tex->NeverStream = true;
	Tex->LODGroup = TEXTUREGROUP_UI;
	if (FTexturePlatformData* PD = Tex->GetPlatformData())
	{
		if (PD->Mips.Num() > 0)
		{
			void* Data = PD->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
			PD->Mips[0].BulkData.Unlock();
		}
	}
	Tex->UpdateResource();
	return Tex;
}

void UDLMapDataSubsystem::UploadTexture(UTexture2D* Tex, const TArray<FColor>& Pixels)
{
	if (!Tex) return;
	const int32 W = Tex->GetSizeX(), H = Tex->GetSizeY();
	if (Pixels.Num() != W * H) return;
	// The region and its data must live until the render thread copied them: both are freed in the cleanup callback.
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, W, H);
	uint8* Copy = (uint8*)FMemory::Malloc(Pixels.Num() * sizeof(FColor));
	FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Tex->UpdateTextureRegions(0, 1, Region, W * sizeof(FColor), sizeof(FColor), Copy,
		[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			FMemory::Free(SrcData);
			delete Regions;
		});
}

void UDLMapDataSubsystem::EnsureStatic()
{
	if (!DotTexture)
	{
		DotTexture = MakeTexture(IconSize, IconSize, MakeShape(IconSize, [](float X, float Y) { return X * X + Y * Y <= 0.80f ? 1.f : 0.f; }), true, TEXT("DL_MapDot"));
	}
	if (!RingTexture)
	{
		RingTexture = MakeTexture(IconSize, IconSize, MakeShape(IconSize, [](float X, float Y)
		{
			const float R = FMath::Sqrt(X * X + Y * Y);
			return (R <= 0.92f && R >= 0.74f) ? 1.f : 0.f;
		}), true, TEXT("DL_MapRing"));
	}
	if (!ArrowTexture)
	{
		// Points up (screen -Y): a dart with a notch at the back.
		ArrowTexture = MakeTexture(IconSize, IconSize, MakeShape(IconSize, [](float X, float Y)
		{
			// triangle tip (0,-0.95), back corners (+-0.7, 0.8), notch at (0, 0.35)
			auto Side = [](float AX, float AY, float BX, float BY, float PX, float PY) { return (BX - AX) * (PY - AY) - (BY - AY) * (PX - AX); };
			const bool bIn = Side(0.f, -0.95f, 0.7f, 0.8f, X, Y) >= 0.f && Side(0.7f, 0.8f, 0.f, 0.35f, X, Y) >= 0.f
				&& Side(0.f, 0.35f, -0.7f, 0.8f, X, Y) >= 0.f && Side(-0.7f, 0.8f, 0.f, -0.95f, X, Y) >= 0.f;
			return bIn ? 1.f : 0.f;
		}), true, TEXT("DL_MapArrow"));
	}
	if (!DiamondTexture)
	{
		DiamondTexture = MakeTexture(IconSize, IconSize, MakeShape(IconSize, [](float X, float Y) { return FMath::Abs(X) + FMath::Abs(Y) <= 0.9f ? 1.f : 0.f; }), true, TEXT("DL_MapDiamond"));
	}
}

UTexture2D* UDLMapDataSubsystem::GetDotTexture() { EnsureStatic(); return DotTexture; }
UTexture2D* UDLMapDataSubsystem::GetRingTexture() { EnsureStatic(); return RingTexture; }
UTexture2D* UDLMapDataSubsystem::GetArrowTexture() { EnsureStatic(); return ArrowTexture; }
UTexture2D* UDLMapDataSubsystem::GetDiamondTexture() { EnsureStatic(); return DiamondTexture; }

void UDLMapDataSubsystem::BuildRegionCache()
{
	if (bRegionCacheBuilt) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLQuestDatabase* DB = LP ? UDLQuestDatabase::Get(LP->GetWorld()) : nullptr;
	if (!DB || DB->GetFogGridSize() <= 0) return;   // try again later (quest data not loaded yet)
	bRegionCacheBuilt = true;

	// Region display names
	if (UDataTable* Legend = UDLQuestSettings::Get()->FogRegionLegend.LoadSynchronous())
	{
		Legend->ForeachRow<FDLFogRegionLegendRow>(TEXT("DLMapData"), [this](const FName& Key, const FDLFogRegionLegendRow& Row)
		{
			RegionNames.Add(Key, Row.RegionName.IsEmpty() ? FText::FromName(Key) : Row.RegionName);
		});
	}

	GridSize = DB->GetFogGridSize();
	const int32 N = GridSize;
	const TArray<FName>& Ids = DB->GetFogRegions();
	Regions.SetNum(Ids.Num());
	TArray<FVector2D> Sum;
	Sum.Init(FVector2D::ZeroVector, Ids.Num());
	for (int32 i = 0; i < Ids.Num(); ++i)
	{
		Regions[i].RegionId = Ids[i];
		const FText* Name = RegionNames.Find(Ids[i]);
		Regions[i].Name = Name ? *Name : FText::FromName(Ids[i]);
	}

	const float CellM = DB->GetCellSize_cm() / 100.f;
	LandColors.SetNumUninitialized(N * N);
	auto RegionAt = [DB, N](int32 X, int32 Y) -> uint8
	{
		if (X < 0 || Y < 0 || X >= N || Y >= N) return 255;
		return DB->GetCellRegion(Y * N + X);
	};
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const uint8 R = RegionAt(X, Y);
			FColor C;
			if (R == 255)
			{
				// Sea: lighter near the shore
				bool bNearLand = false;
				for (int32 DY = -2; DY <= 2 && !bNearLand; ++DY)
					for (int32 DX = -2; DX <= 2 && !bNearLand; ++DX)
						bNearLand = RegionAt(X + DX, Y + DY) != 255;
				C = bNearLand ? SeaShore : SeaDeep;
			}
			else
			{
				C = R == 254 ? PlainLand : RegionPalette[R % UE_ARRAY_COUNT(RegionPalette)];
				// Coast line and region borders: darker ink
				const bool bCoast = RegionAt(X - 1, Y) == 255 || RegionAt(X + 1, Y) == 255 || RegionAt(X, Y - 1) == 255 || RegionAt(X, Y + 1) == 255;
				const bool bBorder = !bCoast && ((RegionAt(X + 1, Y) != R && RegionAt(X + 1, Y) != 255) || (RegionAt(X, Y + 1) != R && RegionAt(X, Y + 1) != 255));
				if (bCoast) C = Coast;
				else if (bBorder) C = Scale(C, 0.72f);
				else
				{
					// faint paper grain so large regions are not one flat colour
					const uint32 H = (uint32(X) * 73856093u) ^ (uint32(Y) * 19349663u);
					C = Scale(C, 0.94f + 0.06f * float(H % 17u) / 16.f);
				}
				if (R < 250 && Regions.IsValidIndex(R))
				{
					Sum[R] += FVector2D((X + 0.5f) * CellM, (Y + 0.5f) * CellM);
					++Regions[R].LandCells;
				}
			}
			LandColors[Y * N + X] = C;
		}
	}
	for (int32 i = 0; i < Regions.Num(); ++i)
	{
		if (Regions[i].LandCells > 0) Regions[i].MapMeters = Sum[i] / double(Regions[i].LandCells);
	}
}

void UDLMapDataSubsystem::RebuildFogTextures()
{
	BuildRegionCache();
	if (!bRegionCacheBuilt || GridSize <= 0) return;
	LastFogBuild = FPlatformTime::Seconds();
	bFogDirty = false;

	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLQuestDatabase* DB = LP ? UDLQuestDatabase::Get(LP->GetWorld()) : nullptr;
	const UDLExplorationComponent* Ex = GetExploration();
	const int32 N = GridSize;
	TArray<FColor> Base, Veil;
	Base.SetNumUninitialized(N * N);
	Veil.SetNumUninitialized(N * N);
	// playtest_8dec_b (Whitie 8 Dec: hard stair-step edges on uncovered patches): revealed cells first, then each cell's
	// mist amount is the share of unrevealed cells in a 5x5 window (weights 1-2-3-2-1), so the fog edge fades over about
	// two cells (~60 m) instead of cutting along the grid.
	TArray<uint8> Rev;
	Rev.SetNumUninitialized(N * N);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			Rev[Y * N + X] = (!Ex || !DB || Ex->IsRevealedAt(DB->CellToWorld(X, Y))) ? 1 : 0;
		}
	}
	static const int32 Wt[5] = { 1, 2, 3, 2, 1 };
	const FColor Mist(26, 18, 34);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const int32 I = Y * N + X;
			int32 Sum = 0, WSum = 0;
			for (int32 DY = -2; DY <= 2; ++DY)
			{
				const int32 YY = FMath::Clamp(Y + DY, 0, N - 1);
				for (int32 DX = -2; DX <= 2; ++DX)
				{
					const int32 XX = FMath::Clamp(X + DX, 0, N - 1);
					const int32 Wgt = Wt[DY + 2] * Wt[DX + 2];
					Sum += Rev[YY * N + XX] ? Wgt : 0;
					WSum += Wgt;
				}
			}
			const float Fog = 1.f - (float)Sum / (float)FMath::Max(1, WSum);   // 0 = revealed, 1 = deep mist
			const FColor& L = LandColors[I];
			// Unexplored: dark plum mist, the coast still faintly visible so the world has a shape
			const float K = Fog * (5.f / 6.f);
			Base[I] = FColor(uint8(FMath::Lerp((float)L.R, (float)Mist.R, K)), uint8(FMath::Lerp((float)L.G, (float)Mist.G, K)),
				uint8(FMath::Lerp((float)L.B, (float)Mist.B, K)), 255);
			Veil[I] = FColor(Mist.R, Mist.G, Mist.B, uint8(FMath::RoundToInt(222.f * Fog)));
		}
	}
	if (BaseTexture) UploadTexture(BaseTexture, Base);
	else BaseTexture = MakeTexture(N, N, Base, true, TEXT("DL_MapBase"));
	if (VeilTexture) UploadTexture(VeilTexture, Veil);
	else VeilTexture = MakeTexture(N, N, Veil, true, TEXT("DL_MapVeil"));
}

UTexture2D* UDLMapDataSubsystem::GetBaseTexture()
{
	if (!BaseTexture) RebuildFogTextures();
	return BaseTexture;
}

UTexture2D* UDLMapDataSubsystem::GetVeilTexture()
{
	if (!VeilTexture) RebuildFogTextures();
	return VeilTexture;
}

// ------------------------------------------------------------------------------------------------ names

const TArray<FDLMapRegionLabel>& UDLMapDataSubsystem::GetRegionLabels()
{
	BuildRegionCache();
	return Regions;
}

float UDLMapDataSubsystem::GetRegionUncovered(FName RegionId) const
{
	const UDLExplorationComponent* Ex = GetExploration();
	return Ex ? Ex->GetRegionUncovered(RegionId) : 0.f;
}

float UDLMapDataSubsystem::GetWorldUncovered() const
{
	const UDLExplorationComponent* Ex = GetExploration();
	return Ex ? Ex->GetWorldUncovered() : 0.f;
}

bool UDLMapDataSubsystem::IsRevealedAt(const FVector& WorldCm) const
{
	const UDLExplorationComponent* Ex = GetExploration();
	return !Ex || Ex->IsRevealedAt(WorldCm);
}

FText UDLMapDataSubsystem::GetRegionNameAt(const FVector& WorldCm)
{
	BuildRegionCache();
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLQuestDatabase* DB = LP ? UDLQuestDatabase::Get(LP->GetWorld()) : nullptr;
	const int32 Cell = DB ? DB->WorldToCell(WorldCm) : INDEX_NONE;
	if (Cell == INDEX_NONE) return FText::GetEmpty();
	const uint8 R = DB->GetCellRegion(Cell);
	if (R == 255) return LOCTEXT("Sea", "Open Sea");
	return Regions.IsValidIndex(R) ? Regions[R].Name : FText::GetEmpty();
}

FText UDLMapDataSubsystem::GetZoneNameAt(const FVector& WorldCm, float TownRadiusM)
{
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLQuestDatabase* DB = LP ? UDLQuestDatabase::Get(LP->GetWorld()) : nullptr;
	if (DB)
	{
		const float R2 = FMath::Square(TownRadiusM * 100.f);
		for (const FName& Id : DB->GetAllWaystoneIds())
		{
			if (const FDLWaystoneRow* W = DB->FindWaystone(Id))
			{
				if (FVector::DistSquared2D(W->GetLocation(), WorldCm) <= R2) return W->TownName;
			}
		}
	}
	return GetRegionNameAt(WorldCm);
}

FLinearColor UDLMapDataSubsystem::KindColor(uint8 MinimapMarkerKind)
{
	switch ((EDLMinimapMarkerKind)MinimapMarkerKind)
	{
	case EDLMinimapMarkerKind::PartyMember:    return FLinearColor(0.25f, 0.55f, 1.0f);
	case EDLMinimapMarkerKind::AllianceMember: return FLinearColor(0.35f, 0.80f, 0.95f);
	case EDLMinimapMarkerKind::QuestCampaign:  return FLinearColor::FromSRGBColor(FColor(0xF2, 0xD1, 0x4B));
	case EDLMinimapMarkerKind::QuestSide:      return FLinearColor::FromSRGBColor(FColor(0x6F, 0xD3, 0x6F));
	case EDLMinimapMarkerKind::QuestBoard:     return FLinearColor::FromSRGBColor(FColor(0x5A, 0xA8, 0xFF));
	case EDLMinimapMarkerKind::QuestUltimate:  return FLinearColor::FromSRGBColor(FColor(0xFF, 0x3B, 0x30));
	case EDLMinimapMarkerKind::QuestBlack:     return FLinearColor(0.80f, 0.80f, 0.84f);
	case EDLMinimapMarkerKind::QuestObjective: return FLinearColor::FromSRGBColor(FColor(0xF2, 0xD1, 0x4B));
	case EDLMinimapMarkerKind::Waystone:       return FLinearColor(0.55f, 0.40f, 0.95f);
	case EDLMinimapMarkerKind::Vendor:         return FLinearColor(0.85f, 0.75f, 0.45f);
	case EDLMinimapMarkerKind::Elite:          return FLinearColor(0.95f, 0.55f, 0.20f);
	case EDLMinimapMarkerKind::Boss:           return FLinearColor(0.95f, 0.15f, 0.12f);
	case EDLMinimapMarkerKind::Breach:         return FLinearColor(0.75f, 0.20f, 0.95f);
	case EDLMinimapMarkerKind::Grave:          return FLinearColor(0.70f, 0.70f, 0.70f);
	case EDLMinimapMarkerKind::WorldEvent:     return FLinearColor::FromSRGBColor(FColor(0xFF, 0x8A, 0x3D));
	// map_icons_8dec: dot colours for the new kinds (only used while the icons are not imported)
	case EDLMinimapMarkerKind::Blacksmith:     return FLinearColor(0.80f, 0.45f, 0.20f);
	case EDLMinimapMarkerKind::Enchanter:      return FLinearColor(0.55f, 0.35f, 1.00f);
	case EDLMinimapMarkerKind::Crafter:        return FLinearColor(0.55f, 0.75f, 0.35f);
	case EDLMinimapMarkerKind::Stable:         return FLinearColor(0.65f, 0.50f, 0.32f);
	case EDLMinimapMarkerKind::Inn:            return FLinearColor(0.95f, 0.70f, 0.35f);
	case EDLMinimapMarkerKind::Travel:         return FLinearColor(0.35f, 0.70f, 0.90f);
	case EDLMinimapMarkerKind::QuestTurnIn:    return FLinearColor::FromSRGBColor(FColor(0xF2, 0xD1, 0x4B));
	default:                                   return FLinearColor::White;
	}
}

bool UDLMapDataSubsystem::IsTintedIcon(uint8 MinimapMarkerKind)
{
	switch ((EDLMinimapMarkerKind)MinimapMarkerKind)
	{
	case EDLMinimapMarkerKind::Waystone:
	case EDLMinimapMarkerKind::PartyMember:
	case EDLMinimapMarkerKind::AllianceMember:
		return true;
	default:
		return false;
	}
}

UTexture2D* UDLMapDataSubsystem::GetKindIcon(uint8 MinimapMarkerKind)
{
	if (const TObjectPtr<UTexture2D>* Found = KindIcons.Find(MinimapMarkerKind)) return Found->Get();
	if (MissingKindIcons.Contains(MinimapMarkerKind)) return nullptr;
	const UEnum* Enum = StaticEnum<EDLMinimapMarkerKind>();
	const FString Name = Enum ? Enum->GetNameStringByValue(MinimapMarkerKind) : FString();
	UTexture2D* Tex = nullptr;
	if (!Name.IsEmpty())
	{
		// Tiny UI textures (64 px), loaded once per kind and kept for the session. A missing one is remembered so the
		// lookup never repeats every frame.
		const FString Path = FString::Printf(TEXT("/Game/UI/Map/Icons/T_MapIcon_%s.T_MapIcon_%s"), *Name, *Name);
		Tex = Cast<UTexture2D>(FSoftObjectPath(Path).TryLoad());
	}
	if (Tex) KindIcons.Add(MinimapMarkerKind, Tex);
	else MissingKindIcons.Add(MinimapMarkerKind);
	return Tex;
}

#undef LOCTEXT_NAMESPACE
