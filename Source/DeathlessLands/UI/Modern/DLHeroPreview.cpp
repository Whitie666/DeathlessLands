// DeathlessLands - fix pack ui_modern. See header.
#include "UI/Modern/DLHeroPreview.h"

#include "UI/Modern/DLUIModern.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "Input/CursorReply.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "ShowFlags.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "DLUIModern"

namespace DLHeroPreviewPrivate
{
	static TAutoConsoleVariable<int32> CVarHeroPreview(TEXT("dl.UI.HeroPreview"), 1,
		TEXT("ui_modern: 1 = picture of your hero in the inventory instead of the HERO placeholder. 0 = placeholder."));
	static TAutoConsoleVariable<int32> CVarHeroPreviewRes(TEXT("dl.UI.HeroPreviewRes"), 512,
		TEXT("ui_modern: hero picture height in pixels (width is half). 256..1024."));
	static TAutoConsoleVariable<float> CVarHeroPreviewExposure(TEXT("dl.UI.HeroPreviewExposure"), 0.3f,
		TEXT("ui_modern: exposure bias of the hero picture."));

	// Whitie 8 Dec: pictures, not a live 3D animation. The hero picture is taken when the inventory opens, while you
	// drag to turn it (at most 20 a second), and again when the look changes (checked once a second, no capture).
	static constexpr float DragShotSeconds = 0.05f;

	static uint32 LookSignature(const APawn* P)
	{
		if (!P) return 0;
		uint32 Hash = 0;
		auto AddActor = [&Hash](const AActor* A)
		{
			if (!A) return;
			Hash = HashCombine(Hash, GetTypeHash(A));
			TArray<UMeshComponent*, TInlineAllocator<16>> Meshes;
			A->GetComponents(Meshes);
			for (const UMeshComponent* M : Meshes)
			{
				if (!M || !M->IsVisible()) continue;
				if (const USkinnedMeshComponent* Sk = Cast<USkinnedMeshComponent>(M)) Hash = HashCombine(Hash, GetTypeHash(Sk->GetSkinnedAsset()));
				else if (const UStaticMeshComponent* St = Cast<UStaticMeshComponent>(M)) Hash = HashCombine(Hash, GetTypeHash(St->GetStaticMesh()));
				for (int32 i = 0; i < M->GetNumMaterials(); ++i) Hash = HashCombine(Hash, GetTypeHash(M->GetMaterial(i)));
			}
		};
		AddActor(P);
		TArray<AActor*> Attached;
		P->GetAttachedActors(Attached, true, true);
		for (const AActor* A : Attached) AddActor(A);
		return Hash;
	}
}

// =============================================================================================== capture
UTextureRenderTarget2D* UDLHeroPreviewCapture::Ensure(APawn* InPawn)
{
	using namespace DLHeroPreviewPrivate;
	if (IsRunningDedicatedServer() || !InPawn || CVarHeroPreview.GetValueOnGameThread() == 0)
	{
		Stop();
		return nullptr;
	}
	const int32 H = FMath::Clamp(CVarHeroPreviewRes.GetValueOnGameThread(), 256, 1024);
	if (!Target || Target->SizeY != H)
	{
		Target = NewObject<UTextureRenderTarget2D>(this);
		Target->RenderTargetFormat = RTF_RGBA8_SRGB;
		Target->ClearColor = FLinearColor(0.008f, 0.003f, 0.017f, 1.f);   // glass base plum
		Target->InitAutoFormat(H / 2, H);
		Target->UpdateResourceImmediate(true);
	}
	if (Pawn.Get() != InPawn && CaptureComp && IsValid(CaptureComp))
	{
		CaptureComp->DestroyComponent();
		CaptureComp = nullptr;
	}
	Pawn = InPawn;
	if (!CaptureComp || !IsValid(CaptureComp))
	{
		CaptureComp = NewObject<USceneCaptureComponent2D>(InPawn, NAME_None, RF_Transient);
		CaptureComp->SetUsingAbsoluteLocation(true);
		CaptureComp->SetUsingAbsoluteRotation(true);
		CaptureComp->SetUsingAbsoluteScale(true);
		CaptureComp->bCaptureEveryFrame = false;
		CaptureComp->bCaptureOnMovement = false;
		CaptureComp->bAlwaysPersistRenderingState = true;
		CaptureComp->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		CaptureComp->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		CaptureComp->FOVAngle = 30.f;
		CaptureComp->TextureTarget = Target;
		for (const TCHAR* Flag : { TEXT("Fog"), TEXT("VolumetricFog"), TEXT("Atmosphere"), TEXT("Cloud"), TEXT("MotionBlur"), TEXT("Bloom"),
			TEXT("LumenGlobalIllumination"), TEXT("LumenReflections"), TEXT("ScreenSpaceReflections"), TEXT("TemporalAA"), TEXT("LensFlares"), TEXT("Particles") })
		{
			const int32 Index = FEngineShowFlags::FindIndexByName(Flag);
			if (Index != INDEX_NONE) CaptureComp->ShowFlags.SetSingleFlag(Index, false);
		}
		CaptureComp->PostProcessSettings.bOverride_AutoExposureBias = true;
		CaptureComp->PostProcessSettings.AutoExposureBias = CVarHeroPreviewExposure.GetValueOnGameThread();
		CaptureComp->PostProcessSettings.bOverride_VignetteIntensity = true;
		CaptureComp->PostProcessSettings.VignetteIntensity = 0.f;
		CaptureComp->PostProcessBlendWeight = 1.f;
		CaptureComp->RegisterComponent();
	}
	return Target;
}

void UDLHeroPreviewCapture::Capture(float YawOffset, float Zoom)
{
	APawn* P = Pawn.Get();
	if (!P || !CaptureComp || !IsValid(CaptureComp) || !Target)
	{
		return;
	}
	// Frame the whole body: capsule height decides the distance (FOV 30, portrait aspect 1:2).
	float HalfHeight = 90.f;
	if (const ACharacter* C = Cast<ACharacter>(P))
	{
		if (const UCapsuleComponent* Cap = C->GetCapsuleComponent()) HalfHeight = Cap->GetScaledCapsuleHalfHeight();
	}
	const FVector Centre = P->GetActorLocation() + FVector(0.f, 0.f, HalfHeight * 0.08f);
	const float VFov = 2.f * FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(FMath::DegreesToRadians(30.f * 0.5f)) * 2.f)); // vertical FOV for 1:2
	const float Fit = (HalfHeight * 1.18f) / FMath::Tan(FMath::DegreesToRadians(VFov * 0.5f));
	const float Distance = FMath::Lerp(Fit, Fit * 0.55f, Zoom);
	const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(YawOffset, FVector::UpVector);
	const FVector Eye = Centre + Fwd * Distance + FVector(0.f, 0.f, HalfHeight * 0.12f + Zoom * HalfHeight * 0.45f);
	const FVector LookAt = Centre + FVector(0.f, 0.f, Zoom * HalfHeight * 0.5f);
	CaptureComp->SetWorldLocationAndRotation(Eye, (LookAt - Eye).Rotation());

	CaptureComp->ShowOnlyActors.Reset();
	CaptureComp->ShowOnlyActors.Add(P);
	TArray<AActor*> Attached;
	P->GetAttachedActors(Attached, true, true);
	for (AActor* A : Attached) if (A) CaptureComp->ShowOnlyActors.Add(A);
	CaptureComp->TextureTarget = Target;
	CaptureComp->CaptureScene();
}

void UDLHeroPreviewCapture::Stop()
{
	if (CaptureComp && IsValid(CaptureComp))
	{
		CaptureComp->DestroyComponent();
	}
	CaptureComp = nullptr;
	Pawn.Reset();
}

void UDLHeroPreviewCapture::BeginDestroy()
{
	// The component belongs to the pawn; drop it so no capture is left behind on the hero.
	if (CaptureComp && IsValid(CaptureComp) && !CaptureComp->IsBeingDestroyed())
	{
		CaptureComp->DestroyComponent();
	}
	CaptureComp = nullptr;
	Super::BeginDestroy();
}

// =============================================================================================== Slate
class SDLHeroPreview : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLHeroPreview) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UDLHeroPreviewWidget>, Owner)
		SLATE_ARGUMENT(FVector2D, DesiredSize)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Owner = Args._Owner;
		Desired = Args._DesiredSize;
		const UDLHeroPreviewWidget* O = Owner.Get();
		ChildSlot
		[
			SAssignNew(Image, SImage).Image(O ? O->GetBrush() : nullptr)
		];
	}

	virtual void Tick(const FGeometry& Geo, const double Now, const float Dt) override
	{
		SCompoundWidget::Tick(Geo, Now, Dt);
		if (UDLHeroPreviewWidget* O = Owner.Get()) O->TickPreview(Dt);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return Desired; }

	virtual FReply OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& E) override
	{
		if (E.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			bDragging = true;
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		return FReply::Unhandled();
	}
	virtual FReply OnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& E) override
	{
		if (bDragging && E.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			bDragging = false;
			return FReply::Handled().ReleaseMouseCapture();
		}
		return FReply::Unhandled();
	}
	virtual FReply OnMouseMove(const FGeometry& Geo, const FPointerEvent& E) override
	{
		if (bDragging)
		{
			if (UDLHeroPreviewWidget* O = Owner.Get()) O->AddYaw(-E.GetCursorDelta().X * 0.6f);
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}
	virtual FReply OnMouseWheel(const FGeometry& Geo, const FPointerEvent& E) override
	{
		if (UDLHeroPreviewWidget* O = Owner.Get()) O->AddZoom(E.GetWheelDelta() * 0.15f);
		return FReply::Handled();
	}
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& E) override { bDragging = false; }
	virtual FCursorReply OnCursorQuery(const FGeometry& Geo, const FPointerEvent& E) const override
	{
		return FCursorReply::Cursor(bDragging ? EMouseCursor::GrabHandClosed : EMouseCursor::GrabHand);
	}

	/** The picture changed (new render target or a new shot): repaint even under invalidation panels. */
	void Repaint() { if (Image.IsValid()) Image->Invalidate(EInvalidateWidgetReason::Paint); }

private:
	TSharedPtr<SImage> Image;
	TWeakObjectPtr<UDLHeroPreviewWidget> Owner;
	FVector2D Desired = FVector2D(150.f, 420.f);
	bool bDragging = false;
};

// =============================================================================================== UMG widget
TSharedRef<SWidget> UDLHeroPreviewWidget::RebuildWidget()
{
	Brush = FSlateBrush();
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.ImageSize = PreviewSize;
	Brush.TintColor = FSlateColor(DLUIModern::GlassBase());
	Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(12.f, 12.f, 12.f, 12.f), FSlateColor(DLUIModern::InnerLine()), 1.f);
	MyPreview = SNew(SDLHeroPreview).Owner(this).DesiredSize(PreviewSize);
	bNeedShot = true;
	return MyPreview.ToSharedRef();
}

void UDLHeroPreviewWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyPreview.Reset();
	if (Capture) Capture->Stop();
}

void UDLHeroPreviewWidget::AddYaw(float Delta)
{
	YawOffset = FMath::Fmod(YawOffset + Delta, 360.f);
	bNeedShot = true;
}

void UDLHeroPreviewWidget::AddZoom(float Delta)
{
	Zoom = FMath::Clamp(Zoom + Delta, 0.f, 1.f);
	bNeedShot = true;
}

void UDLHeroPreviewWidget::TickPreview(float DeltaTime)
{
	using namespace DLHeroPreviewPrivate;
	// Only reached while the widget is painted (inventory open), so nothing runs while it is closed.
	const double Now = FPlatformTime::Seconds();
	if (Now - LastTickTime > 0.5)
	{
		bNeedShot = true;   // window (re)opened: fresh picture
	}
	LastTickTime = Now;
	const APlayerController* PC = GetOwningPlayer();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	if (!Capture)
	{
		Capture = NewObject<UDLHeroPreviewCapture>(this);
	}
	UTextureRenderTarget2D* RT = Capture->Ensure(Pawn);
	if (!RT)
	{
		return;
	}
	if (Brush.GetResourceObject() != RT)
	{
		Brush.SetResourceObject(RT);
		Brush.TintColor = FSlateColor(FLinearColor::White);
		bNeedShot = true;
	}
	ShotCooldown -= DeltaTime;
	LookCheckLeft -= DeltaTime;
	if (LookCheckLeft <= 0.f)
	{
		LookCheckLeft = 1.f;
		const uint32 Sig = LookSignature(Pawn);
		if (Sig != LastSignature)
		{
			LastSignature = Sig;
			bNeedShot = true;
			ExtraShotIn = 1.5f;   // meshes of a new item stream in: one more picture a moment later
		}
	}
	if (ExtraShotIn > 0.f && (ExtraShotIn -= DeltaTime) <= 0.f)
	{
		bNeedShot = true;
	}
	if (bNeedShot && ShotCooldown <= 0.f)
	{
		Capture->Capture(YawOffset, Zoom);
		if (MyPreview.IsValid()) MyPreview->Repaint();
		bNeedShot = false;
		ShotCooldown = DragShotSeconds;
	}
}

#if WITH_EDITOR
const FText UDLHeroPreviewWidget::GetPaletteCategory()
{
	return LOCTEXT("PaletteCategory", "Deathless");
}
#endif

#undef LOCTEXT_NAMESPACE
