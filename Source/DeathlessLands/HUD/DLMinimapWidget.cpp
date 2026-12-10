// DeathlessLands - see header.

#include "HUD/DLMinimapWidget.h"
#include "HUD/DLHUDAdapters.h"
#include "Breach/DLWorldEventsHUDComponent.h"   // g7 R5: world-event markers
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/RetainerBox.h"
#include "Components/TextBlock.h"
#include "Engine/AssetManager.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"
#include "Characters/DLCharacterBase.h"
#include "Map/DLMapData.h"   // map_journal: tiles fallback, overview, fog veil, marker dots, zone name
#include "Map/DLMapServices.h"   // map_icons_8dec

#define LOCTEXT_NAMESPACE "DLHUDMinimap"

namespace DLMinimapPrivate
{
	static constexpr float MapHz = 30.f;          // pan/rotate; markers every 3rd tick (10 Hz)
	static constexpr int32 MaxTiles = 16;
	static constexpr int32 MaxMarkers = 48;
}

// ============================================================================= tile set

FSoftObjectPath UDLMapTileSet::TilePath(int32 Level, int32 X, int32 Y) const
{
	return FSoftObjectPath(FString::Format(*TilePathFormat, { Level, X, Y }));
}

// ============================================================================= markers

UDLMinimapMarkerComponent::UDLMinimapMarkerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UDLMinimapMarkerComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // markers are client-only UI data
	}
	if (UDLMinimapMarkerSubsystem* Sub = GetWorld()->GetSubsystem<UDLMinimapMarkerSubsystem>())
	{
		Sub->Register(this);
	}
}

void UDLMinimapMarkerComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		if (UDLMinimapMarkerSubsystem* Sub = World->GetSubsystem<UDLMinimapMarkerSubsystem>())
		{
			Sub->Unregister(this);
		}
	}
	Super::EndPlay(Reason);
}

// ============================================================================= widget

void UDLMinimapWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// map_journal: DA_MapTiles may not be baked yet. The map data subsystem then hands out a default tile set (same
	// 16 km frame) so markers, fog and coordinates still work, and BaseImage shows the painted region overview.
	if (UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(this))
	{
		TileSet = MapData->GetTileSet();
		bBakedTiles = MapData->HasBakedTiles();
	}
	else
	{
		TileSet = UDLHUDSettings::Get()->MapTiles.LoadSynchronous();
		bBakedTiles = TileSet != nullptr;
	}
	if (MapCanvas)
	{
		BaseImage = NewObject<UImage>(this);
		if (UCanvasPanelSlot* S = MapCanvas->AddChildToCanvas(BaseImage)) S->SetZOrder(-1);
		BaseImage->SetVisibility(ESlateVisibility::Collapsed);   // shown once the overview texture exists
		if (bBakedTiles && !FogMaterial)
		{
			VeilImage = NewObject<UImage>(this);
			if (UCanvasPanelSlot* S = MapCanvas->AddChildToCanvas(VeilImage)) S->SetZOrder(5);
			VeilImage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (MapRetainer)
	{
		// Redraw the masked map every Nth frame (30 Hz at 60 fps). Markers and tiles move at most that often anyway.
		MapRetainer->SetRenderingPhase(0, FMath::Max(1, UDLHUDSettings::Get()->MinimapRedrawEveryNFrames));
	}
	if (ZoomInButton) { ZoomInButton->OnClicked.AddUniqueDynamic(this, &UDLMinimapWidget::HandleZoomIn); }
	if (ZoomOutButton) { ZoomOutButton->OnClicked.AddUniqueDynamic(this, &UDLMinimapWidget::HandleZoomOut); }
	if (FogMaterial && MapCanvas)
	{
		// One quad covering the whole world, drawn over the tiles; the material darkens unexplored land.
		FogImage = NewObject<UImage>(this);
		FogMID = UMaterialInstanceDynamic::Create(FogMaterial, this);
		FogImage->SetBrushFromMaterial(FogMID);
		UCanvasPanelSlot* S = MapCanvas->AddChildToCanvas(FogImage);
		S->SetZOrder(5);
		HandleFogUpdated();
		DLHUDAdapters::BindFogUpdated(this, this, GET_FUNCTION_NAME_CHECKED(UDLMinimapWidget, HandleFogUpdated));
	}
}

void UDLMinimapWidget::HandleFogUpdated()
{
	UTexture2D* Fog = DLHUDAdapters::GetFogTexture(this);
	if (FogMID)
	{
		FogMID->SetTextureParameterValue(TEXT("FogMask"), Fog);
	}
	if (FogImage)
	{
		FogImage->SetVisibility(Fog ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UDLMinimapWidget::UpdateFog(const FVector2D& PlayerMap, float PxPerMeter)
{
	if (!FogImage || FogImage->GetVisibility() == ESlateVisibility::Collapsed)
	{
		return;
	}
	if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(FogImage->Slot))
	{
		const FVector2D Center(MapDiameter * 0.5f, MapDiameter * 0.5f);
		S->SetPosition(Center - PlayerMap * PxPerMeter);
		S->SetSize(FVector2D(TileSet->WorldSizeMeters * PxPerMeter));
	}
}

void UDLMinimapWidget::NativeDestruct()
{
	DLHUDAdapters::UnbindFogUpdated(this, this);
	FogImage = nullptr;
	FogMID = nullptr;
	BaseImage = nullptr;
	VeilImage = nullptr;
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(MapTimer); }
	for (TPair<FTileKey, TSharedPtr<FStreamableHandle>>& Pair : LoadedTiles)
	{
		if (Pair.Value.IsValid()) { Pair.Value->ReleaseHandle(); }
	}
	LoadedTiles.Reset();
	TileImages.Reset();
	MarkerImages.Reset();
	Super::NativeDestruct();
}

void UDLMinimapWidget::NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* /*ASC*/)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (Hero)
	{
		World->GetTimerManager().SetTimer(MapTimer, FTimerDelegate::CreateUObject(this, &UDLMinimapWidget::TickMap), 1.f / DLMinimapPrivate::MapHz, true);
	}
	else
	{
		World->GetTimerManager().ClearTimer(MapTimer);
	}
}

void UDLMinimapWidget::ApplyLayout(const FDLHUDElementLayout& Layout)
{
	Super::ApplyLayout(Layout);
	TickMap();
}

void UDLMinimapWidget::ZoomIn()
{
	if (UDLHUDSubsystem* H = GetHUD())
	{
		FDLHUDElementLayout L = CurrentLayout;
		L.Zoom = FMath::Min(L.Zoom * 1.5f, 4.f);
		H->SetLayout(Element, L, /*bSaveNow*/ true);
	}
}

void UDLMinimapWidget::ZoomOut()
{
	if (UDLHUDSubsystem* H = GetHUD())
	{
		FDLHUDElementLayout L = CurrentLayout;
		L.Zoom = FMath::Max(L.Zoom / 1.5f, 0.5f);
		H->SetLayout(Element, L, /*bSaveNow*/ true);
	}
}

void UDLMinimapWidget::HandleZoomIn() { ZoomIn(); }
void UDLMinimapWidget::HandleZoomOut() { ZoomOut(); }

void UDLMinimapWidget::SetZoneName(const FText& Name)
{
	if (ZoneText) { ZoneText->SetText(Name); }
}

float UDLMinimapWidget::GetViewYaw() const
{
	const APlayerController* PC = GetOwningPlayer();
	return PC ? PC->GetControlRotation().Yaw : 0.f;
}

void UDLMinimapWidget::TickMap()
{
	const APawn* Pawn = GetOwningPlayerPawn();
	if (!Pawn || !TileSet || !MapCanvas || !IsVisible())
	{
		return;
	}
	const FVector World = Pawn->GetActorLocation();
	const FVector2D PlayerMap = TileSet->WorldToMap(World);
	const float RadiusM = UDLHUDSettings::Get()->MinimapRadiusMeters / FMath::Max(CurrentLayout.Zoom, 0.1f);
	const float PxPerMeter = (MapDiameter * 0.5f) / RadiusM;

	// Pick the pyramid level whose texels are about one screen pixel
	const float MetersPerPx = 1.f / PxPerMeter;
	const int32 Level = FMath::Clamp(FMath::FloorToInt(FMath::Log2(FMath::Max(MetersPerPx / TileSet->MetersPerTexelL0, 1.f))), 0, TileSet->MaxLevel);

	// Rotation: map up = world -Y (north in the UE top view), so a heading of yaw Y points at screen angle Y + 90.
	// Rotating mode turns the map so your view always points up; north-up mode turns the arrow instead.
	const float Heading = GetViewYaw() + 90.f;
	const float Yaw = Heading;
	const float MapAngle = CurrentLayout.bRotateMap ? -Heading : 0.f;
	MapCanvas->SetRenderTransformAngle(MapAngle);
	if (PlayerArrow) { PlayerArrow->SetRenderTransformAngle(CurrentLayout.bRotateMap ? 0.f : Yaw); }
	if (NorthGem)
	{
		const float Rad = FMath::DegreesToRadians(MapAngle);
		NorthGem->SetRenderTranslation(FVector2D(FMath::Sin(Rad) * EdgeRadius, -FMath::Cos(Rad) * EdgeRadius));
	}

	UpdateOverview(PlayerMap, PxPerMeter);
	if (bBakedTiles)
	{
		UpdateTiles(PlayerMap, PxPerMeter, Level);
	}
	UpdateFog(PlayerMap, PxPerMeter);
	if (ZoneText && (TickCount % 30) == 0)
	{
		if (UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(this)) ZoneText->SetText(MapData->GetZoneNameAt(World));
	}
	if (bShowQuestMarkers && (TickCount % 15) == 0)
	{
		QuestMarkers = DLHUDAdapters::GetQuestMarkers(this); // 2 Hz
		QuestMarkers.Append(UDLWorldEventsHUDComponent::GetMinimapMarkers(this)); // g7 R5: Breaches, raids, marches, bosses
	}
	if ((TickCount++ % 3) == 0)
	{
		UpdateMarkers(World, PlayerMap, PxPerMeter, MapAngle);
		if (CoordText)
		{
			CoordText->SetText(FText::Format(LOCTEXT("Coord", "{0}, {1}"), FText::AsNumber(FMath::RoundToInt(PlayerMap.X)), FText::AsNumber(FMath::RoundToInt(PlayerMap.Y))));
		}
	}
}

void UDLMinimapWidget::UpdateOverview(const FVector2D& PlayerMap, float PxPerMeter)
{
	UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(this);
	if (!MapData) return;
	MapData->Update();   // fog -> overview / veil textures, at most once a second
	const FVector2D Center(MapDiameter * 0.5f, MapDiameter * 0.5f);
	const FVector2D Pos = Center - PlayerMap * PxPerMeter;
	const FVector2D Size(TileSet->WorldSizeMeters * PxPerMeter);
	auto Place = [&](UImage* Img, UTexture2D* Tex)
	{
		if (!Img) return;
		if (!Tex) { Img->SetVisibility(ESlateVisibility::Collapsed); return; }
		if (Img->GetBrush().GetResourceObject() != Tex) Img->SetBrushFromTexture(Tex, false);
		if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Img->Slot)) { S->SetPosition(Pos); S->SetSize(Size); }
		Img->SetVisibility(ESlateVisibility::HitTestInvisible);
	};
	Place(BaseImage, MapData->GetBaseTexture());
	Place(VeilImage, VeilImage ? MapData->GetVeilTexture() : nullptr);
}

void UDLMinimapWidget::UpdateTiles(const FVector2D& PlayerMap, float PxPerMeter, int32 Level)
{
	const float TileM = TileSet->TileMeters(Level);
	const int32 PerSide = TileSet->TilesPerSide(Level);
	// Cover the rotated square: half-diagonal of the view in metres
	const float ReachM = (MapDiameter * 0.5f / PxPerMeter) * 1.42f;
	const int32 X0 = FMath::Max(0, FMath::FloorToInt((PlayerMap.X - ReachM) / TileM));
	const int32 X1 = FMath::Min(PerSide - 1, FMath::FloorToInt((PlayerMap.X + ReachM) / TileM));
	const int32 Y0 = FMath::Max(0, FMath::FloorToInt((PlayerMap.Y - ReachM) / TileM));
	const int32 Y1 = FMath::Min(PerSide - 1, FMath::FloorToInt((PlayerMap.Y + ReachM) / TileM));

	TSet<FTileKey> Wanted;
	int32 Used = 0;
	const FVector2D Center(MapDiameter * 0.5f, MapDiameter * 0.5f);
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1 && Used < DLMinimapPrivate::MaxTiles; ++X)
		{
			const FTileKey Key{ Level, X, Y };
			Wanted.Add(Key);
			TSharedPtr<FStreamableHandle>* Handle = LoadedTiles.Find(Key);
			if (!Handle)
			{
				Handle = &LoadedTiles.Add(Key, UAssetManager::GetStreamableManager().RequestAsyncLoad(TileSet->TilePath(Level, X, Y), FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority));
			}
			UTexture2D* Tex = (Handle->IsValid() && (*Handle)->HasLoadCompleted()) ? Cast<UTexture2D>((*Handle)->GetLoadedAsset()) : nullptr;
			if (!Tex)
			{
				continue; // still streaming: the dark map background shows meanwhile
			}
			if (!TileImages.IsValidIndex(Used))
			{
				UImage* Img = NewObject<UImage>(this);
				UCanvasPanelSlot* S = MapCanvas->AddChildToCanvas(Img);
				S->SetZOrder(0);
				TileImages.Add(Img);
			}
			UImage* Img = TileImages[Used++];
			if (Img->GetBrush().GetResourceObject() != Tex)
			{
				Img->SetBrushFromTexture(Tex, false);
			}
			const float SizePx = TileM * PxPerMeter;
			const FVector2D TopLeft = Center + (FVector2D(X * TileM, Y * TileM) - PlayerMap) * PxPerMeter;
			if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Img->Slot))
			{
				S->SetPosition(TopLeft);
				S->SetSize(FVector2D(SizePx + 1.f, SizePx + 1.f)); // +1 hides seams
			}
			Img->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}
	for (int32 i = Used; i < TileImages.Num(); ++i)
	{
		TileImages[i]->SetVisibility(ESlateVisibility::Collapsed);
	}
	// Release tiles that left the view (memory rule: nothing piles up while you travel)
	for (auto It = LoadedTiles.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It.Key()))
		{
			if (It.Value().IsValid()) { It.Value()->ReleaseHandle(); }
			It.RemoveCurrent();
		}
	}
}

void UDLMinimapWidget::UpdateMarkers(const FVector& PlayerWorld, const FVector2D& PlayerMap, float PxPerMeter, float MapYawDeg)
{
	const UWorld* World = GetWorld();
	const UDLMinimapMarkerSubsystem* Sub = World ? World->GetSubsystem<UDLMinimapMarkerSubsystem>() : nullptr;
	const APawn* MyPawn = GetOwningPlayerPawn();
	const float RadiusPx = MapDiameter * 0.5f - 8.f;
	const FVector2D Center(MapDiameter * 0.5f, MapDiameter * 0.5f);

	struct FItem
	{
		EDLMinimapMarkerKind Kind;
		const TSoftObjectPtr<UTexture2D>* Icon;   // null = default icon for the kind
		FLinearColor Color;
		float Size;
		int32 Priority;
		float Angle;                              // local angle inside the turning canvas
		FVector2D Pos;
		bool bEdge;
	};
	TArray<FItem> Items;

	// Place a marker; false if it is outside the map and should not stick to the edge.
	auto Place = [&](const FVector& Where, bool bClamp, FVector2D& OutPos, bool& bOutEdge) -> bool
	{
		FVector2D Offset = (TileSet->WorldToMap(Where) - PlayerMap) * PxPerMeter;
		bOutEdge = false;
		// Markers live inside the turning canvas, so the radius test on the unrotated offset is exact
		if (Offset.Size() > RadiusPx)
		{
			if (!bClamp) { return false; }
			Offset = Offset.GetSafeNormal() * RadiusPx;
			bOutEdge = true;
		}
		OutPos = Center + Offset;
		return true;
	};

	if (Sub)
	{
		// Hero markers (Kind PartyMember) are shown only for your party, alliance members as AllianceMember;
		// other players' heroes are not drawn.
		const APlayerController* OwningPC = GetOwningPlayer();
		APlayerState* MyPS = OwningPC ? OwningPC->PlayerState.Get() : nullptr;
		const TArray<APlayerState*> PartyOthers = DLHUDAdapters::GetPartyOthers(MyPS);
		TSet<const APlayerState*> AllianceOthers;
		for (const TArray<APlayerState*>& OtherParty : DLHUDAdapters::GetAllianceOtherParties(MyPS))
		{
			for (const APlayerState* AllyPS : OtherParty)
			{
				AllianceOthers.Add(AllyPS);
			}
		}
		for (const TWeakObjectPtr<UDLMinimapMarkerComponent>& Weak : Sub->GetMarkers())
		{
			const UDLMinimapMarkerComponent* M = Weak.Get();
			const AActor* Owner = M ? M->GetOwner() : nullptr;
			if (!Owner || Owner == MyPawn || Owner->IsHidden())
			{
				continue;
			}
			if (const ADLCharacterBase* MarkedChar = Cast<ADLCharacterBase>(Owner))
			{
				if (MarkedChar->IsDead())
				{
					continue; // no elite/boss marker on a corpse
				}
			}
			EDLMinimapMarkerKind Kind = M->Kind;
			bool bClamp = M->bClampToEdge;
			if (Kind == EDLMinimapMarkerKind::PartyMember)
			{
				const APawn* OwnerPawn = Cast<APawn>(Owner);
				const APlayerState* OwnerPS = OwnerPawn ? OwnerPawn->GetPlayerState() : nullptr;
				if (OwnerPS && PartyOthers.Contains(OwnerPS))
				{
					// party member: keep the marker's own settings
				}
				else if (OwnerPS && AllianceOthers.Contains(OwnerPS))
				{
					Kind = EDLMinimapMarkerKind::AllianceMember;
					bClamp = false;
				}
				else
				{
					continue; // not grouped with you (or no PlayerState yet)
				}
			}
			const FVector OW = Owner->GetActorLocation();
			if (M->MaxDistanceMeters > 0.f && FVector::Dist2D(OW, PlayerWorld) > M->MaxDistanceMeters * 100.f)
			{
				continue;
			}
			FItem It{ Kind, M->Icon.IsNull() ? nullptr : &M->Icon, M->Color, M->IconSize, M->Priority,
				M->bRotateWithActor ? Owner->GetActorRotation().Yaw + 90.f : -MapYawDeg, FVector2D::ZeroVector, false };
			if (Place(OW, bClamp, It.Pos, It.bEdge))
			{
				Items.Add(It);
			}
		}
	}
	for (const FDLHUDMapMarker& Q : QuestMarkers)
	{
		// Tracked objectives stick to the edge so you always know which way to go
		FItem It{ Q.Kind, nullptr, Q.Color, Q.bTracked ? 20.f : 16.f, Q.bTracked ? 50 : 20, -MapYawDeg, FVector2D::ZeroVector, false };
		if (UDLMapServicesSubsystem::IsServiceKind(Q.Kind))
		{
			It.Size = 15.f;     // map_icons_8dec: town services under quest icons
			It.Priority = 10;
		}
		if (Place(Q.Location, Q.bTracked, It.Pos, It.bEdge))
		{
			Items.Add(It);
		}
	}

	Items.Sort([](const FItem& A, const FItem& B) { return A.Priority < B.Priority; }); // high priority drawn last = on top
	if (Items.Num() > DLMinimapPrivate::MaxMarkers)
	{
		Items.RemoveAt(0, Items.Num() - DLMinimapPrivate::MaxMarkers);
	}

	int32 Drawn = 0;
	for (const FItem& It : Items)
	{
		// Marker's own icon, else the default for its kind. Both are tiny shared textures, loaded once.
		UTexture2D* Tex = It.Icon ? It.Icon->LoadSynchronous() : nullptr;
		if (!Tex)
		{
			const TSoftObjectPtr<UTexture2D>* Def = DefaultIcons.Find(It.Kind);
			Tex = Def ? Def->LoadSynchronous() : nullptr;
		}
		FLinearColor Tint = It.Color;
		if (!Tex)
		{
			// map_icons_8dec: painted icon for the kind (/Game/UI/Map/Icons). Own colours unless it is a tinted kind.
			UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(this);
			Tex = MapData ? MapData->GetKindIcon((uint8)It.Kind) : nullptr;
			if (Tex && !UDLMapDataSubsystem::IsTintedIcon((uint8)It.Kind)) Tint = FLinearColor::White;
		}
		if (!Tex)
		{
			// map_journal: WBP_Minimap has no DefaultIcons yet: a round dot in the kind's colour instead of nothing
			UDLMapDataSubsystem* MapData = UDLMapDataSubsystem::Get(this);
			Tex = MapData ? MapData->GetDotTexture() : nullptr;
			if (Tint.Equals(FLinearColor::White)) Tint = UDLMapDataSubsystem::KindColor((uint8)It.Kind);
		}
		if (!Tex)
		{
			continue;
		}
		const int32 i = Drawn++;
		if (!MarkerImages.IsValidIndex(i))
		{
			UImage* NewImg = NewObject<UImage>(this);
			UCanvasPanelSlot* S = MapCanvas->AddChildToCanvas(NewImg);
			S->SetZOrder(10 + i);
			S->SetAlignment(FVector2D(0.5, 0.5));
			MarkerImages.Add(NewImg);
		}
		UImage* Img = MarkerImages[i];
		if (Img->GetBrush().GetResourceObject() != Tex)
		{
			Img->SetBrushFromTexture(Tex, false);
		}
		Img->SetColorAndOpacity(It.bEdge ? Tint * FLinearColor(1, 1, 1, 0.8f) : Tint);
		if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(Img->Slot))
		{
			S->SetPosition(It.Pos);
			S->SetSize(FVector2D(It.Size, It.Size));
		}
		Img->SetRenderTransformAngle(It.Angle);
		Img->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	for (int32 i = Drawn; i < MarkerImages.Num(); ++i)
	{
		MarkerImages[i]->SetVisibility(ESlateVisibility::Collapsed);
	}
}

#undef LOCTEXT_NAMESPACE
