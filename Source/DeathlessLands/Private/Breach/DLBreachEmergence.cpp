// DeathlessLands - Breach emergence (see the header for the sequence and the cost rules).
#include "Breach/DLBreachEmergence.h"

#include "Breach/DLBreachPortal.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Audio/DLAudioSubsystem.h"
#include "HUD/DLMinimapWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

#define LOCTEXT_NAMESPACE "DLBreachEmergence"

DEFINE_LOG_CATEGORY_STATIC(LogDLBreachEmerge, Log, All);

static TAutoConsoleVariable<float> CVarDLBreachShakeScale(
	TEXT("dl.Breach.ShakeScale"), 1.f,
	TEXT("Breach tremor camera shake multiplier (0 = off). For a comfort / accessibility option."),
	ECVF_Default);

namespace DLEmerge
{
	constexpr float CloseSeconds = 3.f;
	/** One-shots (boom, debris, ignite whoosh) only play when a phase began less than this long ago. */
	constexpr float LiveWindow = 1.5f;

	float EaseOutCubic(float A) { A = FMath::Clamp(A, 0.f, 1.f); return 1.f - FMath::Pow(1.f - A, 3.f); }
	float EaseInOut(float A) { A = FMath::Clamp(A, 0.f, 1.f); return A * A * (3.f - 2.f * A); }

	/** Built-in rows, used when DT_BreachEmergence is missing or has no row for the tier. Same numbers as the CSV. */
	FDLBreachEmergenceRow DefaultRow(EDLBreachTier Tier)
	{
		FDLBreachEmergenceRow R;
		struct FT { float Tr, Ri, Ig, Rad, Warn, Shake, Rum; int32 Dust; float DustR, Scorch, Cave; int32 Rings, Per, Add; float Scale; bool Flank, Wall, Crown; int32 Emb; FLinearColor C; float FireCd, FireR, MouthCd, Glow; };
		static const FT T[] = {
			//  Tr   Ri   Ig   Rad  Warn Shake Rum  Dust DustR Scorch Cave Rings Per Add Scale Flank  Wall   Crown  Emb Colour                                  FireCd FireR MouthCd Glow
			{ 4.f, 3.f, 1.0f,  60, 120, 0.35f, 0.25f, 4, 14.f, 7.f, 0.80f, 1,  4, 0, 0.60f, false, false, false, 0, FLinearColor(0.55f,0.70f,1.00f),  25,  8,  8, 1.5f },
			{ 5.f, 3.5f,1.2f,  80, 150, 0.45f, 0.30f, 5, 16.f, 8.f, 0.90f, 1,  6, 0, 0.70f, false, false, false, 1, FLinearColor(0.45f,0.90f,0.60f),  35, 10, 10, 1.8f },
			{ 6.f, 4.f, 1.4f, 110, 180, 0.55f, 0.40f, 6, 18.f, 9.f, 1.00f, 1,  8, 0, 0.85f, true,  false, false, 1, FLinearColor(1.00f,0.85f,0.30f),  50, 12, 14, 2.0f },
			{ 7.f, 5.f, 1.6f, 140, 220, 0.70f, 0.50f, 8, 22.f,10.f, 1.10f, 2,  8, 4, 1.00f, true,  false, false, 2, FLinearColor(1.00f,0.50f,0.15f),  80, 15, 18, 2.4f },
			{ 8.f, 6.f, 1.8f, 180, 260, 0.85f, 0.60f,10, 26.f,12.f, 1.25f, 2, 10, 4, 1.15f, true,  true,  false, 2, FLinearColor(0.95f,0.20f,0.25f), 120, 18, 24, 2.8f },
			{10.f, 7.f, 2.2f, 260, 340, 1.10f, 0.80f,12, 32.f,15.f, 1.45f, 3, 10, 4, 1.30f, true,  true,  true,  3, FLinearColor(0.80f,0.30f,1.00f), 220, 24, 40, 3.5f },
			{12.f, 8.f, 2.6f, 340, 380, 1.40f, 1.00f,14, 38.f,18.f, 1.70f, 3, 12, 6, 1.55f, true,  true,  true,  4, FLinearColor(1.00f,0.95f,0.85f), 380, 30, 60, 4.0f },
		};
		const FT& D = T[FMath::Clamp(DLBreach::TierIndex(Tier), 0, 6)];
		R.TremorSeconds = D.Tr; R.RiseSeconds = D.Ri; R.IgniteSeconds = D.Ig;
		R.TremorRadius_m = D.Rad; R.WarningRadius_m = D.Warn; R.ShakeScale = D.Shake; R.RumbleIntensity = D.Rum;
		R.DustBursts = D.Dust; R.DustRadius_m = D.DustR; R.ScorchRadius_m = D.Scorch; R.CaveScale = D.Cave;
		R.FlameRings = D.Rings; R.FlamesPerRing = D.Per; R.FlamesAddedPerRing = D.Add; R.FlameScale = D.Scale;
		R.bMouthFlankFlames = D.Flank; R.bMouthFireWall = D.Wall; R.bCrownFlames = D.Crown; R.EmberEmitters = D.Emb;
		R.TierColour = D.C; R.FireLightIntensity_cd = D.FireCd; R.FireLightRadius_m = D.FireR; R.MouthLightIntensity_cd = D.MouthCd; R.MouthGlow = D.Glow;
		if (DLBreach::IsRanked(Tier)) { R.FlameArcDeg = 300.f; R.SoundVolume = 1.2f; }
		return R;
	}

	FName FirstSlot(const UDLAudioSubsystem* A, const TArray<FName>& Slots)
	{
		for (const FName& S : Slots) { if (A && A->HasSlot(S)) { return S; } }
		return NAME_None;
	}

	bool TraceGround(const UWorld* World, const FVector& At, const AActor* Ignore, float Up, float Down, FHitResult& Out)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(DLBreachEmergeGround), false, Ignore);
		return World && World->LineTraceSingleByChannel(Out, At + FVector(0, 0, Up), At - FVector(0, 0, Down), ECC_WorldStatic, Q);
	}
}

// ==========================================================================================================
// Settings
// ==========================================================================================================

const FDLBreachEmergenceRow* UDLBreachEmergenceSettings::GetRow(EDLBreachTier Tier) const
{
	if (const UDataTable* Table = EmergenceTable.LoadSynchronous())
	{
		if (const FDLBreachEmergenceRow* Row = Table->FindRow<FDLBreachEmergenceRow>(DLBreach::TierRowName(Tier), TEXT("BreachEmergence"), false))
		{
			return Row;
		}
	}
	return nullptr;
}

// ==========================================================================================================
// Camera shake
// ==========================================================================================================

UDLBreachTremorShakePattern::UDLBreachTremorShakePattern(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UDLBreachTremorShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
	OutInfo.Duration = FCameraShakeDuration::Infinite();
	OutInfo.BlendIn = 0.4f;
	OutInfo.BlendOut = 0.6f;
}

void UDLBreachTremorShakePattern::StartShakePatternImpl(const FCameraShakePatternStartParams& Params)
{
	if (!Params.bIsRestarting)
	{
		Time = 0.f;
		Seed = FMath::FRandRange(0.f, 100.f);
	}
}

void UDLBreachTremorShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult)
{
	Time += Params.DeltaTime;
	const float T = Time * Frequency;
	// Two octaves of 1D perlin per axis: a heavy low rumble with a little grit on top. Scale is applied by the base class.
	auto N = [this, T](float Offset) { return FMath::PerlinNoise1D(T + Seed + Offset) + 0.35f * FMath::PerlinNoise1D(T * 2.7f + Seed + Offset * 1.7f); };
	OutResult.Location = FVector(N(11.f), N(23.f), N(37.f) * 1.4f) * LocationAmplitude_cm;
	OutResult.Rotation = FRotator(N(51.f), N(67.f) * 0.6f, N(83.f) * 0.8f) * RotationAmplitude_deg;
	OutResult.FOV = 0.f;
}

UDLBreachTremorShake::UDLBreachTremorShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSingleInstance = false;
	SetRootShakePattern(CreateDefaultSubobject<UDLBreachTremorShakePattern>(TEXT("TremorPattern")));
}

// ==========================================================================================================
// Warning widget
// ==========================================================================================================

TSharedRef<SWidget> UDLBreachWarningWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas"));
		WidgetTree->RootWidget = Canvas;
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Box"));
		if (UCanvasPanelSlot* S = Canvas->AddChildToCanvas(Box))
		{
			S->SetAnchors(FAnchors(0.5f, 0.2f));
			S->SetAlignment(FVector2D(0.5f, 0.5f));
			S->SetAutoSize(true);
		}
		auto MakeText = [this, Box](FName Name, int32 Size, float Outline) -> UTextBlock*
		{
			UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
			FSlateFontInfo Font = T->GetFont();
			Font.Size = Size;
			Font.TypefaceFontName = TEXT("Bold");
			Font.OutlineSettings.OutlineSize = Outline;
			Font.OutlineSettings.OutlineColor = FLinearColor(0.02f, 0.f, 0.04f, 0.9f);
			T->SetFont(Font);
			T->SetJustification(ETextJustify::Center);
			T->SetShadowOffset(FVector2D(2.f, 2.f));
			T->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
			if (UVerticalBoxSlot* VS = Box->AddChildToVerticalBox(T)) { VS->SetHorizontalAlignment(HAlign_Center); }
			return T;
		};
		TitleText = MakeText(TEXT("Title"), 30, 2.f);
		SubtitleText = MakeText(TEXT("Subtitle"), 18, 1.f);
		SubtitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.91f, 0.83f, 0.63f)));   // UI gold
	}
	return Super::RebuildWidget();
}

void UDLBreachWarningWidget::ShowWarning(const FText& Title, const FText& Subtitle, FLinearColor Colour, float Seconds)
{
	Age = 0.f;
	Life = FMath::Max(1.f, Seconds);
	// Lift dark tier colours so the title stays readable; clamp so HDR UI does not bloom out.
	const FLinearColor Readable = FLinearColor::LerpUsingHSV(Colour, FLinearColor::White, 0.25f).GetClamped(0.f, 1.f);
	if (TitleText) { TitleText->SetText(Title); TitleText->SetColorAndOpacity(FSlateColor(Readable)); }
	if (SubtitleText) { SubtitleText->SetText(Subtitle); }
	SetRenderOpacity(0.f);
	OnShowWarning(Title, Subtitle, Readable);
}

void UDLBreachWarningWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Age += InDeltaTime;
	const float In = FMath::Clamp(Age / 0.35f, 0.f, 1.f);
	const float Out = FMath::Clamp((Life - Age) / 0.8f, 0.f, 1.f);
	SetRenderOpacity(FMath::Min(In, Out));
	if (Age >= Life) { RemoveFromParent(); }
}

// ==========================================================================================================
// Component
// ==========================================================================================================

UDLBreachEmergenceComponent::UDLBreachEmergenceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UDLBreachEmergenceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLBreachEmergenceComponent, EmergeStartServerTime);
}

ADLBreachPortal* UDLBreachEmergenceComponent::GetPortal() const { return Cast<ADLBreachPortal>(GetOwner()); }

bool UDLBreachEmergenceComponent::IsDedicatedServer() const
{
	const UWorld* W = GetWorld();
	return W && W->GetNetMode() == NM_DedicatedServer;
}

double UDLBreachEmergenceComponent::ServerNow() const
{
	const UWorld* W = GetWorld();
	if (!W) { return 0.0; }
	const AGameStateBase* GS = W->GetGameState();
	return GS ? GS->GetServerWorldTimeSeconds() : W->GetTimeSeconds();
}

const FDLBreachEmergenceRow& UDLBreachEmergenceComponent::Row() const
{
	if (!bRowCached)
	{
		UDLBreachEmergenceComponent* Self = const_cast<UDLBreachEmergenceComponent*>(this);
		const ADLBreachPortal* P = GetPortal();
		Self->CachedTier = P ? P->GetTier() : EDLBreachTier::I;
		const FDLBreachEmergenceRow* FromTable = UDLBreachEmergenceSettings::Get()->GetRow(Self->CachedTier);
		Self->CachedRow = FromTable ? *FromTable : DLEmerge::DefaultRow(Self->CachedTier);
		Self->bRowCached = true;
	}
	return CachedRow;
}

EDLBreachEmergePhase UDLBreachEmergenceComponent::ComputePhase(double Elapsed) const
{
	if (EmergeStartServerTime < 0.0) { return EDLBreachEmergePhase::Hidden; }
	const ADLBreachPortal* P = GetPortal();
	if (P && P->GetState() != EDLBreachState::Open) { return EDLBreachEmergePhase::Closing; }
	const FDLBreachEmergenceRow& R = Row();
	if (Elapsed < R.TremorSeconds) { return EDLBreachEmergePhase::Tremor; }
	if (Elapsed < R.TremorSeconds + R.RiseSeconds) { return EDLBreachEmergePhase::Rise; }
	if (Elapsed < R.TotalSeconds()) { return EDLBreachEmergePhase::Ignite; }
	return EDLBreachEmergePhase::Open;
}

bool UDLBreachEmergenceComponent::IsOpenForEntry() const
{
	// Not started (no sequence configured on this portal) counts as open so a missing component never blocks a Breach.
	if (EmergeStartServerTime < 0.0) { return true; }
	return ComputePhase(ServerNow() - EmergeStartServerTime) == EDLBreachEmergePhase::Open;
}

float UDLBreachEmergenceComponent::GetEmergeProgress() const
{
	if (EmergeStartServerTime < 0.0) { return 0.f; }
	const float Total = FMath::Max(0.1f, Row().TotalSeconds());
	return FMath::Clamp(static_cast<float>((ServerNow() - EmergeStartServerTime) / Total), 0.f, 1.f);
}

// ---- Server ----------------------------------------------------------------------------------------------

void UDLBreachEmergenceComponent::ServerBegin(const FDLBreachSpec& Spec)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	bRowCached = false;
	const FDLBreachEmergenceRow& R = Row();
	// How long ago did the Breach really open? (A portal restored after a server restart opened minutes ago.)
	double AlreadyOpen = 0.0;
	if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
	{
		AlreadyOpen = FMath::Max(0.0, D->GetActiveTime() - Spec.OpenedAt);
	}
	// Restored portals: show them fully open at once (pretend it started long ago).
	const double Skip = AlreadyOpen > R.TotalSeconds() ? (R.TotalSeconds() + 60.0) : AlreadyOpen;
	EmergeStartServerTime = ServerNow() - Skip;
	bServerPushed = Skip > R.TremorSeconds;
	OnRep_EmergeStart();
}

void UDLBreachEmergenceComponent::ServerReplay()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	bRowCached = false;
	bServerPushed = false;
	EmergeStartServerTime = ServerNow();
	GetOwner()->ForceNetUpdate();
	OnRep_EmergeStart();
}

void UDLBreachEmergenceComponent::ServerPushPawnsOff()
{
	UWorld* W = GetWorld();
	if (!W || !CaveRoot) { return; }
	const FDLBreachEmergenceRow& R = Row();
	const FVector Centre = GetOwner()->GetActorTransform().TransformPosition(CaveRestTransform.GetLocation());
	const float Radius = (UDLBreachEmergenceSettings::Get()->FootprintRadius_m * R.CaveScale + 1.f) * 100.f;
	TArray<FOverlapResult> Hits;
	FCollisionObjectQueryParams Obj(ECC_Pawn);
	W->OverlapMultiByObjectType(Hits, Centre, FQuat::Identity, Obj, FCollisionShape::MakeSphere(Radius));
	const FVector Fwd = CaveRestTransform.GetRotation().GetForwardVector();
	for (const FOverlapResult& H : Hits)
	{
		ACharacter* C = Cast<ACharacter>(H.GetActor());
		if (!C) { continue; }
		FVector Dir = (C->GetActorLocation() - Centre).GetSafeNormal2D();
		if (Dir.IsNearlyZero()) { Dir = Fwd.GetSafeNormal2D(); }
		// Low arc (well under 1 m): fall damage is strong in this game, this must never hurt.
		C->LaunchCharacter(Dir * R.PushStrength + FVector(0, 0, 260.f), true, true);
	}
}

// ---- Lifecycle ---------------------------------------------------------------------------------------------

void UDLBreachEmergenceComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!IsDedicatedServer()) { EnsureMarker(); }
	if (EmergeStartServerTime >= 0.0) { OnRep_EmergeStart(); }
}

void UDLBreachEmergenceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopLocalFeedback();
	DestroyVisuals();
	Super::EndPlay(Reason);
}

void UDLBreachEmergenceComponent::OnRep_EmergeStart()
{
	if (!HasBegunPlay()) { return; }   // BeginPlay calls back in
	bRowCached = false;
	// A replay restarts the whole thing.
	if (Phase != EDLBreachEmergePhase::Hidden) { DestroyVisuals(); StopLocalFeedback(); }
	Phase = EDLBreachEmergePhase::Hidden;
	ClosingStartTime = -1.0;
	bRiseFXDone = bImpactDone = bIgniteFXDone = bWarned = false;
	RingsLit = -1;
	DustTimes.Reset();
	EnsureCave();
	PlaceCave();
	SetComponentTickEnabled(true);
	Evaluate(ServerNow() - EmergeStartServerTime, 0.f);
	ScheduleTicking();
}

void UDLBreachEmergenceComponent::OnPortalPresentationChanged()
{
	if (!HasBegunPlay()) { return; }
	const ADLBreachPortal* P = GetPortal();
	if (!P) { return; }
	if (P->GetState() != EDLBreachState::Open)
	{
		if (Phase != EDLBreachEmergePhase::Closing)
		{
			ClosingStartTime = GetWorld()->GetTimeSeconds();
			SetComponentTickEnabled(true);
			ScheduleTicking();
		}
		return;
	}
	if (P->GetTier() != CachedTier && bRowCached)
	{
		// Swelled: bigger cave, more fire. Rebuild in place, already lit.
		bRowCached = false;
		const bool bHadVisuals = bVisualsSpawned;
		DestroyVisuals();
		PlaceCave();
		if (Phase == EDLBreachEmergePhase::Open)
		{
			SetCaveRise(1.f, 0.f);
			if (bHadVisuals) { EnsureVisuals(); SetFlamesLit(1.f, true); UpdateLights(1.f); }
			if (!IsDedicatedServer())
			{
				PlaySlotAt(UDLBreachEmergenceSettings::Get()->IgniteSlots, GetOwner()->GetActorLocation(), Row().SoundVolume);
			}
		}
		if (Marker) { Marker->Color = Row().TierColour; }
	}
}

void UDLBreachEmergenceComponent::ScheduleTicking()
{
	const bool bActive = Phase == EDLBreachEmergePhase::Tremor || Phase == EDLBreachEmergePhase::Rise
		|| Phase == EDLBreachEmergePhase::Ignite || Phase == EDLBreachEmergePhase::Closing;
	if (bActive)
	{
		SetComponentTickInterval(IsDedicatedServer() ? 0.1f : 0.f);
		SetComponentTickEnabled(true);
	}
	else if (Phase == EDLBreachEmergePhase::Open && !IsDedicatedServer())
	{
		SetComponentTickInterval(0.5f);   // spawn / drop visuals by distance only
		SetComponentTickEnabled(true);
	}
	else
	{
		SetComponentTickEnabled(false);
	}
}

void UDLBreachEmergenceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (EmergeStartServerTime < 0.0) { SetComponentTickEnabled(false); return; }
	const EDLBreachEmergePhase Before = Phase;
	Evaluate(ServerNow() - EmergeStartServerTime, DeltaTime);
	if (Phase != Before) { ScheduleTicking(); }
}

// ---- The sequence ------------------------------------------------------------------------------------------

void UDLBreachEmergenceComponent::EnterPhase(EDLBreachEmergePhase NewPhase, double Elapsed)
{
	const EDLBreachEmergePhase Old = Phase;
	Phase = NewPhase;
	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const bool bClient = !IsDedicatedServer();
	const FVector Root = GetOwner()->GetActorLocation();

	// Server: clear the footprint just before the rock moves (also if the tremor was skipped by a late tick).
	if (GetOwner()->HasAuthority() && !bServerPushed && NewPhase >= EDLBreachEmergePhase::Rise && NewPhase != EDLBreachEmergePhase::Closing)
	{
		bServerPushed = true;
		if (Elapsed < R.TremorSeconds + R.RiseSeconds) { ServerPushPawnsOff(); }
	}

	switch (NewPhase)
	{
	case EDLBreachEmergePhase::Tremor:
		SetCaveRise(0.f, 0.f);
		if (CaveRoot) { CaveRoot->SetVisibility(false, true); }
		if (bClient)
		{
			FRandomStream Rand(Seed ^ 0x2545F491);
			for (int32 i = 0; i < R.DustBursts; ++i) { DustTimes.Add(Rand.FRandRange(0.3f, FMath::Max(0.4f, R.TremorSeconds - 0.3f))); }
			DustTimes.Sort();
			if (!TremorLoop && Elapsed < R.TremorSeconds) { TremorLoop = SpawnSlotLoop(S->TremorLoopSlots, 0.f, true); }
		}
		break;

	case EDLBreachEmergePhase::Rise:
		if (CaveRoot) { CaveRoot->SetVisibility(true, true); }
		SetCaveCollision(false);
		if (bClient && !bRiseFXDone)
		{
			bRiseFXDone = true;
			if (Elapsed - R.TremorSeconds < DLEmerge::LiveWindow)
			{
				PlaySlotAt(S->RiseSlots, Root, R.SoundVolume);
				if (GetViewDistance() < S->VisualSpawnDistance_m * 100.f)
				{
					SpawnFX(S->DebrisFX, Root, FRotator::ZeroRotator, R.CaveScale, true);
				}
			}
			if (bVisualsSpawned && !RiseDust)
			{
				RiseDust = SpawnFX(S->RiseDustFX, Root, FRotator::ZeroRotator, R.CaveScale * 1.4f, false);
			}
		}
		break;

	case EDLBreachEmergePhase::Ignite:
	case EDLBreachEmergePhase::Open:
		if (CaveRoot) { CaveRoot->SetVisibility(true, true); }
		SetCaveRise(1.f, 0.f);
		SetCaveCollision(true);
		if (RiseDust) { RiseDust->Deactivate(); RiseDust = nullptr; }
		if (bClient && !bImpactDone)
		{
			bImpactDone = true;
			if (Elapsed - (R.TremorSeconds + R.RiseSeconds) < DLEmerge::LiveWindow)
			{
				PlaySlotAt(S->ImpactSlots, Root, R.SoundVolume);
				ImpactKick = 1.f;
				if (GetViewDistance() < S->VisualSpawnDistance_m * 100.f)
				{
					SpawnFX(S->ImpactFX, Root, FRotator::ZeroRotator, R.CaveScale * 1.5f, true);
				}
			}
		}
		if (NewPhase == EDLBreachEmergePhase::Open)
		{
			if (bVisualsSpawned) { SetFlamesLit(1.f, Old != EDLBreachEmergePhase::Ignite); UpdateLights(1.f); UpdateDecal(1.f, 0.35f); }
			if (TremorLoop) { TremorLoop->FadeOut(1.5f, 0.f); TremorLoop = nullptr; }
		}
		break;

	case EDLBreachEmergePhase::Closing:
		if (ClosingStartTime < 0.0) { ClosingStartTime = GetWorld()->GetTimeSeconds(); }
		SetCaveCollision(false);
		if (bClient)
		{
			for (UFXSystemComponent* F : Flames) { if (F) { F->Deactivate(); } }
			for (UFXSystemComponent* F : Embers) { if (F) { F->Deactivate(); } }
			if (MouthSwirl) { MouthSwirl->Deactivate(); }
			if (FireLoop) { FireLoop->FadeOut(2.f, 0.f); FireLoop = nullptr; }
			if (PortalLoop) { PortalLoop->FadeOut(1.f, 0.f); PortalLoop = nullptr; }
			if (Old != EDLBreachEmergePhase::Hidden)
			{
				PlaySlotAt(S->CloseSlots, Root, R.SoundVolume);
				if (bVisualsSpawned) { RiseDust = SpawnFX(S->RiseDustFX, Root, FRotator::ZeroRotator, R.CaveScale * 1.4f, false); }
			}
		}
		break;

	default:
		break;
	}
}

void UDLBreachEmergenceComponent::Evaluate(double Elapsed, float DeltaTime)
{
	const EDLBreachEmergePhase NewPhase = ComputePhase(Elapsed);
	// Walk through skipped phases in order so their one-time work (push, collision, sounds gate) still happens.
	while (Phase != NewPhase)
	{
		EDLBreachEmergePhase Next = NewPhase;
		if (NewPhase != EDLBreachEmergePhase::Closing && Phase < NewPhase) { Next = static_cast<EDLBreachEmergePhase>(static_cast<uint8>(Phase) + 1); }
		EnterPhase(Next, Elapsed);
		if (Next == NewPhase) { break; }
	}

	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const bool bClient = !IsDedicatedServer();

	// Visual budget: only near the local view.
	if (bClient && Phase != EDLBreachEmergePhase::Hidden)
	{
		const float Dist = GetViewDistance();
		if (!bVisualsSpawned && Dist < S->VisualSpawnDistance_m * 100.f && Phase != EDLBreachEmergePhase::Closing)
		{
			EnsureVisuals();
			if (Phase == EDLBreachEmergePhase::Open) { SetFlamesLit(1.f, true); UpdateLights(1.f); UpdateDecal(1.f, 0.35f); }
		}
		else if (bVisualsSpawned && Dist > S->VisualDespawnDistance_m * 100.f && Phase == EDLBreachEmergePhase::Open)
		{
			DestroyVisuals();
		}
	}

	switch (Phase)
	{
	case EDLBreachEmergePhase::Tremor:
	{
		const float A = static_cast<float>(Elapsed / FMath::Max(0.1f, R.TremorSeconds));
		if (bVisualsSpawned)
		{
			UpdateDecal(DLEmerge::EaseOutCubic(A), 0.3f + 0.7f * A);
			FRandomStream Rand(Seed ^ 0x68E31DA4 ^ DustTimes.Num());
			while (DustTimes.Num() > 0 && DustTimes[0] <= Elapsed)
			{
				DustTimes.RemoveAt(0);
				const FVector2D Off = FVector2D(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f)).GetSafeNormal() * Rand.FRandRange(0.15f, 1.f) * R.DustRadius_m * 100.f;
				FHitResult Hit;
				const FVector P = GetOwner()->GetActorLocation() + FVector(Off, 0.f);
				if (DLEmerge::TraceGround(GetWorld(), P, GetOwner(), 1500.f, 3000.f, Hit))
				{
					SpawnFX(S->DustBurstFX, Hit.ImpactPoint, FRotator(0.f, Rand.FRandRange(0.f, 360.f), 0.f), Rand.FRandRange(0.6f, 1.2f) * (0.7f + 0.3f * R.CaveScale), true);
				}
			}
		}
		break;
	}
	case EDLBreachEmergePhase::Rise:
	{
		const float A = static_cast<float>((Elapsed - R.TremorSeconds) / FMath::Max(0.1f, R.RiseSeconds));
		// Lurches up: ease-out plus a stutter, jitter that dies as it settles.
		const float Stutter = 0.04f * FMath::Sin(A * 38.f) * (1.f - A);
		SetCaveRise(FMath::Clamp(DLEmerge::EaseOutCubic(A) + Stutter, 0.f, 1.f), (1.f - A) * 12.f * R.CaveScale);
		if (bVisualsSpawned) { UpdateDecal(1.f, 1.f); }
		break;
	}
	case EDLBreachEmergePhase::Ignite:
	{
		const float A = static_cast<float>((Elapsed - R.TremorSeconds - R.RiseSeconds) / FMath::Max(0.1f, R.IgniteSeconds));
		if (bVisualsSpawned)
		{
			SetFlamesLit(A, false);
			UpdateLights(DLEmerge::EaseInOut(A));
			UpdateDecal(1.f, FMath::Lerp(1.f, 0.35f, A));
		}
		break;
	}
	case EDLBreachEmergePhase::Closing:
	{
		const float C = static_cast<float>((GetWorld()->GetTimeSeconds() - ClosingStartTime) / DLEmerge::CloseSeconds);
		SetCaveRise(1.f - DLEmerge::EaseInOut(C), (1.f - C) * 6.f * R.CaveScale);
		if (bVisualsSpawned)
		{
			UpdateLights(1.f - FMath::Clamp(C * 1.5f, 0.f, 1.f));
			UpdateDecal(1.f - FMath::Clamp(C, 0.f, 1.f), 0.6f * (1.f - C));
		}
		if (C >= 1.f)
		{
			if (CaveRoot) { CaveRoot->SetVisibility(false, true); }
			if (RiseDust) { RiseDust->Deactivate(); RiseDust = nullptr; }
			StopLocalFeedback();
			SetComponentTickEnabled(false);
			return;
		}
		break;
	}
	default:
		break;
	}

	if (bClient) { UpdateLocalPlayerFeedback(DeltaTime, Elapsed); }
}

// ---- Cave ----------------------------------------------------------------------------------------------------

void UDLBreachEmergenceComponent::EnsureCave()
{
	if (CaveRoot) { return; }
	AActor* Owner = GetOwner();
	CaveRoot = NewObject<USceneComponent>(Owner, TEXT("BreachCaveRoot"));
	CaveRoot->SetMobility(EComponentMobility::Movable);
	CaveRoot->SetupAttachment(Owner->GetRootComponent());
	CaveRoot->RegisterComponent();

	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	int32 Index = 0;
	for (const FDLBreachCavePiece& Piece : S->CavePieces)
	{
		UStaticMesh* Mesh = Piece.Mesh.LoadSynchronous();
		if (!Mesh) { UE_LOG(LogDLBreachEmerge, Warning, TEXT("Breach cave piece %d: mesh %s not found"), Index, *Piece.Mesh.ToString()); ++Index; continue; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, *FString::Printf(TEXT("BreachCave_%d"), Index++));
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		if (UMaterialInterface* M = Piece.Material.LoadSynchronous()) { C->SetMaterial(0, M); }
		C->SetRelativeTransform(FTransform(Piece.Rotation, Piece.Location, Piece.Scale));
		C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		C->SetCanEverAffectNavigation(false);
		C->SetGenerateOverlapEvents(false);
		C->bCastDynamicShadow = true;
		C->SetupAttachment(CaveRoot);
		C->RegisterComponent();
		CaveMeshes.Add(C);
	}
	if (CaveMeshes.IsEmpty())
	{
		UE_LOG(LogDLBreachEmerge, Warning, TEXT("Breach emergence: no cave pieces configured (Project Settings > DeathlessLands Breach Emergence). Run setup_breach_emergence.py."));
	}
	CaveRoot->SetVisibility(false, true);
}

void UDLBreachEmergenceComponent::PlaceCave()
{
	if (!CaveRoot) { return; }
	const AActor* Owner = GetOwner();
	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const FVector Loc = Owner->GetActorLocation();

	// Deterministic on every machine: the anchor position is the same everywhere.
	Seed = static_cast<int32>(GetTypeHash(FIntVector(FMath::RoundToInt(Loc.X / 10.f), FMath::RoundToInt(Loc.Y / 10.f), FMath::RoundToInt(Loc.Z / 10.f))));
	FRandomStream Rand(Seed);

	FHitResult Hit;
	GroundNormal = FVector::UpVector;
	FVector Ground = Loc;
	if (DLEmerge::TraceGround(GetWorld(), Loc, Owner, 500.f, 1500.f, Hit))
	{
		GroundNormal = Hit.ImpactNormal;
		Ground = Hit.ImpactPoint;
	}
	// Mouth faces downhill on a slope (looks natural, keeps the entrance walkable), else a seeded random way.
	FVector Facing = FVector(GroundNormal.X, GroundNormal.Y, 0.f);
	const float Yaw = Facing.SizeSquared() > FMath::Square(FMath::Sin(FMath::DegreesToRadians(3.f)))
		? Facing.Rotation().Yaw + Rand.FRandRange(-20.f, 20.f)
		: Rand.FRandRange(0.f, 360.f);
	// Tilt with the ground, limited.
	const float Tilt = FMath::Min(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(GroundNormal.Z, -1.f, 1.f))), S->MaxGroundTiltDeg);
	const FVector TiltAxis = FVector::CrossProduct(FVector::UpVector, GroundNormal).GetSafeNormal();
	FQuat Q = FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw));
	if (!TiltAxis.IsNearlyZero() && Tilt > 0.5f) { Q = FQuat(TiltAxis, FMath::DegreesToRadians(Tilt)) * Q; }

	// Rest transform is relative to the actor (actor rotation is identity for portals, but do it properly).
	const FTransform World(Q, Ground - FVector(0, 0, 20.f), FVector(R.CaveScale));
	CaveRestTransform = World.GetRelativeTransform(Owner->GetActorTransform());

	// Sink depth = the kit's height above its root, scaled, plus margin.
	float Top = 300.f;
	for (const UStaticMeshComponent* C : CaveMeshes)
	{
		if (!C || !C->GetStaticMesh()) { continue; }
		const FBox B = C->GetStaticMesh()->GetBoundingBox().TransformBy(C->GetRelativeTransform());
		Top = FMath::Max(Top, B.Max.Z);
	}
	SinkDepth = Top * R.CaveScale + S->SinkExtra_m * 100.f;
	SetCaveRise(Phase >= EDLBreachEmergePhase::Ignite && Phase != EDLBreachEmergePhase::Closing ? 1.f : 0.f, 0.f);
}

void UDLBreachEmergenceComponent::SetCaveRise(float Alpha, float Jitter)
{
	if (!CaveRoot) { return; }
	FTransform T = CaveRestTransform;
	FVector Offset(0.f, 0.f, -SinkDepth * (1.f - Alpha));
	if (Jitter > 0.f)
	{
		const float Tm = GetWorld()->GetTimeSeconds() * 31.f;
		Offset += FVector(FMath::PerlinNoise1D(Tm), FMath::PerlinNoise1D(Tm + 17.f), 0.f) * Jitter;
	}
	T.AddToTranslation(Offset);
	CaveRoot->SetRelativeTransform(T, false, nullptr, ETeleportType::TeleportPhysics);
}

void UDLBreachEmergenceComponent::SetCaveCollision(bool bOn)
{
	if (bCaveCollision == bOn) { return; }
	bCaveCollision = bOn;
	for (UStaticMeshComponent* C : CaveMeshes)
	{
		if (C) { C->SetCollisionProfileName(bOn ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName); }
	}
}

// ---- Visuals (clients) -------------------------------------------------------------------------------------

UFXSystemComponent* UDLBreachEmergenceComponent::SpawnFX(const TSoftObjectPtr<UFXSystemAsset>& Asset, const FVector& WorldLoc, const FRotator& WorldRot, float Scale, bool bOneShot, bool bActivateNow)
{
	if (Asset.IsNull() || IsDedicatedServer()) { return nullptr; }
	UFXSystemAsset* FX = Asset.LoadSynchronous();
	USceneComponent* Attach = GetOwner()->GetRootComponent();
	const float CullCm = UDLBreachEmergenceSettings::Get()->FlameCullDistance_m * 100.f;
	UFXSystemComponent* Out = nullptr;
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(FX))
	{
		Out = bOneShot
			? UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, NS, WorldLoc, WorldRot, FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true)
			: UNiagaraFunctionLibrary::SpawnSystemAttached(NS, Attach, NAME_None, WorldLoc, WorldRot, FVector(Scale), EAttachLocation::KeepWorldPosition, false, ENCPoolMethod::None, bActivateNow, false);
	}
	else if (UParticleSystem* PS = Cast<UParticleSystem>(FX))
	{
		Out = bOneShot
			? UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), PS, FTransform(WorldRot, WorldLoc, FVector(Scale)), true, EPSCPoolMethod::AutoRelease, true)
			: UGameplayStatics::SpawnEmitterAttached(PS, Attach, NAME_None, WorldLoc, WorldRot, FVector(Scale), EAttachLocation::KeepWorldPosition, false, EPSCPoolMethod::None, bActivateNow);
	}
	else if (FX)
	{
		UE_LOG(LogDLBreachEmerge, Warning, TEXT("Breach emergence: %s is not a Niagara or Cascade system"), *GetNameSafe(FX));
	}
	if (Out && !bOneShot)
	{
		Out->SetCullDistance(CullCm);
		Out->bAllowCullDistanceVolume = true;
	}
	return Out;
}

void UDLBreachEmergenceComponent::EnsureVisuals()
{
	if (bVisualsSpawned || IsDedicatedServer() || !CaveRoot) { return; }
	bVisualsSpawned = true;
	AActor* Owner = GetOwner();
	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const FTransform Rest = CaveRestTransform * Owner->GetActorTransform();

	// Glowing crack decal under the cave.
	if (UMaterialInterface* DM = S->ScorchDecalMaterial.LoadSynchronous())
	{
		ScorchDecal = NewObject<UDecalComponent>(Owner, TEXT("BreachScorch"));
		ScorchDecal->SetupAttachment(Owner->GetRootComponent());
		ScorchDecal->SetDecalMaterial(DM);
		const float Rcm = R.ScorchRadius_m * 100.f;
		ScorchDecal->DecalSize = FVector(400.f, Rcm, Rcm);
		ScorchDecal->SetFadeScreenSize(0.002f);
		ScorchDecal->RegisterComponent();
		ScorchDecal->SetWorldLocationAndRotation(Rest.GetLocation(), FRotator(-90.f, Rest.Rotator().Yaw, 0.f));
		ScorchMID = ScorchDecal->CreateDynamicMaterialInstance();
		if (ScorchMID) { ScorchMID->SetVectorParameterValue(TEXT("TierColour"), R.TierColour); }
	}

	// Mouth plane (attached to the rock so it rises with it).
	if (UStaticMesh* PM = S->MouthMesh.LoadSynchronous())
	{
		MouthPlane = NewObject<UStaticMeshComponent>(Owner, TEXT("BreachMouth"));
		MouthPlane->SetMobility(EComponentMobility::Movable);
		MouthPlane->SetStaticMesh(PM);
		MouthPlane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MouthPlane->SetCastShadow(false);
		MouthPlane->SetCanEverAffectNavigation(false);
		MouthPlane->SetupAttachment(CaveRoot);
		MouthPlane->SetRelativeTransform(FTransform(FRotator(90.f, 0.f, 0.f), S->MouthLocation, FVector(S->MouthSize_m)));
		MouthPlane->RegisterComponent();
		if (UMaterialInterface* MM = S->MouthMaterial.LoadSynchronous())
		{
			MouthMID = MouthPlane->CreateDynamicMaterialInstance(0, MM);
			if (MouthMID) { MouthMID->SetVectorParameterValue(TEXT("TierColour"), R.TierColour); MouthMID->SetScalarParameterValue(TEXT("Glow"), 0.f); }
		}
	}

	const FVector MouthWorld = Rest.TransformPosition(S->MouthLocation);
	const FVector Fwd = Rest.GetRotation().GetForwardVector().GetSafeNormal2D();

	// Lights: warm fire in front of the mouth, tier colour inside it. No shadows.
	auto MakeLight = [Owner, S](FName Name, const FLinearColor& Colour, float RadiusM) -> UPointLightComponent*
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner, Name);
		L->SetMobility(EComponentMobility::Movable);
		L->SetCastShadows(false);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(0.f);
		L->SetLightColor(Colour);
		L->SetAttenuationRadius(RadiusM * 100.f);
		L->SetSourceRadius(60.f);
		L->MaxDrawDistance = S->LightCullDistance_m * 100.f;
		L->MaxDistanceFadeRange = 1500.f;
		L->SetupAttachment(Owner->GetRootComponent());
		L->RegisterComponent();
		return L;
	};
	FireLight = MakeLight(TEXT("BreachFireLight"), FLinearColor(1.f, 0.48f, 0.18f), R.FireLightRadius_m);
	FireLight->SetWorldLocation(MouthWorld + Fwd * 250.f * R.CaveScale + FVector(0, 0, 60.f));
	MouthLight = MakeLight(TEXT("BreachMouthLight"), R.TierColour, R.FireLightRadius_m * 0.6f);
	MouthLight->AttachToComponent(CaveRoot, FAttachmentTransformRules::KeepRelativeTransform);
	MouthLight->SetRelativeLocation(S->MouthLocation - FVector(80.f, 0.f, 0.f));

	BuildFlames();

	// Swirl inside the mouth (rises with the rock).
	// Placed in rock space (relative), so it is right whether the rock is still underground or already up.
	MouthSwirl = SpawnFX(S->MouthFX, MouthWorld, FRotator::ZeroRotator, 1.f, false, false);
	if (MouthSwirl)
	{
		MouthSwirl->AttachToComponent(CaveRoot, FAttachmentTransformRules::KeepRelativeTransform);
		MouthSwirl->SetRelativeTransform(FTransform(S->MouthFXRotation, S->MouthLocation, FVector(S->MouthFXScale)));
	}

	// Embers around the mouth and the rings.
	FRandomStream Rand(Seed ^ 0x1B873593);
	for (int32 i = 0; i < R.EmberEmitters; ++i)
	{
		const float Ang = Rand.FRandRange(-R.FlameArcDeg * 0.5f, R.FlameArcDeg * 0.5f);
		const FVector P = MouthWorld + Fwd.RotateAngleAxis(Ang, FVector::UpVector) * Rand.FRandRange(150.f, 500.f) * R.CaveScale - FVector(0, 0, 150.f);
		if (UFXSystemComponent* E = SpawnFX(S->EmberFX, P, FRotator::ZeroRotator, R.CaveScale, false, false)) { Embers.Add(E); }
	}

	// Rising dust if we spawned mid-rise.
	if (Phase == EDLBreachEmergePhase::Rise && !RiseDust)
	{
		RiseDust = SpawnFX(S->RiseDustFX, Owner->GetActorLocation(), FRotator::ZeroRotator, R.CaveScale * 1.4f, false);
	}
}

void UDLBreachEmergenceComponent::BuildFlames()
{
	AActor* Owner = GetOwner();
	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const FTransform Rest = CaveRestTransform * Owner->GetActorTransform();
	const FVector Centre = Rest.GetLocation();
	const FVector Fwd = Rest.GetRotation().GetForwardVector().GetSafeNormal2D();
	const float Footprint = S->FootprintRadius_m * R.CaveScale * 100.f;
	int32 Budget = FMath::Max(0, S->MaxFlamesPerBreach);

	auto AddFlame = [&](const FVector& Approx, float Scale, int32 Ring, const TSoftObjectPtr<UFXSystemAsset>& FX, bool bSnapToGround)
	{
		if (Budget <= 0) { return; }
		FVector P = Approx;
		if (bSnapToGround)
		{
			FHitResult Hit;
			if (!DLEmerge::TraceGround(GetWorld(), Approx, Owner, 600.f, 1200.f, Hit)) { return; }
			P = Hit.ImpactPoint;
		}
		const TSoftObjectPtr<UFXSystemAsset>& Use = !FX.IsNull() ? FX : (Scale >= S->LargeFlameScale && !S->FlameLargeFX.IsNull() ? S->FlameLargeFX : S->FlameFX);
		if (UFXSystemComponent* F = SpawnFX(Use, P, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Scale, false, false))
		{
			Flames.Add(F);
			FlameRing.Add(Ring);
			--Budget;
		}
	};

	// Budget: the mouth / crown / wall flames are kept; the rings share what is left evenly.
	const int32 Extras = (R.bMouthFlankFlames ? S->MouthFlankPoints.Num() : 0) + (R.bCrownFlames ? S->CrownFlamePoints.Num() : 0) + (R.bMouthFireWall ? 1 : 0);
	int32 RingTotal = 0;
	for (int32 Ring = 0; Ring < R.FlameRings; ++Ring) { RingTotal += FMath::Max(1, R.FlamesPerRing + Ring * R.FlamesAddedPerRing); }
	const float RingFit = RingTotal > 0 ? FMath::Min(1.f, static_cast<float>(FMath::Max(0, Budget - Extras)) / RingTotal) : 1.f;

	// Rings around the cave, centred on the mouth direction, with a clear path in front.
	const TSoftObjectPtr<UFXSystemAsset> None;
	for (int32 Ring = 0; Ring < R.FlameRings; ++Ring)
	{
		const float Radius = Footprint + (R.FirstRingOffset_m + Ring * R.RingSpacing_m) * 100.f;
		const int32 Count = FMath::Max(2, FMath::FloorToInt((R.FlamesPerRing + Ring * R.FlamesAddedPerRing) * RingFit));
		const float Arc = FMath::Clamp(R.FlameArcDeg, 30.f, 360.f);
		const float Gap = FMath::Clamp(R.PathGapDeg, 0.f, Arc - 10.f);
		const float Scale = R.FlameScale * FMath::Pow(R.OuterRingScaleMult, Ring);
		// Spread evenly over the arc minus the path gap, symmetric on both sides of the path.
		const float Usable = (Arc - Gap) * 0.5f;
		const int32 PerSide = FMath::Max(1, Count / 2);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			for (int32 i = 0; i < PerSide; ++i)
			{
				const float T = PerSide == 1 ? 0.5f : static_cast<float>(i) / (PerSide - 1);
				const float Ang = Side * (Gap * 0.5f + T * Usable) + (Ring % 2) * 6.f * Side;
				const FVector Dir = Fwd.RotateAngleAxis(Ang, FVector::UpVector);
				AddFlame(Centre + Dir * Radius, Scale, Ring, None, true);
			}
		}
	}

	const int32 Last = R.FlameRings;   // lit together with the final ring
	if (R.bMouthFlankFlames)
	{
		for (const FVector& L : S->MouthFlankPoints) { AddFlame(Rest.TransformPosition(L), R.FlameScale * 1.3f, Last, S->FlameLargeFX, true); }
	}
	if (R.bCrownFlames)
	{
		// Crown flames ride the rock: placed in rock space (CaveRoot carries CaveScale, so undo it on the flame).
		for (const FVector& L : S->CrownFlamePoints)
		{
			const int32 Before = Flames.Num();
			AddFlame(Rest.TransformPosition(L), R.FlameScale * 1.1f, Last, None, false);
			if (Flames.Num() > Before && Flames.Last())
			{
				Flames.Last()->AttachToComponent(CaveRoot, FAttachmentTransformRules::KeepRelativeTransform);
				Flames.Last()->SetRelativeTransform(FTransform(FRotator::ZeroRotator, L, FVector(R.FlameScale * 1.1f / FMath::Max(0.1f, R.CaveScale))));
			}
		}
	}
	if (R.bMouthFireWall && !S->FireWallFX.IsNull())
	{
		const FVector Threshold = Rest.TransformPosition(FVector(S->MouthLocation.X + 60.f, 0.f, 0.f));
		const int32 Before = Flames.Num();
		AddFlame(Threshold, 0.55f * R.CaveScale, Last, S->FireWallFX, true);
		if (Flames.Num() > Before && Flames.Last())
		{
			// Fire wall runs across the mouth.
			Flames.Last()->SetWorldRotation(FRotator(0.f, Fwd.Rotation().Yaw + 90.f, 0.f));
		}
	}
	RingsLit = -1;
}

void UDLBreachEmergenceComponent::SetFlamesLit(float IgniteAlpha, bool bInstant)
{
	const FDLBreachEmergenceRow& R = Row();
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const int32 Stages = R.FlameRings + 1;   // rings, then flank / crown / wall / swirl / embers
	const int32 Want = bInstant ? Stages - 1 : FMath::Clamp(FMath::FloorToInt(IgniteAlpha * Stages), 0, Stages - 1);
	while (RingsLit < Want)
	{
		++RingsLit;
		for (int32 i = 0; i < Flames.Num(); ++i)
		{
			if (Flames[i] && FlameRing[i] == RingsLit && !Flames[i]->IsActive()) { Flames[i]->Activate(true); }
		}
		const FVector Mouth = (CaveRestTransform * GetOwner()->GetActorTransform()).TransformPosition(S->MouthLocation);
		if (!bInstant)
		{
			PlaySlotAt(S->IgniteSlots, Mouth, R.SoundVolume * (0.7f + 0.15f * RingsLit));
		}
		if (RingsLit == Stages - 1)
		{
			for (UFXSystemComponent* E : Embers) { if (E && !E->IsActive()) { E->Activate(true); } }
			if (MouthSwirl && !MouthSwirl->IsActive()) { MouthSwirl->Activate(true); }
			if (!bInstant && !bIgniteFXDone)
			{
				bIgniteFXDone = true;
				SpawnFX(S->IgniteFX, Mouth, FRotator::ZeroRotator, R.CaveScale, true);
			}
			if (!FireLoop)
			{
				FireLoop = SpawnSlotLoop(S->FireLoopSlots, R.SoundVolume, false);
			}
			if (!PortalLoop)
			{
				PortalLoop = SpawnSlotLoop(S->PortalLoopSlots, R.SoundVolume * 0.8f, false);
			}
		}
	}
}

void UDLBreachEmergenceComponent::UpdateLights(float Alpha)
{
	const FDLBreachEmergenceRow& R = Row();
	Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
	if (FireLight) { FireLight->SetIntensity(R.FireLightIntensity_cd * Alpha); }
	if (MouthLight) { MouthLight->SetIntensity(R.MouthLightIntensity_cd * Alpha); }
	if (MouthMID) { MouthMID->SetScalarParameterValue(TEXT("Glow"), FMath::Min(R.MouthGlow, 6.f) * Alpha); }
}

void UDLBreachEmergenceComponent::UpdateDecal(float Reveal, float Glow)
{
	if (ScorchMID)
	{
		ScorchMID->SetScalarParameterValue(TEXT("Reveal"), FMath::Clamp(Reveal, 0.f, 1.f));
		ScorchMID->SetScalarParameterValue(TEXT("Glow"), FMath::Clamp(Glow, 0.f, 1.f));
	}
}

void UDLBreachEmergenceComponent::DestroyVisuals()
{
	if (!bVisualsSpawned) { return; }
	bVisualsSpawned = false;
	auto Kill = [](UActorComponent* C) { if (C) { C->DestroyComponent(); } };
	for (UFXSystemComponent* F : Flames) { Kill(F); }
	for (UFXSystemComponent* F : Embers) { Kill(F); }
	Flames.Reset(); FlameRing.Reset(); Embers.Reset();
	Kill(MouthSwirl); MouthSwirl = nullptr;
	Kill(RiseDust); RiseDust = nullptr;
	Kill(MouthPlane); MouthPlane = nullptr; MouthMID = nullptr;
	Kill(ScorchDecal); ScorchDecal = nullptr; ScorchMID = nullptr;
	Kill(FireLight); FireLight = nullptr;
	Kill(MouthLight); MouthLight = nullptr;
	if (FireLoop) { FireLoop->FadeOut(0.5f, 0.f); FireLoop = nullptr; }
	if (PortalLoop) { PortalLoop->FadeOut(0.5f, 0.f); PortalLoop = nullptr; }
	RingsLit = -1;
}

// ---- Local player feedback ---------------------------------------------------------------------------------

float UDLBreachEmergenceComponent::GetViewDistance() const
{
	const UWorld* W = GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) { return TNumericLimits<float>::Max(); }
	const FVector View = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation()
		: (PC->GetPawn() ? PC->GetPawn()->GetActorLocation() : FVector(TNumericLimits<float>::Max()));
	return FVector::Dist(View, GetOwner()->GetActorLocation());
}

void UDLBreachEmergenceComponent::UpdateLocalPlayerFeedback(float DeltaTime, double Elapsed)
{
	UWorld* W = GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	const FDLBreachEmergenceRow& R = Row();
	const APawn* Pawn = PC->GetPawn();
	const float Dist = Pawn ? FVector::Dist(Pawn->GetActorLocation(), GetOwner()->GetActorLocation()) : GetViewDistance();
	const float RadCm = R.TremorRadius_m * 100.f;
	const float Falloff = 1.f - FMath::SmoothStep(RadCm * 0.3f, RadCm, Dist);

	// Phase intensity: build-up with spikes, full while rising, a kick when it locks, a softer rumble when it sinks.
	float Phase01 = 0.f;
	switch (Phase)
	{
	case EDLBreachEmergePhase::Tremor:
	{
		const float A = static_cast<float>(Elapsed / FMath::Max(0.1f, R.TremorSeconds));
		const float Spike = FMath::Max(0.f, FMath::PerlinNoise1D(static_cast<float>(Elapsed) * 1.7f + Seed % 97)) * 0.4f;
		Phase01 = 0.25f + 0.5f * A + Spike;
		break;
	}
	case EDLBreachEmergePhase::Rise: Phase01 = 1.f; break;
	case EDLBreachEmergePhase::Closing: Phase01 = 0.4f; break;
	default: break;
	}
	ImpactKick = FMath::Max(0.f, ImpactKick - DeltaTime * 1.6f);
	const float Intensity = FMath::Clamp(FMath::Max(Phase01, ImpactKick * 1.6f) * Falloff, 0.f, 2.f);

	// Camera shake.
	const float ShakeScale = Intensity * R.ShakeScale * FMath::Max(0.f, CVarDLBreachShakeScale.GetValueOnGameThread());
	if (PC->PlayerCameraManager)
	{
		if (ShakeScale > 0.01f)
		{
			if (!ShakeInstance) { ShakeInstance = PC->PlayerCameraManager->StartCameraShake(UDLBreachTremorShake::StaticClass(), ShakeScale); }
			if (ShakeInstance) { ShakeInstance->ShakeScale = ShakeScale; }
		}
		else if (ShakeInstance && Phase >= EDLBreachEmergePhase::Ignite && ImpactKick <= 0.f)
		{
			PC->PlayerCameraManager->StopCameraShake(ShakeInstance, false);
			ShakeInstance = nullptr;
		}
	}

	// Controller rumble (player vibration setting applies through ForceFeedbackScale), refreshed 5x a second.
	RumbleAccum += DeltaTime;
	if (RumbleAccum >= 0.2f)
	{
		RumbleAccum = 0.f;
		const float Rumble = FMath::Clamp(Intensity * R.RumbleIntensity, 0.f, 1.f);
		if (Rumble > 0.02f) { PC->PlayDynamicForceFeedback(Rumble, 0.25f, true, false, true, false); }
	}

	// Rumble bed: 2D, follows the shake strength so it is felt everywhere in the radius, not only at the spot.
	if (TremorLoop)
	{
		const float Vol = (Phase == EDLBreachEmergePhase::Tremor || Phase == EDLBreachEmergePhase::Rise) ? FMath::Clamp(Intensity, 0.f, 1.f) * R.SoundVolume : 0.f;
		TremorLoop->AdjustVolume(0.15f, FMath::Max(Vol, 0.001f));
	}

	// Warning text once, for heroes inside the warning radius during the tremor / rise.
	if (!bWarned && (Phase == EDLBreachEmergePhase::Tremor || Phase == EDLBreachEmergePhase::Rise) && Dist < R.WarningRadius_m * 100.f)
	{
		ShowWarningIfInRange();
	}
}

void UDLBreachEmergenceComponent::ShowWarningIfInRange()
{
	bWarned = true;
	UWorld* W = GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	const ADLBreachPortal* P = GetPortal();
	const EDLBreachTier Tier = P ? P->GetTier() : EDLBreachTier::I;
	const FText TierText = FText::FromName(DLBreach::TierRowName(Tier));
	const FText Title = LOCTEXT("WarnTitle", "The ground trembles!");
	const FText Sub = DLBreach::IsRanked(Tier)
		? FText::Format(LOCTEXT("WarnRanked", "An {0}-rank Breach is tearing out of the earth. Brace yourselves!"), TierText)
		: FText::Format(LOCTEXT("WarnTier", "A Tier {0} Breach is breaking through nearby (level {1})."), TierText, FText::AsNumber(P ? P->GetBreachLevel() : 1));

	// One warning on screen at a time: replace an older one.
	TArray<UUserWidget*> Existing;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Existing, UDLBreachWarningWidget::StaticClass(), false);
	for (UUserWidget* Old : Existing) { if (Old) { Old->RemoveFromParent(); } }

	UClass* Cls = S->WarningWidgetClass.LoadSynchronous();
	if (!Cls) { Cls = UDLBreachWarningWidget::StaticClass(); }
	if (UDLBreachWarningWidget* Widget = CreateWidget<UDLBreachWarningWidget>(PC, Cls))
	{
		Widget->AddToPlayerScreen(50);
		Widget->ShowWarning(Title, Sub, Row().TierColour, S->WarningSeconds);
	}
}

void UDLBreachEmergenceComponent::StopLocalFeedback()
{
	if (ShakeInstance)
	{
		const UWorld* W = GetWorld();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (PC && PC->PlayerCameraManager) { PC->PlayerCameraManager->StopCameraShake(ShakeInstance, false); }
		ShakeInstance = nullptr;
	}
	if (TremorLoop) { TremorLoop->FadeOut(1.f, 0.f); TremorLoop = nullptr; }
}

// ---- Sound and marker ----------------------------------------------------------------------------------------

void UDLBreachEmergenceComponent::PlaySlotAt(const TArray<FName>& Slots, const FVector& Loc, float Volume)
{
	if (IsDedicatedServer()) { return; }
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const FName Slot = DLEmerge::FirstSlot(A, Slots);
	if (!Slot.IsNone()) { A->PlaySlotAtLocation(this, Slot, Loc, Volume, GetOwner()); }
}

UAudioComponent* UDLBreachEmergenceComponent::SpawnSlotLoop(const TArray<FName>& Slots, float Volume, bool b2D)
{
	if (IsDedicatedServer()) { return nullptr; }
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const FName Slot = DLEmerge::FirstSlot(A, Slots);
	if (Slot.IsNone()) { return nullptr; }
	UAudioComponent* C = b2D ? A->SpawnSlot2D(this, Slot, 1.f, 0.5f) : A->SpawnSlotAttached(Slot, GetOwner()->GetRootComponent(), NAME_None, 1.f, 1.f);
	if (C) { C->AdjustVolume(0.f, FMath::Max(Volume, 0.001f)); }
	return C;
}

void UDLBreachEmergenceComponent::EnsureMarker()
{
	if (Marker) { return; }
	const UDLBreachEmergenceSettings* S = UDLBreachEmergenceSettings::Get();
	Marker = NewObject<UDLMinimapMarkerComponent>(GetOwner(), TEXT("BreachMinimapMarker"));
	Marker->Kind = EDLMinimapMarkerKind::Breach;
	Marker->Icon = S->MarkerIcon;
	Marker->IconSize = S->MarkerIconSize;
	Marker->Priority = S->MarkerPriority;
	Marker->Color = Row().TierColour;
	Marker->RegisterComponent();
}

#undef LOCTEXT_NAMESPACE
