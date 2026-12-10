// DeathlessLands - map_journal pack. See header.
#include "Map/SDLMapView.h"
#include "Map/DLMapData.h"
#include "Map/DLMapServices.h"   // map_icons_8dec

#include "HUD/DLMinimapWidget.h"          // UDLMapTileSet
#include "HUD/DLHUDAdapters.h"
#include "HUD/DLHUDTypes.h"
#include "Breach/DLWorldEventsHUDComponent.h"
#include "Quests/DLQuestUILibrary.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestDatabase.h"   // playtest_8dec_b: landmarks from DT_WorldLocations
#include "Quests/DLQuestHeroInterface.h"   // playtest_8dec_b: hero level for the region level bands
#include "UI/DLRoyalSlateStyle.h"

#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"   // playtest_8dec_b: dark hover label

#define LOCTEXT_NAMESPACE "DLMapView"

namespace DLMapViewPrivate
{
	constexpr double MinMetersPerPx = 0.25;   // closest zoom (4 px per metre)
	constexpr double GatherSeconds = 0.25;
	constexpr int32 MaxTilesInView = 48;

	static FVector2D TextSize(const FString& S, const FSlateFontInfo& F)
	{
		return FSlateApplication::IsInitialized()
			? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, F))
			: FVector2D(S.Len() * F.Size * 0.55, F.Size * 1.3);
	}

	static void DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const FString& S, const FSlateFontInfo& F,
		const FVector2D& CentreLocal, const FLinearColor& Col)
	{
		const FVector2D Sz = TextSize(S, F);
		const FVector2D TopLeft = CentreLocal - Sz * 0.5;
		FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2f(Sz), FSlateLayoutTransform(FVector2f(TopLeft))), S, F, ESlateDrawEffect::None, Col);
	}

	static FSlateFontInfo Outlined(FSlateFontInfo F, float Size = 1.f)
	{
		F.OutlineSettings.OutlineSize = FMath::RoundToInt(Size);
		F.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.85f);
		return F;
	}
}
using namespace DLMapViewPrivate;

// playtest_8dec_b (Whitie 8 Dec "map could show recommended levels"): level band of each region, from the region packs
// (world/regions/README.md, DT_WorldRegions MinLevel). Shown under the region name on the zoomed-out world map, coloured
// against the hero's level: red = too high for you, amber = a stretch, green = your level, grey = below you.
namespace DLMapLevelsB
{
	static const TMap<FName, FIntPoint>& Bands()
	{
		static const TMap<FName, FIntPoint> Map = {
			{ TEXT("R_Hearthmere"), FIntPoint(1, 5) },     { TEXT("R_Greenvale"), FIntPoint(4, 11) },
			{ TEXT("R_Mirewood"), FIntPoint(9, 13) },      { TEXT("R_Hanami"), FIntPoint(13, 17) },
			{ TEXT("R_Emberfall"), FIntPoint(17, 22) },    { TEXT("R_Frostpeak"), FIntPoint(21, 28) },
			{ TEXT("R_Highlands"), FIntPoint(29, 36) },    { TEXT("R_Scar"), FIntPoint(37, 48) },
			{ TEXT("R_Ironwood"), FIntPoint(50, 56) },     { TEXT("R_BrassWastes"), FIntPoint(50, 58) },
			{ TEXT("R_Thornreach"), FIntPoint(52, 60) },   { TEXT("R_Bloodmoon"), FIntPoint(52, 58) },
			{ TEXT("R_Kurayami"), FIntPoint(55, 61) },     { TEXT("R_Stormcrown"), FIntPoint(56, 62) },
			{ TEXT("R_Everfrost"), FIntPoint(58, 64) },    { TEXT("R_GreyKingdom"), FIntPoint(60, 66) },
		};
		return Map;
	}

	static FLinearColor ColourFor(const FIntPoint& Band, int32 HeroLevel)
	{
		if (HeroLevel <= 0) return DLRoyalSlate::Parchment();
		if (HeroLevel < Band.X - 3) return FLinearColor(0.95f, 0.32f, 0.26f, 1.f);   // too high
		if (HeroLevel < Band.X) return FLinearColor(1.f, 0.72f, 0.25f, 1.f);         // a stretch
		if (HeroLevel <= Band.Y) return FLinearColor(0.55f, 0.90f, 0.45f, 1.f);      // your level
		return FLinearColor(0.62f, 0.60f, 0.66f, 1.f);                               // below you
	}

	// playtest_8dec_b (Whitie 8 Dec "map is missing landmarks"): DT_WorldLocations kinds drawn as landmark pins.
	// Returns false for kinds that have their own pins (towns/Waystones, world bosses) or are hidden.
	static bool LandmarkStyle(const FName& Kind, FLinearColor& OutColor, float& OutSize, int32& OutPriority)
	{
		static const FName Landmark(TEXT("Landmark")), Vista(TEXT("Vista")), POI(TEXT("POI")), Pass(TEXT("Pass")), Gate(TEXT("Gate")),
			Camp(TEXT("Camp")), Route(TEXT("Route")), Village(TEXT("Village")), Dungeon(TEXT("Dungeon")), RedDungeon(TEXT("RedDungeon")),
			Raid(TEXT("Raid")), Secret(TEXT("Secret"));
		OutSize = 11.f; OutPriority = 8;
		if (Kind == Landmark || Kind == POI || Kind == Route) { OutColor = FLinearColor(0.93f, 0.80f, 0.52f, 1.f); return true; }
		if (Kind == Vista) { OutColor = FLinearColor(0.62f, 0.85f, 1.f, 1.f); return true; }
		if (Kind == Pass || Kind == Gate) { OutColor = FLinearColor(0.80f, 0.76f, 0.70f, 1.f); return true; }
		if (Kind == Camp) { OutColor = FLinearColor(1.f, 0.55f, 0.30f, 1.f); return true; }
		if (Kind == Village) { OutColor = DLRoyalSlate::Parchment(); OutSize = 12.f; return true; }
		if (Kind == Dungeon) { OutColor = FLinearColor(0.72f, 0.52f, 0.95f, 1.f); OutSize = 13.f; OutPriority = 12; return true; }
		if (Kind == RedDungeon || Kind == Raid) { OutColor = FLinearColor(0.95f, 0.30f, 0.28f, 1.f); OutSize = 13.f; OutPriority = 12; return true; }
		if (Kind == Secret) { OutColor = FLinearColor(0.55f, 0.95f, 0.75f, 1.f); return true; }
		return false;   // Town, Waystone (Waystone pins), WorldBoss (event pins)
	}

	static int32 HeroLevelOf(const ULocalPlayer* LP)
	{
		const APlayerController* PC = LP ? LP->GetPlayerController(LP->GetWorld()) : nullptr;
		APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
		if (UObject* Hero = IDLQuestHeroInterface::FindImplementer(PS))
		{
			return IDLQuestHeroInterface::Execute_GetHeroLevel(Hero);
		}
		return 0;
	}
}

void SDLMapView::Construct(const FArguments& InArgs)
{
	LocalPlayer = InArgs._LocalPlayer;
	OnWaystone = InArgs._OnWaystone;
	SetClipping(EWidgetClipping::ClipToBounds);
	SetCanTick(true);
}

SDLMapView::~SDLMapView()
{
	ReleaseTiles();
}

void SDLMapView::ReleaseTiles()
{
	for (TPair<FIntVector, TSharedPtr<FStreamableHandle>>& P : TileHandles)
	{
		if (P.Value.IsValid()) P.Value->ReleaseHandle();
	}
	TileHandles.Reset();
	TilesToDraw.Reset();
	Brushes.Reset();
}

UWorld* SDLMapView::GetWorld() const
{
	const ULocalPlayer* LP = LocalPlayer.Get();
	return LP ? LP->GetWorld() : nullptr;
}

UDLMapDataSubsystem* SDLMapView::GetData() const
{
	ULocalPlayer* LP = LocalPlayer.Get();
	return LP ? LP->GetSubsystem<UDLMapDataSubsystem>() : nullptr;
}

const FSlateBrush* SDLMapView::BrushFor(UTexture2D* Tex) const
{
	if (!Tex) return nullptr;
	TSharedPtr<FSlateBrush>& B = Brushes.FindOrAdd(Tex);
	if (!B.IsValid())
	{
		B = MakeShared<FSlateBrush>();
		B->SetResourceObject(Tex);
		B->ImageSize = FVector2D(Tex->GetSizeX(), Tex->GetSizeY());
		B->DrawAs = ESlateBrushDrawType::Image;
		B->Tiling = ESlateBrushTileType::NoTile;
	}
	return B.Get();
}

// ------------------------------------------------------------------------------------------------ view

void SDLMapView::ClampView(const FVector2D& SizePx)
{
	UDLMapDataSubsystem* D = GetData();
	const double World = D ? D->GetWorldSizeMeters() : 16000.0;
	const double MaxMpp = World / FMath::Max(1.0, FMath::Min(SizePx.X, SizePx.Y)) * 1.1;
	MetersPerPx = FMath::Clamp(MetersPerPx, MinMetersPerPx, MaxMpp);
	Center.X = FMath::Clamp(Center.X, 0.0, World);
	Center.Y = FMath::Clamp(Center.Y, 0.0, World);
}

void SDLMapView::CenterOnHero(float ViewMeters)
{
	GatherPins();
	if (bHasHero) Center = HeroMapM;
	if (ViewMeters > 0.f) MetersPerPx = ViewMeters / FMath::Max(1.0, LastSizePx.X);
	ClampView(LastSizePx);
}

void SDLMapView::ZoomBy(float Factor)
{
	MetersPerPx /= FMath::Max(0.01f, Factor);
	ClampView(LastSizePx);
}

void SDLMapView::ShowWholeWorld()
{
	UDLMapDataSubsystem* D = GetData();
	const double World = D ? D->GetWorldSizeMeters() : 16000.0;
	Center = FVector2D(World * 0.5, World * 0.5);
	MetersPerPx = 1e9;   // clamped to "fits"
	ClampView(LastSizePx);
}

void SDLMapView::FocusOn(const FVector& WorldCm, float ViewMeters)
{
	if (UDLMapDataSubsystem* D = GetData()) Center = D->WorldToMap(WorldCm);
	if (ViewMeters > 0.f) MetersPerPx = ViewMeters / FMath::Max(1.0, LastSizePx.X);
	ClampView(LastSizePx);
}

// ------------------------------------------------------------------------------------------------ data

void SDLMapView::GatherPins()
{
	UDLMapDataSubsystem* D = GetData();
	UWorld* World = GetWorld();
	const ULocalPlayer* LP = LocalPlayer.Get();
	APlayerController* PC = (LP && World) ? LP->GetPlayerController(World) : nullptr;
	if (!D || !World) return;

	bHasHero = false;
	if (const APawn* Pawn = PC ? PC->GetPawn() : nullptr)
	{
		bHasHero = true;
		HeroMapM = D->WorldToMap(Pawn->GetActorLocation());
		HeroYawDeg = PC->GetControlRotation().Yaw;
	}

	Pins.Reset();
	// Quest givers, turn-ins, objectives (with areas) and Waystones
	for (const FDLQuestMapMarker& M : UDLQuestUILibrary::BuildMapMarkers(World, true, false))
	{
		FPin P;
		P.MapM = D->WorldToMap(M.Location);
		P.Label = M.Label;
		P.bTracked = M.bTracked;
		if (M.bWaystone)
		{
			// Unexplored and not attuned Waystones stay hidden: the map is uncovered by travelling
			if (!M.bAttuned && !D->IsRevealedAt(M.Location)) continue;
			P.Shape = 1;
			P.SizePx = 16.f;
			P.Kind = (uint8)EDLMinimapMarkerKind::Waystone;
			P.WaystoneId = M.Id;
			P.bAttuned = M.bAttuned;
			P.Color = M.bAttuned ? DLRoyalSlate::GoldBright() : FLinearColor(0.45f, 0.42f, 0.50f);
			P.Priority = 30;
		}
		else
		{
			P.Shape = 0;
			P.SizePx = M.bTracked ? 14.f : 10.f;
			P.Color = UDLQuestUILibrary::GetMarkerColour(M.Type);
			P.RadiusM = M.Radius_m;
			P.Priority = M.bTracked ? 50 : 20;
			// map_icons_8dec: quest type icons (campaign / side / board / red / black, turn-in "?", objective)
			EDLMinimapMarkerKind K = EDLMinimapMarkerKind::QuestSide;
			switch (M.Type)
			{
			case EQuestMarker::Yellow: K = EDLMinimapMarkerKind::QuestCampaign; break;
			case EQuestMarker::Blue:   K = EDLMinimapMarkerKind::QuestBoard; break;
			case EQuestMarker::Red:    K = EDLMinimapMarkerKind::QuestUltimate; break;
			case EQuestMarker::Black:  K = EDLMinimapMarkerKind::QuestBlack; break;
			default: break;
			}
			if (M.Glyph == EDLMarkerGlyph::TurnIn) K = EDLMinimapMarkerKind::QuestTurnIn;
			else if (M.Glyph == EDLMarkerGlyph::InProgress) K = EDLMinimapMarkerKind::QuestObjective;
			P.Kind = (uint8)K;
			if (P.Label.IsEmpty() && !M.QuestId.IsNone()) P.Label = UDLQuestUILibrary::GetDisplayName(World, M.QuestId);
		}
		Pins.Add(P);
	}
	// map_icons_8dec: merchants, smiths, enchanters, crafters, stables, inns, ferries (uncovered towns only)
	if (UDLMapServicesSubsystem* Services = UDLMapServicesSubsystem::Get(World))
	{
		for (const FDLMapService& S : Services->GetServices())
		{
			if (!D->IsRevealedAt(S.Location)) continue;
			FPin P;
			P.MapM = D->WorldToMap(S.Location);
			P.Label = S.Label;
			P.Shape = 0;
			P.SizePx = 18.f;
			P.Color = UDLMapDataSubsystem::KindColor((uint8)S.Kind);
			P.Priority = 10;
			P.Kind = (uint8)S.Kind;
			P.bService = true;
			Pins.Add(P);
		}
	}
	// playtest_8dec_b: landmarks, vistas, passes, camps, villages, dungeons (DT_WorldLocations). Shown once discovered, or
	// once the ground they stand on is uncovered; secrets only once discovered. Shape 3 = landmark glyph, name at zoom.
	if (const UDLQuestDatabase* QDB = UDLQuestDatabase::Get(World))
	{
		const UDLExplorationComponent* Ex = PC ? UDLExplorationComponent::FindFor(PC->PlayerState.Get()) : nullptr;
		for (const FName& Id : QDB->GetAllLocationIds())
		{
			const FWorldLocationsRow* L = QDB->FindLocation(Id);
			if (!L) continue;
			FLinearColor Col; float Size = 11.f; int32 Prio = 8;
			if (!DLMapLevelsB::LandmarkStyle(L->Kind, Col, Size, Prio)) continue;
			const FVector At((double)L->UE_X_cm, (double)L->UE_Y_cm, (double)L->UE_Z_cm);
			const bool bFound = Ex && Ex->IsDiscovered(Id);
			if (!bFound && (L->Kind == FName(TEXT("Secret")) || !D->IsRevealedAt(At))) continue;
			FPin P;
			P.MapM = D->WorldToMap(At);
			P.Label = FText::FromString(L->LocationName);
			P.Shape = 3;
			P.SizePx = Size;
			P.Color = bFound ? Col : Col * FLinearColor(0.8f, 0.8f, 0.8f, 0.85f);
			P.Priority = Prio;
			Pins.Add(P);
		}
	}
	// Breaches, raids, marches, world bosses
	for (const FDLHUDMapMarker& M : UDLWorldEventsHUDComponent::GetMinimapMarkers(World))
	{
		FPin P;
		P.MapM = D->WorldToMap(M.Location);
		P.Shape = 2;
		P.SizePx = 18.f;
		P.Color = M.Color;
		P.Priority = 40;
		switch (M.Kind)
		{
		case EDLMinimapMarkerKind::Breach: P.Label = LOCTEXT("Breach", "Breach"); break;
		case EDLMinimapMarkerKind::Boss:   P.Label = LOCTEXT("Boss", "World boss"); break;
		default:                           P.Label = LOCTEXT("Event", "World event"); break;
		}
		Pins.Add(P);
	}
	// Party members (the rest of the world is not shown)
	PartyPins.Reset();
	if (APlayerState* MyPS = PC ? PC->PlayerState.Get() : nullptr)
	{
		for (APlayerState* PS : DLHUDAdapters::GetPartyOthers(MyPS))
		{
			const APawn* P2 = PS ? PS->GetPawn() : nullptr;
			if (!P2) continue;
			FPin P;
			P.MapM = D->WorldToMap(P2->GetActorLocation());
			P.Shape = 0;
			P.SizePx = 12.f;
			P.Color = UDLMapDataSubsystem::KindColor((uint8)EDLMinimapMarkerKind::PartyMember);
			P.Priority = 60;
			P.Label = FText::FromString(PS->GetPlayerName());
			PartyPins.Add(P);
		}
	}
	Pins.Append(PartyPins);
	Pins.Sort([](const FPin& A, const FPin& B) { return A.Priority < B.Priority; });
}

void SDLMapView::UpdateTiles(const FVector2D& SizePx)
{
	TilesToDraw.Reset();
	UDLMapDataSubsystem* D = GetData();
	if (!D || !D->HasBakedTiles())
	{
		return;
	}
	const UDLMapTileSet* T = D->GetTileSet();
	const int32 Level = FMath::Clamp(FMath::FloorToInt(FMath::Log2(FMath::Max(MetersPerPx / T->MetersPerTexelL0, 1.0))), 0, T->MaxLevel);
	const double TileM = T->TileMeters(Level);
	const int32 PerSide = T->TilesPerSide(Level);
	const FVector2D Half = SizePx * 0.5 * MetersPerPx;
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((Center.X - Half.X) / TileM));
	const int32 X1 = FMath::Min(PerSide - 1, FMath::FloorToInt((Center.X + Half.X) / TileM));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((Center.Y - Half.Y) / TileM));
	const int32 Y1 = FMath::Min(PerSide - 1, FMath::FloorToInt((Center.Y + Half.Y) / TileM));

	TSet<FIntVector> Wanted;
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1 && Wanted.Num() < MaxTilesInView; ++X)
		{
			const FIntVector Key(X, Y, Level);
			Wanted.Add(Key);
			TSharedPtr<FStreamableHandle>* H = TileHandles.Find(Key);
			if (!H)
			{
				H = &TileHandles.Add(Key, UAssetManager::GetStreamableManager().RequestAsyncLoad(T->TilePath(Level, X, Y), FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority));
			}
			UTexture2D* Tex = (H->IsValid() && (*H)->HasLoadCompleted()) ? Cast<UTexture2D>((*H)->GetLoadedAsset()) : nullptr;
			if (Tex)
			{
				FTileDraw Td;
				Td.TopLeftM = FVector2D(X * TileM, Y * TileM);
				Td.SizeM = TileM;
				Td.Tex = Tex;
				TilesToDraw.Add(Td);
			}
		}
	}
	// Free tiles that left the view (memory stays flat while you browse the map)
	for (auto It = TileHandles.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It.Key()))
		{
			if (It.Value().IsValid())
			{
				if (UTexture2D* Old = Cast<UTexture2D>(It.Value()->GetLoadedAsset())) Brushes.Remove(Old);
				It.Value()->ReleaseHandle();
			}
			It.RemoveCurrent();
		}
	}
}

void SDLMapView::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	const FVector2D SizePx(AllottedGeometry.GetLocalSize());
	if (SizePx.X > 1.0 && SizePx.Y > 1.0) LastSizePx = SizePx;
	if (UDLMapDataSubsystem* D = GetData()) D->Update();
	if (InCurrentTime >= NextGather)
	{
		NextGather = InCurrentTime + GatherSeconds;
		GatherPins();
	}
	if (!bCentredOnce && bHasHero)
	{
		bCentredOnce = true;
		Center = HeroMapM;
		MetersPerPx = 1200.0 / FMath::Max(1.0, LastSizePx.X);   // about 1.2 km across when first opened
	}
	ClampView(LastSizePx);
	UpdateTiles(LastSizePx);
}

// ------------------------------------------------------------------------------------------------ paint

int32 SDLMapView::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2D SizePx(G.GetLocalSize());
	UDLMapDataSubsystem* D = GetData();
	const FSlateBrush* White = DLRoyalSlate::White();
	auto Box = [&](int32 Layer, const FVector2D& TopLeft, const FVector2D& Size, const FSlateBrush* Brush, const FLinearColor& Tint)
	{
		if (Brush) FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(TopLeft))), Brush, ESlateDrawEffect::None, Tint);
	};

	// 0. Deep plum behind everything (outside the world, or tiles still streaming)
	Box(LayerId, FVector2D::ZeroVector, SizePx, White, FLinearColor(0.012f, 0.008f, 0.020f, 1.f));
	if (!D)
	{
		return LayerId + 1;
	}
	const double WorldM = D->GetWorldSizeMeters();
	const FVector2D WorldTL = MapToLocal(FVector2D::ZeroVector, SizePx);
	const FVector2D WorldPx(WorldM / MetersPerPx, WorldM / MetersPerPx);

	// 1. Ground: baked tiles, or the painted region overview (fog already applied in it)
	if (D->HasBakedTiles())
	{
		// The overview under the tiles fills gaps while tiles stream in
		Box(LayerId + 1, WorldTL, WorldPx, BrushFor(D->GetBaseTexture()), FLinearColor(1.f, 1.f, 1.f, 1.f));
		for (const FTileDraw& T : TilesToDraw)
		{
			const FVector2D TL = MapToLocal(T.TopLeftM, SizePx);
			const double S = T.SizeM / MetersPerPx + 1.0;   // +1 px hides seams
			Box(LayerId + 2, TL, FVector2D(S, S), BrushFor(T.Tex.Get()), FLinearColor::White);
		}
		Box(LayerId + 3, WorldTL, WorldPx, BrushFor(D->GetVeilTexture()), FLinearColor::White);
	}
	else
	{
		Box(LayerId + 1, WorldTL, WorldPx, BrushFor(D->GetBaseTexture()), FLinearColor::White);
	}
	// thin gold edge around the world
	{
		TArray<FVector2f> Edge = { FVector2f(WorldTL), FVector2f(WorldTL + FVector2D(WorldPx.X, 0)), FVector2f(WorldTL + WorldPx),
			FVector2f(WorldTL + FVector2D(0, WorldPx.Y)), FVector2f(WorldTL) };
		FSlateDrawElement::MakeLines(Out, LayerId + 4, G.ToPaintGeometry(), Edge, ESlateDrawEffect::None, DLRoyalSlate::Gold() * FLinearColor(1, 1, 1, 0.6f), true, 1.5f);
	}

	const int32 LabelLayer = LayerId + 5;
	// 2. Region names (zoomed out): only regions you have set foot in
	if (MetersPerPx > 3.0)
	{
		const FSlateFontInfo RegionFont = Outlined(DLRoyalSlate::TitleFont(MetersPerPx > 12.0 ? 13 : 16, 160), 1.f);
		const FSlateFontInfo LevelFont = Outlined(DLRoyalSlate::BodyFont(MetersPerPx > 12.0 ? 11 : 13, true), 1.f);
		const int32 HeroLevel = DLMapLevelsB::HeroLevelOf(LocalPlayer.Get());
		for (const FDLMapRegionLabel& R : D->GetRegionLabels())
		{
			if (R.LandCells <= 0) continue;
			const FVector2D P = MapToLocal(R.MapMeters, SizePx);
			if (P.X < -200 || P.Y < -50 || P.X > SizePx.X + 200 || P.Y > SizePx.Y + 50) continue;
			const bool bKnown = D->GetRegionUncovered(R.RegionId) > 0.f;
			if (bKnown)
			{
				DrawText(Out, LabelLayer, G, R.Name.ToString().ToUpper(), RegionFont, P, DLRoyalSlate::Parchment() * FLinearColor(1, 1, 1, 0.85f));
			}
			// Level band under the name; unexplored regions show only the band (no name), dimmer.
			if (const FIntPoint* Band = DLMapLevelsB::Bands().Find(R.RegionId))
			{
				const FString Txt = FText::Format(LOCTEXT("RegionLevels", "Lv {0}-{1}"), FText::AsNumber(Band->X), FText::AsNumber(Band->Y)).ToString();
				const FLinearColor C = DLMapLevelsB::ColourFor(*Band, HeroLevel) * FLinearColor(1, 1, 1, bKnown ? 0.95f : 0.6f);
				DrawText(Out, LabelLayer, G, Txt, LevelFont, bKnown ? P + FVector2D(0, RegionFont.Size + 8.0) : P, C);
			}
		}
	}

	// 3. Quest areas
	for (const FPin& P : Pins)
	{
		if (P.RadiusM <= 0.f) continue;
		const FVector2D C = MapToLocal(P.MapM, SizePx);
		const double Rpx = P.RadiusM / MetersPerPx;
		if (Rpx < 4.0) continue;
		TArray<FVector2f> Circle;
		for (int32 i = 0; i <= 40; ++i)
		{
			const double A = i / 40.0 * UE_DOUBLE_TWO_PI;
			Circle.Add(FVector2f(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rpx));
		}
		FSlateDrawElement::MakeLines(Out, LabelLayer, G.ToPaintGeometry(), Circle, ESlateDrawEffect::None, P.Color * FLinearColor(1, 1, 1, 0.8f), true, 2.f);
	}

	// 4. Markers
	const int32 PinLayer = LayerId + 6;
	const FSlateFontInfo TownFont = Outlined(DLRoyalSlate::TitleFont(12, 60), 1.f);
	for (int32 i = 0; i < Pins.Num(); ++i)
	{
		const FPin& P = Pins[i];
		const FVector2D C = MapToLocal(P.MapM, SizePx);
		if (C.X < -20 || C.Y < -20 || C.X > SizePx.X + 20 || C.Y > SizePx.Y + 20) continue;
		// map_icons_8dec: town services only at town scale (about 3.5 km across or closer), or they bury the map
		if (P.bService && MetersPerPx > 4.0) continue;
		UTexture2D* Tex = P.Shape == 1 ? D->GetDiamondTexture() : (P.Shape == 2 ? D->GetRingTexture() : D->GetDotTexture());
		UTexture2D* Icon = P.Kind != 255 ? D->GetKindIcon(P.Kind) : nullptr;
		const float S = P.SizePx * ((i == HoverPin || (P.WaystoneId == SelectedWaystone && !P.WaystoneId.IsNone())) ? 1.35f : 1.f);
		if (Icon)
		{
			// painted icons carry their own dark rim: no halo, a little larger than the dots they replace
			const float IS = FMath::Max(S * 1.6f, 18.f);
			Box(PinLayer + 1, C - FVector2D(IS * 0.5f), FVector2D(IS), BrushFor(Icon),
				UDLMapDataSubsystem::IsTintedIcon(P.Kind) ? P.Color : FLinearColor::White);
		}
		else if (P.Shape == 3)
		{
			// playtest_8dec_b landmark glyph: small gold-rimmed diamond on a dark halo, name below when zoomed in
			if (MetersPerPx > 16.0 && P.Priority < 12) continue;   // whole-world view: dungeons only
			Box(PinLayer, C - FVector2D(S * 0.7f), FVector2D(S * 1.4f), BrushFor(D->GetDotTexture()), FLinearColor(0, 0, 0, 0.6f));
			Box(PinLayer + 1, C - FVector2D(S * 0.5f), FVector2D(S), BrushFor(D->GetDiamondTexture()), P.Color);
			if (MetersPerPx < 6.0)
			{
				const FSlateFontInfo LmFont = Outlined(DLRoyalSlate::BodyFont(11, true), 1.f);
				DrawText(Out, PinLayer + 2, G, P.Label.ToString(), LmFont, C + FVector2D(0, S * 0.5f + 9.f), P.Color);
			}
		}
		else
		{
			// dark halo so markers read on any ground
			Box(PinLayer, C - FVector2D(S * 0.65f), FVector2D(S * 1.3f), BrushFor(D->GetDotTexture()), FLinearColor(0, 0, 0, 0.55f));
			Box(PinLayer + 1, C - FVector2D(S * 0.5f), FVector2D(S), BrushFor(Tex), P.Color);
		}
		if (P.bTracked)
		{
			Box(PinLayer + 1, C - FVector2D(S), FVector2D(S * 2.f), BrushFor(D->GetRingTexture()), P.Color * FLinearColor(1, 1, 1, 0.7f));
		}
		// Town names next to Waystones when close enough to read
		if (!P.WaystoneId.IsNone() && MetersPerPx < 14.0)
		{
			DrawText(Out, PinLayer + 2, G, P.Label.ToString(), TownFont, C + FVector2D(0, S * 0.5f + 10.f),
				P.bAttuned ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Parchment() * FLinearColor(1, 1, 1, 0.7f));
		}
	}

	// 5. The hero
	if (bHasHero)
	{
		const FVector2D C = MapToLocal(HeroMapM, SizePx);
		const float S = 22.f;
		Box(PinLayer + 3, C - FVector2D(S * 0.75f), FVector2D(S * 1.5f), BrushFor(D->GetDotTexture()), FLinearColor(0, 0, 0, 0.5f));
		// Arrow texture points to screen up (-Y); world yaw 0 = +X = screen right, so screen angle = yaw + 90.
		FSlateDrawElement::MakeRotatedBox(Out, PinLayer + 4, G.ToPaintGeometry(FVector2f(S, S), FSlateLayoutTransform(FVector2f(C - FVector2D(S * 0.5f)))),
			BrushFor(D->GetArrowTexture()), ESlateDrawEffect::None, FMath::DegreesToRadians(HeroYawDeg + 90.f), TOptional<FVector2f>(),
			FSlateDrawElement::RelativeToElement, DLRoyalSlate::GoldBright());
	}

	// 6. Hover label
	const int32 TipLayer = PinLayer + 6;
	if (Pins.IsValidIndex(HoverPin) && !Pins[HoverPin].Label.IsEmpty())
	{
		// playtest_8dec_b (Whitie 8 Dec "hovering is unreadable"): the label used the big Royal panel brush (22 px
		// corners, light fill at this height) with small parchment text. Now a dark, near-opaque plate with a thin gold
		// rim and a soft shadow; the name in bright gold, the Waystone hint on its own line below.
		const FPin& P = Pins[HoverPin];
		const FString Title = P.Label.ToString();
		FString Hint;
		if (!P.WaystoneId.IsNone())
		{
			Hint = P.bAttuned ? LOCTEXT("TipReturnB", "Double click: Return Spell").ToString() : LOCTEXT("TipNotAttunedB", "Not attuned").ToString();
		}
		static const FSlateRoundedBoxBrush TipBrush(FLinearColor(0.012f, 0.006f, 0.022f, 0.96f), 6.f, FLinearColor(0.70f, 0.50f, 0.18f, 1.f), 1.f);
		static const FSlateRoundedBoxBrush TipShadow(FLinearColor(0.f, 0.f, 0.f, 0.45f), 8.f);
		const FSlateFontInfo FT = Outlined(DLRoyalSlate::BodyFont(14, true), 1.f);
		const FSlateFontInfo FH = Outlined(DLRoyalSlate::BodyFont(12, false), 1.f);
		const FVector2D TS = TextSize(Title, FT);
		const FVector2D HS = Hint.IsEmpty() ? FVector2D::ZeroVector : TextSize(Hint, FH);
		const FVector2D Pad(12, 7);
		const FVector2D Sz(FMath::Max(TS.X, HS.X) + Pad.X * 2, TS.Y + (Hint.IsEmpty() ? 0.0 : HS.Y + 2.0) + Pad.Y * 2);
		FVector2D TL = HoverLocal + FVector2D(18, 14);
		TL.X = FMath::Clamp(TL.X, 4.0, FMath::Max(4.0, SizePx.X - Sz.X - 4));
		TL.Y = FMath::Clamp(TL.Y, 4.0, FMath::Max(4.0, SizePx.Y - Sz.Y - 4));
		Box(TipLayer, TL + FVector2D(2, 3), Sz, &TipShadow, FLinearColor::White);
		Box(TipLayer + 1, TL, Sz, &TipBrush, FLinearColor::White);
		FSlateDrawElement::MakeText(Out, TipLayer + 2, G.ToPaintGeometry(FVector2f(TS), FSlateLayoutTransform(FVector2f(TL + Pad))),
			Title, FT, ESlateDrawEffect::None, DLRoyalSlate::GoldBright());
		if (!Hint.IsEmpty())
		{
			const FLinearColor HintCol = P.bAttuned ? DLRoyalSlate::Parchment() : FLinearColor(0.85f, 0.55f, 0.45f, 1.f);
			FSlateDrawElement::MakeText(Out, TipLayer + 2, G.ToPaintGeometry(FVector2f(HS), FSlateLayoutTransform(FVector2f(TL + Pad + FVector2D(0, TS.Y + 2)))),
				Hint, FH, ESlateDrawEffect::None, HintCol);
		}
	}

	// 7. Scale bar (bottom left)
	{
		static const double Steps[] = { 10, 25, 50, 100, 250, 500, 1000, 2000, 5000 };
		double Meters = Steps[0];
		for (double St : Steps) { if (St / MetersPerPx <= 160.0) Meters = St; }
		const double Px = Meters / MetersPerPx;
		const FVector2D A(18, SizePx.Y - 22), B(18 + Px, SizePx.Y - 22);
		TArray<FVector2f> Bar = { FVector2f(A - FVector2D(0, 5)), FVector2f(A), FVector2f(B), FVector2f(B - FVector2D(0, 5)) };
		FSlateDrawElement::MakeLines(Out, TipLayer, G.ToPaintGeometry(), Bar, ESlateDrawEffect::None, DLRoyalSlate::Parchment(), true, 2.f);
		const FString L = Meters >= 1000 ? FString::Printf(TEXT("%g km"), Meters / 1000.0) : FString::Printf(TEXT("%d m"), int32(Meters));
		DrawText(Out, TipLayer, G, L, Outlined(DLRoyalSlate::BodyFont(11, true)), (A + B) * 0.5 - FVector2D(0, 14), DLRoyalSlate::Parchment());
	}
	return TipLayer + 2;
}

// ------------------------------------------------------------------------------------------------ input

int32 SDLMapView::FindPinAt(const FVector2D& Local, const FVector2D& SizePx) const
{
	int32 Best = INDEX_NONE;
	double BestD = 14.0 * 14.0;
	for (int32 i = Pins.Num() - 1; i >= 0; --i)
	{
		if (Pins[i].bService && MetersPerPx > 4.0) continue;   // map_icons_8dec: hidden when zoomed out
		if (Pins[i].Shape == 3 && MetersPerPx > 16.0 && Pins[i].Priority < 12) continue;   // playtest_8dec_b: hidden landmark
		const double D2 = FVector2D::DistSquared(MapToLocal(Pins[i].MapM, SizePx), Local);
		if (D2 < BestD) { BestD = D2; Best = i; }
	}
	return Best;
}

FReply SDLMapView::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D SizePx(MyGeometry.GetLocalSize());
	const FVector2D Local(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	const FVector2D Before = LocalToMap(Local, SizePx);
	MetersPerPx *= FMath::Pow(1.25, -MouseEvent.GetWheelDelta());
	ClampView(SizePx);
	// keep the point under the cursor where it was
	Center += Before - LocalToMap(Local, SizePx);
	ClampView(SizePx);
	return FReply::Handled();
}

FReply SDLMapView::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D Local(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		CenterOnHero();
		return FReply::Handled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bMouseDown = true;
		bDragging = false;
		MouseDownLocal = LastMouseLocal = Local;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SDLMapView::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bMouseDown) return FReply::Unhandled();
	bMouseDown = false;
	if (!bDragging)
	{
		const FVector2D SizePx(MyGeometry.GetLocalSize());
		const int32 Pin = FindPinAt(FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())), SizePx);
		if (Pins.IsValidIndex(Pin) && !Pins[Pin].WaystoneId.IsNone())
		{
			SelectedWaystone = Pins[Pin].WaystoneId;
			OnWaystone.ExecuteIfBound(SelectedWaystone, false);
		}
	}
	bDragging = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SDLMapView::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D SizePx(MyGeometry.GetLocalSize());
	const FVector2D Local(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	HoverLocal = Local;
	if (bMouseDown)
	{
		if (!bDragging && FVector2D::Distance(Local, MouseDownLocal) > 4.0) bDragging = true;
		if (bDragging)
		{
			Center -= (Local - LastMouseLocal) * MetersPerPx;
			ClampView(SizePx);
		}
		LastMouseLocal = Local;
		HoverPin = INDEX_NONE;
		return FReply::Handled();
	}
	HoverPin = FindPinAt(Local, SizePx);
	return FReply::Unhandled();
}

FReply SDLMapView::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	const FVector2D SizePx(MyGeometry.GetLocalSize());
	const int32 Pin = FindPinAt(FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())), SizePx);
	if (Pins.IsValidIndex(Pin) && !Pins[Pin].WaystoneId.IsNone())
	{
		SelectedWaystone = Pins[Pin].WaystoneId;
		OnWaystone.ExecuteIfBound(SelectedWaystone, true);
		return FReply::Handled();
	}
	// double click on open ground: zoom in there
	const FVector2D Local(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	Center = LocalToMap(Local, SizePx);
	MetersPerPx /= 2.0;
	ClampView(SizePx);
	return FReply::Handled();
}

void SDLMapView::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	HoverPin = INDEX_NONE;
	HoverLocal = FVector2D(-1.0, -1.0);
}

FCursorReply SDLMapView::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	if (bDragging) return FCursorReply::Cursor(EMouseCursor::GrabHandClosed);
	if (Pins.IsValidIndex(HoverPin)) return FCursorReply::Cursor(EMouseCursor::Hand);
	return FCursorReply::Cursor(EMouseCursor::GrabHand);
}

#undef LOCTEXT_NAMESPACE
