#include "FarView/DLFarViewSubsystem.h"

#include "FarView/DLFarViewSettings.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/DrawElements.h"
#include "Scalability.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"
#include "UObject/UObjectIterator.h"
#include "Components/SceneComponent.h"
#include "UI/DLRoyalSlateStyle.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLFarView, Log, All);

namespace DLFarViewPrivate
{
	static TAutoConsoleVariable<int32> CVarFarViewEnable(TEXT("dl.FarView.Enable"), 1,
		TEXT("Far views on the client: 1 = tier LODs + haze + Breach beacons + vista names, 0 = off (engine/map values stay)."));
	static TAutoConsoleVariable<int32> CVarFarViewTierCVars(TEXT("dl.FarView.TierCVars"), 1,
		TEXT("1 = set landscape/static-mesh LOD distances per graphics tier. Render tools (trailer, menu flyover) set 0."));

	static const FName FogTag(TEXT("DL.Fog"));
	static const TCHAR* TierNames[] = { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V"), TEXT("S"), TEXT("SS") };

	static void SetCVarIfDifferent(const TCHAR* Name, float Value)
	{
		static TSet<FString> Missing;
		IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
		if (!V)
		{
			if (!Missing.Contains(Name))
			{
				Missing.Add(Name);
				UE_LOG(LogDLFarView, Warning, TEXT("[FarView] CVar %s does not exist in this engine; skipped."), Name);
			}
			return;
		}
		if (!FMath::IsNearlyEqual(V->GetFloat(), Value, 0.001f))
		{
			V->Set(Value, ECVF_SetByCode);
		}
	}

	static FText DistanceText(double Cm)
	{
		FNumberFormattingOptions O;
		O.MinimumFractionalDigits = 1;
		O.MaximumFractionalDigits = 1;
		return FText::Format(NSLOCTEXT("DLFarView", "DistanceKm", "{0} km"), FText::AsNumber(Cm / 100000.0, &O));
	}
}

// ------------------------------------------------------------------------------------------------ labels overlay

struct FDLFarLabel
{
	FString Text;
	FVector World = FVector::ZeroVector;
	double DistCm = 0.0;
	bool bBreach = false;
};

/** Paints names over far places, projected every frame. Leaf widget: no layout cost, hit-test invisible. */
class SDLFarViewLabels : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDLFarViewLabels) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, APlayerController* InPC)
	{
		WeakPC = InPC;
		SetVisibility(EVisibility::HitTestInvisible);
	}

	void SetContent(const FString& InTitle, TArray<FDLFarLabel>&& InLabels, double InStart, double InEnd)
	{
		Title = InTitle;
		Items = MoveTemp(InLabels);
		Start = InStart;
		End = InEnd;
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Clip, FSlateWindowElementList& Out,
		int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		APlayerController* PC = WeakPC.Get();
		if (!PC || !FSlateApplication::IsInitialized())
		{
			return LayerId;
		}
		const double Now = FPlatformTime::Seconds();
		const float FadeIn = FMath::Clamp(float((Now - Start) / 0.8), 0.f, 1.f);
		const float FadeOut = FMath::Clamp(float((End - Now) / 1.5), 0.f, 1.f);
		const float Alpha = FMath::Min(FadeIn, FadeOut);
		if (Alpha <= 0.f)
		{
			return LayerId;
		}
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float Scale = Geo.Scale > 0.f ? Geo.Scale : 1.f;
		const FVector2f Size = FVector2f(Geo.GetLocalSize());

		FSlateFontInfo TitleFont = DLRoyalSlate::DefaultFontStyle("Bold", 26);
		TitleFont.OutlineSettings.OutlineSize = 2;
		FSlateFontInfo NameFont = DLRoyalSlate::DefaultFontStyle("Bold", 15);
		NameFont.OutlineSettings.OutlineSize = 2;
		FSlateFontInfo DistFont = DLRoyalSlate::DefaultFontStyle("Regular", 12);
		DistFont.OutlineSettings.OutlineSize = 1;
		const FLinearColor Parchment(0.96f, 0.88f, 0.70f, Alpha);
		const FLinearColor Gold(1.00f, 0.80f, 0.42f, Alpha);
		const FLinearColor Ember(1.00f, 0.45f, 0.30f, Alpha);

		auto PaintText = [&](const FString& S, const FSlateFontInfo& F, FVector2f Centre, const FLinearColor& C)
		{
			const FVector2f M = FVector2f(Measure->Measure(S, F));
			Out.PushClip(FSlateClippingZone(Geo));
			FSlateDrawElement::MakeText(Out, LayerId + 1,
				Geo.ToPaintGeometry(M, FSlateLayoutTransform(Centre - M * 0.5f)), S, F, ESlateDrawEffect::None, C);
			Out.PopClip();
		};

		if (!Title.IsEmpty())
		{
			PaintText(Title, TitleFont, FVector2f(Size.X * 0.5f, Size.Y * 0.16f), Gold);
		}

		TArray<FVector2f> Placed;
		int32 Shown = 0;
		for (const FDLFarLabel& L : Items)
		{
			if (Shown >= 14)
			{
				break;
			}
			FVector2D Screen;
			if (!PC->ProjectWorldLocationToScreen(L.World, Screen, false))
			{
				continue;
			}
			const FVector2f P = FVector2f(Screen) / Scale;
			if (P.X < 40.f || P.X > Size.X - 40.f || P.Y < Size.Y * 0.22f || P.Y > Size.Y - 60.f)
			{
				continue;
			}
			bool bOverlap = false;
			for (const FVector2f& Q : Placed)
			{
				if (FMath::Abs(Q.X - P.X) < 150.f && FMath::Abs(Q.Y - P.Y) < 34.f)
				{
					bOverlap = true;
					break;
				}
			}
			if (bOverlap)
			{
				continue;
			}
			Placed.Add(P);
			++Shown;
			// a thin tick from the name down to the place
			TArray<FVector2f> Line = { P + FVector2f(0.f, -3.f), P + FVector2f(0.f, -14.f) };
			FSlateDrawElement::MakeLines(Out, LayerId, Geo.ToPaintGeometry(), Line, ESlateDrawEffect::None,
				FLinearColor(1.f, 0.85f, 0.5f, 0.7f * Alpha), true, 1.5f);
			PaintText(L.Text, NameFont, P + FVector2f(0.f, -40.f), L.bBreach ? Ember : Parchment);
			PaintText(DLFarViewPrivate::DistanceText(L.DistCm).ToString(), DistFont, P + FVector2f(0.f, -24.f), Parchment);
		}
		return LayerId + 1;
	}

private:
	TWeakObjectPtr<APlayerController> WeakPC;
	FString Title;
	TArray<FDLFarLabel> Items;
	double Start = 0.0;
	double End = 0.0;
};

// ------------------------------------------------------------------------------------------------ subsystem

UDLFarViewSubsystem* UDLFarViewSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UDLFarViewSubsystem>() : nullptr;
}

bool UDLFarViewSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (IsRunningDedicatedServer() || !Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLFarViewSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	SlowTimer = 0.f;
	BeaconTimer = 0.5f;
	AppliedTier = -2;
}

void UDLFarViewSubsystem::Deinitialize()
{
	RemoveLabels();
	// The beacon actor is transient and goes away with the world.
	BeaconActor.Reset();
	BeaconISM.Reset();
	Super::Deinitialize();
}

TStatId UDLFarViewSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLFarViewSubsystem, STATGROUP_Tickables);
}

int32 UDLFarViewSubsystem::ViewDistanceTier() const
{
	return FMath::Clamp(Scalability::GetQualityLevels().ViewDistanceQuality, 0, 4);
}

void UDLFarViewSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay() || DLFarViewPrivate::CVarFarViewEnable.GetValueOnGameThread() == 0)
	{
		if (BeaconISM.IsValid() && BeaconCount > 0)
		{
			BeaconISM->ClearInstances();
			BeaconCount = 0;
			BeaconHash = 0;
		}
		RemoveLabels();
		return;
	}
	SlowTimer -= DeltaTime;
	if (SlowTimer <= 0.f)
	{
		SlowTimer = 2.f;
		ApplyTier();
		ApplyHaze();
	}
	BeaconTimer -= DeltaTime;
	if (BeaconTimer <= 0.f)
	{
		BeaconTimer = 1.f;
		UpdateBeacons();
	}
	UpdateVistas(DeltaTime);
}

void UDLFarViewSubsystem::ApplyTier()
{
	if (DLFarViewPrivate::CVarFarViewTierCVars.GetValueOnGameThread() == 0)
	{
		return;
	}
	const int32 TierIdx = ViewDistanceTier();
	const FDLFarViewTier& T = UDLFarViewSettings::Get()->TierFor(TierIdx);
	DLFarViewPrivate::SetCVarIfDifferent(TEXT("r.LandscapeLODDistributionScale"), T.LandscapeLODDistribution);
	DLFarViewPrivate::SetCVarIfDifferent(TEXT("r.LandscapeLOD0DistributionScale"), T.LandscapeLOD0Distribution);
	DLFarViewPrivate::SetCVarIfDifferent(TEXT("r.StaticMeshLODDistanceScale"), T.StaticMeshLODDistanceScale);
	if (TierIdx != AppliedTier)
	{
		AppliedTier = TierIdx;
		UE_LOG(LogDLFarView, Log, TEXT("[FarView] tier %d: landscape LOD %.2f / LOD0 %.2f, mesh LOD %.2f, beacons %.0f m, names %.0f m"),
			TierIdx, T.LandscapeLODDistribution, T.LandscapeLOD0Distribution, T.StaticMeshLODDistanceScale, T.BeaconMaxDistanceM, T.LabelMaxDistanceM);
		// beacon fade distances follow the tier
		BeaconHash = 0;
	}
}

void UDLFarViewSubsystem::ApplyHaze()
{
	const UDLFarViewSettings* S = UDLFarViewSettings::Get();
	if (!S->bApplyHaze)
	{
		return;
	}
	UWorld* World = GetWorld();
	UExponentialHeightFogComponent* Fog = nullptr;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		Fog = It->GetComponent();
		if (It->ActorHasTag(DLFarViewPrivate::FogTag))
		{
			break;
		}
	}
	if (Fog)
	{
		if (S->bOverrideFogMaxOpacity && !FMath::IsNearlyEqual(Fog->FogMaxOpacity, S->FogMaxOpacity, 0.001f))
		{
			Fog->SetFogMaxOpacity(S->FogMaxOpacity);
		}
		const float StartCm = S->FogStartDistanceM * 100.f;
		if (S->bOverrideFogStartDistance && !FMath::IsNearlyEqual(Fog->StartDistance, StartCm, 1.f))
		{
			Fog->SetStartDistance(StartCm);
		}
		if (S->bOverrideFogHeightFalloff && !FMath::IsNearlyEqual(Fog->FogHeightFalloff, S->FogHeightFalloff, 0.0005f))
		{
			Fog->SetFogHeightFalloff(S->FogHeightFalloff);
		}
	}
	USkyAtmosphereComponent* Sky = nullptr;
	for (TObjectIterator<USkyAtmosphereComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && !It->IsTemplate())
		{
			Sky = *It;
			break;
		}
	}
	if (Sky && S->bOverrideAerialPerspective && !FMath::IsNearlyEqual(Sky->AerialPespectiveViewDistanceScale, S->AerialPerspectiveViewDistanceScale, 0.001f))
	{
		Sky->SetAerialPespectiveViewDistanceScale(S->AerialPerspectiveViewDistanceScale);
	}
	if (!bHazeLogged)
	{
		bHazeLogged = true;
		UE_LOG(LogDLFarView, Log, TEXT("[FarView] haze: fog %s (max opacity %.2f, start %.0f m, falloff %.3f), sky atmosphere %s (aerial scale %.2f)"),
			Fog ? TEXT("found") : TEXT("NONE"), Fog ? Fog->FogMaxOpacity : 0.f, Fog ? Fog->StartDistance / 100.f : 0.f,
			Fog ? Fog->FogHeightFalloff : 0.f, Sky ? TEXT("found") : TEXT("NONE"), Sky ? Sky->AerialPespectiveViewDistanceScale : 0.f);
	}
}

void UDLFarViewSubsystem::UpdateBeacons()
{
	UWorld* World = GetWorld();
	const UDLFarViewSettings* S = UDLFarViewSettings::Get();
	const FDLFarViewTier& T = S->TierFor(ViewDistanceTier());
	const UDLWorldEventsComponent* Events = UDLWorldEventsComponent::GetWorldEvents(World);

	// Which Breaches are open on the map right now (same list as the map markers).
	uint32 Hash = 0x5eed;
	TArray<const FDLWorldEventMarker*> Open;
	if (Events && T.BeaconMaxDistanceM > 0.f)
	{
		for (const FDLWorldEventMarker& M : Events->GetMarkers())
		{
			if (M.Kind != EDLWorldEventKind::Breach || !M.bShowOnMap)
			{
				continue;
			}
			Open.Add(&M);
			Hash = HashCombine(Hash, GetTypeHash(M.Id));
			Hash = HashCombine(Hash, GetTypeHash((uint8)M.Tier));
			Hash = HashCombine(Hash, GetTypeHash(FIntVector(FVector(M.Location) / 100.0)));
		}
	}
	if (Hash == BeaconHash)
	{
		return;
	}
	BeaconHash = Hash;

	if (!bBeaconAssetsTried)
	{
		bBeaconAssetsTried = true;
		UMaterialInterface* Mat = Cast<UMaterialInterface>(S->BeaconMaterial.TryLoad());
		UStaticMesh* Mesh = Cast<UStaticMesh>(S->BeaconMesh.TryLoad());
		if (!Mat || !Mesh)
		{
			UE_LOG(LogDLFarView, Warning, TEXT("[FarView] Breach beacons off: %s%s missing (run Tools/far_views/make_far_view_assets.py)."),
				Mat ? TEXT("") : *S->BeaconMaterial.ToString(), Mesh ? TEXT("") : *S->BeaconMesh.ToString());
			return;
		}
		FActorSpawnParameters P;
		P.ObjectFlags |= RF_Transient;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* A = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
		if (!A)
		{
			return;
		}
		A->SetReplicates(false);
		USceneComponent* Root = NewObject<USceneComponent>(A, TEXT("Root"));
		A->SetRootComponent(Root);
		Root->RegisterComponent();
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(A, TEXT("FarBeacons"));
		ISM->SetupAttachment(Root);
		ISM->SetStaticMesh(Mesh);
		ISM->NumCustomDataFloats = 4;
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->SetAffectDynamicIndirectLighting(false);
		ISM->SetReceivesDecals(false);
		ISM->bVisibleInRayTracing = false;
		ISM->SetTranslucentSortPriority(-10);
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, ISM);
		ISM->SetMaterial(0, MID ? static_cast<UMaterialInterface*>(MID) : Mat);
		ISM->RegisterComponent();
		BeaconActor = A;
		BeaconISM = ISM;
		bBeaconAssetsOk = true;
	}
	UInstancedStaticMeshComponent* ISM = BeaconISM.Get();
	if (!bBeaconAssetsOk || !ISM)
	{
		return;
	}
	if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(ISM->GetMaterial(0)))
	{
		MID->SetScalarParameterValue(TEXT("NearFadeM"), S->BeaconNearFadeM);
		MID->SetScalarParameterValue(TEXT("FarFadeM"), T.BeaconMaxDistanceM);
		MID->SetScalarParameterValue(TEXT("Intensity"), S->BeaconIntensity);
	}
	ISM->SetCullDistances(0, FMath::RoundToInt(T.BeaconMaxDistanceM * 100.f));
	ISM->ClearInstances();
	for (const FDLWorldEventMarker* M : Open)
	{
		const int32 TierIdx = FMath::Clamp((int32)M->Tier, 0, 6);
		const float HeightM = S->BeaconHeightM.IsValidIndex(TierIdx) ? S->BeaconHeightM[TierIdx] : 300.f;
		const FLinearColor C = S->BeaconColour.IsValidIndex(TierIdx) ? S->BeaconColour[TierIdx] : FLinearColor(1.f, 0.5f, 0.3f);
		// Engine cylinder: 100 cm tall, 100 cm wide, pivot in the middle.
		const FVector Base = FVector(M->Location);
		const FTransform X(FQuat::Identity, Base + FVector(0, 0, HeightM * 50.f), FVector(S->BeaconWidthM, S->BeaconWidthM, HeightM));
		const int32 I = ISM->AddInstance(X, true);
		ISM->SetCustomDataValue(I, 0, C.R, false);
		ISM->SetCustomDataValue(I, 1, C.G, false);
		ISM->SetCustomDataValue(I, 2, C.B, false);
		ISM->SetCustomDataValue(I, 3, (float)TierIdx, false);
	}
	ISM->MarkRenderStateDirty();
	BeaconCount = Open.Num();
}

void UDLFarViewSubsystem::UpdateVistas(float DeltaTime)
{
	UWorld* World = GetWorld();
	const double Now = FPlatformTime::Seconds();
	if (Labels.IsValid() && Now > LabelsUntil)
	{
		RemoveLabels();
	}
	APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn || !PC->IsLocalController())
	{
		return;
	}
	const FVector P = Pawn->GetActorLocation();
	const UDLFarViewSettings* S = UDLFarViewSettings::Get();
	FName Here = NAME_None;
	FString HereName;
	for (const FDLVistaPoint& V : S->Vistas)
	{
		const double Dist2D = FVector::Dist2D(P, V.Location);
		if (Dist2D > 30000.0)
		{
			continue;
		}
		// The real ground under the vista, traced once (towns were reshaped after the design data was made).
		float* GroundZ = VistaGroundZ.Find(V.Id);
		if (!GroundZ)
		{
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(DLFarViewGround), false);
			Q.AddIgnoredActor(Pawn);
			const FVector A(V.Location.X, V.Location.Y, V.Location.Z + 60000.0);
			const FVector B(V.Location.X, V.Location.Y, V.Location.Z - 60000.0);
			// Landscape only: trace and keep the lowest landscape-like hit (towers would give their top).
			float Z = (float)V.Location.Z;
			if (World->LineTraceSingleByChannel(Hit, A, B, ECC_WorldStatic, Q))
			{
				Z = (float)Hit.ImpactPoint.Z;
				if (V.HeightM > 0.f && Hit.ImpactPoint.Z > V.Location.Z + V.HeightM * 50.0)
				{
					Z = (float)V.Location.Z;     // hit the tower itself: keep the design ground
				}
			}
			GroundZ = &VistaGroundZ.Add(V.Id, Z);
		}
		if (Dist2D > V.RadiusM * 100.0)
		{
			continue;
		}
		const double Need = *GroundZ + V.HeightM * 70.0 - 300.0;
		if (P.Z < Need)
		{
			continue;
		}
		Here = V.Id;
		HereName = V.Name;
		break;
	}
	if (Here == CurrentVista)
	{
		return;
	}
	CurrentVista = Here;
	if (Here.IsNone())
	{
		return;
	}
	const double* Until = VistaCooldownUntil.Find(Here);
	if (Until && Now < *Until)
	{
		return;
	}
	VistaCooldownUntil.Add(Here, Now + S->VistaCooldownSeconds);
	ShowLabels(FText::Format(NSLOCTEXT("DLFarView", "VistaTitle", "Vista: {0}"), FText::FromString(HereName)).ToString(), S->VistaLabelSeconds);
}

void UDLFarViewSubsystem::ShowVistaNow()
{
	ShowLabels(NSLOCTEXT("DLFarView", "VistaTest", "Far views").ToString(), UDLFarViewSettings::Get()->VistaLabelSeconds);
}

void UDLFarViewSubsystem::ShowLabels(const FString& Title, float Seconds)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController())
	{
		return;
	}
	FVector CamLoc;
	FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const UDLFarViewSettings* S = UDLFarViewSettings::Get();
	const FDLFarViewTier& T = S->TierFor(ViewDistanceTier());
	const double MaxCm = T.LabelMaxDistanceM * 100.0;

	TArray<FDLFarLabel> Items;
	for (const FDLFarLandmark& L : S->Landmarks)
	{
		if (L.Kind == TEXT("Megaform") && !S->bLabelMegaforms)
		{
			continue;
		}
		const double D = FVector::Dist(CamLoc, L.Location);
		if (D < 30000.0 || D > MaxCm)
		{
			continue;
		}
		Items.Add({ L.Name, L.Location, D, false });
	}
	if (const UDLWorldEventsComponent* Events = UDLWorldEventsComponent::GetWorldEvents(World))
	{
		for (const FDLWorldEventMarker& M : Events->GetMarkers())
		{
			if (M.Kind != EDLWorldEventKind::Breach || !M.bShowOnMap)
			{
				continue;
			}
			const FVector Loc = FVector(M.Location) + FVector(0, 0, 8000.0);
			const double D = FVector::Dist(CamLoc, Loc);
			if (D < 20000.0 || D > MaxCm)
			{
				continue;
			}
			const FString Txt = FText::Format(NSLOCTEXT("DLFarView", "BreachLabel", "Breach {0} - Lv {1}"),
				FText::FromString(DLFarViewPrivate::TierNames[FMath::Clamp((int32)M.Tier, 0, 6)]), FText::AsNumber(M.Level)).ToString();
			Items.Add({ Txt, Loc, D, true });
		}
	}
	Items.Sort([](const FDLFarLabel& A, const FDLFarLabel& B) { return A.DistCm < B.DistCm; });

	if (!Labels.IsValid())
	{
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		UGameViewportClient* VC = LP && LP->ViewportClient ? LP->ViewportClient.Get() : (GEngine ? GEngine->GameViewport.Get() : nullptr);
		if (!VC)
		{
			return;
		}
		Labels = SNew(SDLFarViewLabels, PC);
		VC->AddViewportWidgetContent(Labels.ToSharedRef(), 5);   // over the world, under the HUD windows
	}
	const double Now = FPlatformTime::Seconds();
	LabelsUntil = Now + Seconds;
	Labels->SetContent(Title, MoveTemp(Items), Now, LabelsUntil);
	UE_LOG(LogDLFarView, Log, TEXT("[FarView] %s"), *Title);
}

void UDLFarViewSubsystem::RemoveLabels()
{
	if (!Labels.IsValid())
	{
		return;
	}
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Labels.ToSharedRef());
	}
	Labels.Reset();
}

void UDLFarViewSubsystem::Report() const
{
	UWorld* World = GetWorld();
	const int32 TierIdx = ViewDistanceTier();
	const FDLFarViewTier& T = UDLFarViewSettings::Get()->TierFor(TierIdx);
	auto F = [](const TCHAR* N) { const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(N); return V ? V->GetFloat() : -1.f; };
	int32 HLODs = 0, HLODsVisible = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetClass()->GetName().Contains(TEXT("HLOD")))
		{
			++HLODs;
			HLODsVisible += It->IsHidden() ? 0 : 1;
		}
	}
	UE_LOG(LogDLFarView, Display, TEXT("[FarView] REPORT tier=%d r.ViewDistanceScale=%.2f landscapeLOD=%.2f/%.2f meshLOD=%.2f (wanted %.2f/%.2f/%.2f) foliage.LODDistanceScale=%.2f"),
		TierIdx, F(TEXT("r.ViewDistanceScale")), F(TEXT("r.LandscapeLODDistributionScale")), F(TEXT("r.LandscapeLOD0DistributionScale")),
		F(TEXT("r.StaticMeshLODDistanceScale")), T.LandscapeLODDistribution, T.LandscapeLOD0Distribution, T.StaticMeshLODDistanceScale,
		F(TEXT("foliage.LODDistanceScale")));
	UE_LOG(LogDLFarView, Display, TEXT("[FarView] REPORT far stand-in (HLOD) actors loaded=%d shown=%d, Breach beacons=%d, vistas=%d, landmarks=%d, current vista=%s"),
		HLODs, HLODsVisible, BeaconCount, UDLFarViewSettings::Get()->Vistas.Num(), UDLFarViewSettings::Get()->Landmarks.Num(), *CurrentVista.ToString());
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		const UExponentialHeightFogComponent* C = It->GetComponent();
		UE_LOG(LogDLFarView, Display, TEXT("[FarView] REPORT fog %s density=%.4f falloff=%.3f maxOpacity=%.2f start=%.0f m volumetric=%d"),
			*It->GetName(), C->FogDensity, C->FogHeightFalloff, C->FogMaxOpacity, C->StartDistance / 100.f, C->bEnableVolumetricFog ? 1 : 0);
	}
}

namespace DLFarViewPrivate
{
	static FAutoConsoleCommandWithWorld CmdReport(TEXT("DL.FarView.Report"), TEXT("Log what limits the view distance right now (tier values, fog, far stand-ins, beacons)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLFarViewSubsystem* S = UDLFarViewSubsystem::Get(World)) { S->Report(); }
		}));
	static FAutoConsoleCommandWithWorld CmdShowVista(TEXT("DL.FarView.ShowVista"), TEXT("Show the names of the far towns in view now (as at a vista point)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLFarViewSubsystem* S = UDLFarViewSubsystem::Get(World)) { S->ShowVistaNow(); }
		}));
}
