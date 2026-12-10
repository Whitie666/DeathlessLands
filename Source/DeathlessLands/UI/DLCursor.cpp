// DeathlessLands - site_cursor pack. See header.
#include "UI/DLCursor.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"   // playtest_8dec_b
#include "Engine/Texture2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/DrawElements.h"
#include "UnrealClient.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SLeafWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLCursor, Log, All);

namespace DLCursorPrivate
{
	static TAutoConsoleVariable<int32> CVarSiteCursor(TEXT("dl.UI.SiteCursor"), 1,
		TEXT("site_cursor: 1 = the website's gold arrow is the game's cursor (read at game start)."), ECVF_Default);
	static TAutoConsoleVariable<float> CVarCursorScale(TEXT("dl.UI.CursorScale"), 1.15f,
		TEXT("site_cursor: cursor size multiplier on top of the UI scale (Interface size)."), ECVF_Default);
	static TAutoConsoleVariable<int32> CVarCursorTrail(TEXT("dl.UI.CursorTrail"), 1,
		TEXT("site_cursor: 1 = purple / gold spark trail behind the mouse."), ECVF_Default);
	static TAutoConsoleVariable<int32> CVarHotspotCentered(TEXT("dl.UI.CursorHotspotCentered"), 1,
		TEXT("site_cursor: 1 = software cursor widgets are centred on the mouse (arrow tip at the widget centre)."), ECVF_Default);

	static const TCHAR* CursorPath = TEXT("/Game/UI/Cursor/T_DL_Cursor.T_DL_Cursor");
	static const TCHAR* HoverPath = TEXT("/Game/UI/Cursor/T_DL_CursorHover.T_DL_CursorHover");
	static const TCHAR* SparkPath = TEXT("/Game/UI/Cursor/T_DL_CursorSpark.T_DL_CursorSpark");
	static constexpr float BaseUnits = 32.f;          // the site cursor is 32 px
	static constexpr float HotspotUnits = 2.f;        // site.css: hotspot 2 2
	static constexpr int32 MaxSparks = 120;
}

// ============================================================================= cursor widget

void UDLCursorWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree || WidgetTree->RootWidget) return;
	Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DL_CursorBox"));
	Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("DL_CursorImage"));
	Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	Box->AddChild(Image);
	Box->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Box;
}

void UDLCursorWidget::Setup(UTexture2D* Texture, float SizeUnits)
{
	Tex = Texture;
	if (Image && Tex) Image->SetBrushFromTexture(Tex, false);
	SetSize(SizeUnits);
}

void UDLCursorWidget::SetSize(float SizeUnits)
{
	using namespace DLCursorPrivate;
	Size = FMath::Clamp(SizeUnits, 12.f, 96.f);
	if (!Box || !Image) return;
	Image->SetDesiredSizeOverride(FVector2D(Size, Size));
	const float Hot = HotspotUnits * Size / BaseUnits;
	if (USizeBoxSlot* S = Cast<USizeBoxSlot>(Image->Slot))
	{
		S->SetHorizontalAlignment(HAlign_Left);
		S->SetVerticalAlignment(VAlign_Top);
		// Centred: the box is twice the arrow and the tip sits on its centre. Top-left: the tip on the box corner.
		S->SetPadding(CVarHotspotCentered.GetValueOnGameThread() != 0 ? FMargin(Size - Hot, Size - Hot, 0.f, 0.f) : FMargin(0.f));
	}
	if (CVarHotspotCentered.GetValueOnGameThread() == 0)
	{
		Image->SetRenderTranslation(FVector2D(-Hot, -Hot));
	}
	const float BoxSize = CVarHotspotCentered.GetValueOnGameThread() != 0 ? Size * 2.f : Size;
	Box->SetWidthOverride(BoxSize);
	Box->SetHeightOverride(BoxSize);
}

// ============================================================================= spark trail

class SDLCursorTrail : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDLCursorTrail) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, UTexture2D* Spark)
	{
		SparkBrush.SetResourceObject(Spark);
		SparkBrush.ImageSize = FVector2D(32.f, 32.f);
		SparkBrush.DrawAs = ESlateBrushDrawType::Image;
		Gold = FLinearColor::FromSRGBColor(FColor(255, 214, 130));
		Violet = FLinearColor::FromSRGBColor(FColor(190, 130, 255));
		SetVisibility(EVisibility::HitTestInvisible);
		SetCanTick(true);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override
	{
		using namespace DLCursorPrivate;
		const float Steps = FMath::Clamp(DeltaTime * 60.f, 0.f, 4.f);   // the site moves sparks per 60 Hz frame
		for (int32 i = Sparks.Num() - 1; i >= 0; --i)
		{
			FSpark& P = Sparks[i];
			P.Life -= 0.028f * Steps;
			if (P.Life <= 0.f) { Sparks.RemoveAtSwap(i, 1, EAllowShrinking::No); continue; }
			P.Pos += P.Vel * Steps;
		}

		const bool bOn = CVarCursorTrail.GetValueOnGameThread() != 0 && CursorShown();
		const FVector2D Abs = FSlateApplication::Get().GetCursorPos();
		if (!bOn || !Geometry.IsUnderLocation(Abs))
		{
			bHasLast = false;
			return;
		}
		// Absolute (desktop px) -> local units of this full-screen overlay: the trail follows the Interface size too.
		const FVector2D Local = Geometry.AbsoluteToLocal(Abs);
		if (bHasLast && Local.Equals(Last, 0.25)) return;
		const int32 N = bHasLast ? FMath::Min(6, 1 + FMath::FloorToInt((Local - Last).Size() / 9.f)) : 1;
		for (int32 i = 0; i < N; ++i)
		{
			const float T = static_cast<float>(i) / N;
			FSpark P;
			P.Pos = bHasLast ? FMath::Lerp(Last, Local, T) : Local;
			P.Vel = FVector2D(FMath::FRandRange(-0.3f, 0.3f), FMath::FRandRange(-0.3f, 0.3f) + 0.25f);
			P.Radius = 1.2f + FMath::FRand() * 2.2f;
			P.bGold = FMath::FRand() < 0.3f;
			Sparks.Add(P);
		}
		if (Sparks.Num() > MaxSparks) Sparks.RemoveAt(0, Sparks.Num() - MaxSparks, EAllowShrinking::No);
		Last = Local;
		bHasLast = true;
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& WidgetStyle, bool) const override
	{
		if (!SparkBrush.GetResourceObject()) return LayerId;
		for (const FSpark& P : Sparks)
		{
			const float R = P.Radius * (0.4f + P.Life * 0.8f) * 3.f;   // site: gradient radius r * 3
			FLinearColor C = P.bGold ? Gold : Violet;
			C.A = 0.9f * P.Life;                                       // colours <= 1: same in SDR and HDR
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				Geometry.ToPaintGeometry(FVector2f(R * 2.f, R * 2.f), FSlateLayoutTransform(FVector2f(P.Pos.X - R, P.Pos.Y - R))),
				&SparkBrush, ESlateDrawEffect::None, C * WidgetStyle.GetColorAndOpacityTint());
		}
		return LayerId + 1;
	}

private:
	struct FSpark { FVector2D Pos; FVector2D Vel; float Life = 1.f; float Radius = 2.f; bool bGold = false; };

	static bool CursorShown()
	{
		const UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr;
		const FViewport* VP = GVC ? GVC->Viewport : nullptr;
		if (!VP || !VP->IsCursorVisible() || !VP->HasFocus()) return false;
		// playtest_8dec_b (Whitie 8 Dec: sparks on the ground while no cursor shows): the viewport keeps reporting a
		// visible cursor while the game hides it and steers the camera with the mouse, so the local player controller
		// decides: no trail unless it shows the mouse cursor (menus, windows, Left Alt cursor mode).
		if (const UWorld* World = GVC->GetWorld())
		{
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				if (!PC->ShouldShowMouseCursor()) return false;
			}
		}
		return true;
	}

	FSlateBrush SparkBrush;
	FLinearColor Gold, Violet;
	TArray<FSpark> Sparks;
	FVector2D Last = FVector2D::ZeroVector;
	bool bHasLast = false;
};

// ============================================================================= subsystem

bool UDLCursorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !GIsEditor && !IsRunningDedicatedServer() && !IsRunningCommandlet();
}

void UDLCursorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (DLCursorPrivate::CVarSiteCursor.GetValueOnGameThread() == 0) return;
	// The game viewport does not exist yet when the game instance starts: wait for it, then keep the size in step
	// with the window / Interface size twice a second (cheap: one float compare).
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UDLCursorSubsystem::TickInstall), 0.5f);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UDLCursorSubsystem::HandlePostLoadMap);
}

void UDLCursorSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	if (Trail.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Trail.ToSharedRef());
	}
	Trail.Reset();
	CursorWidget = HoverWidget = nullptr;
	Super::Deinitialize();
}

float UDLCursorSubsystem::CurrentSize() const
{
	float DPI = 1.f;
	if (const UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr)
	{
		FVector2D ViewSize(1920.f, 1080.f);
		GVC->GetViewportSize(ViewSize);
		DPI = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(FMath::RoundToInt(ViewSize.X), FMath::RoundToInt(ViewSize.Y)));
	}
	return DLCursorPrivate::BaseUnits * FMath::Max(DPI, 0.1f) * FMath::Clamp(DLCursorPrivate::CVarCursorScale.GetValueOnGameThread(), 0.5f, 3.f);
}

bool UDLCursorSubsystem::TickInstall(float /*DeltaTime*/)
{
	if (!bInstalled)
	{
		Install();
		return true;   // keep ticking: size follow-up
	}
	const float NewSize = CurrentSize();
	if (!FMath::IsNearlyEqual(NewSize, LastSize, 0.25f))
	{
		LastSize = NewSize;
		if (CursorWidget) CursorWidget->SetSize(NewSize);
		if (HoverWidget) HoverWidget->SetSize(NewSize);
	}
	return true;
}

bool UDLCursorSubsystem::Install()
{
	using namespace DLCursorPrivate;
	UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr;
	UGameInstance* GI = GetGameInstance();
	if (!GVC || !GI || !GVC->Viewport) return false;

	CursorTex = LoadObject<UTexture2D>(nullptr, CursorPath);
	HoverTex = LoadObject<UTexture2D>(nullptr, HoverPath);
	SparkTex = LoadObject<UTexture2D>(nullptr, SparkPath);
	bInstalled = true;   // one try: missing art is logged once, the OS cursor stays
	if (!CursorTex)
	{
		UE_LOG(LogDLCursor, Warning, TEXT("[DLCursor] textures missing (%s): run Tools/cursor/import_cursor.py. OS cursor kept."), CursorPath);
		return false;
	}

	LastSize = CurrentSize();
	CursorWidget = CreateWidget<UDLCursorWidget>(GI, UDLCursorWidget::StaticClass());
	CursorWidget->Setup(CursorTex, LastSize);
	HoverWidget = CreateWidget<UDLCursorWidget>(GI, UDLCursorWidget::StaticClass());
	HoverWidget->Setup(HoverTex ? HoverTex.Get() : CursorTex.Get(), LastSize);

	// Forced: every cursor shape the UI asks for is the site arrow (text beams and resize arrows too); buttons get the rose one.
	for (int32 i = 0; i < EMouseCursor::TotalCursorCount; ++i)
	{
		const EMouseCursor::Type Type = static_cast<EMouseCursor::Type>(i);
		if (Type == EMouseCursor::None || Type == EMouseCursor::Custom) continue;
		const bool bHover = Type == EMouseCursor::Hand || Type == EMouseCursor::GrabHand || Type == EMouseCursor::GrabHandClosed;
		GVC->SetSoftwareCursorWidget(Type, bHover ? HoverWidget.Get() : CursorWidget.Get());
	}
	GVC->SetUseSoftwareCursorWidgets(true);
	AddTrail();
	UE_LOG(LogDLCursor, Log, TEXT("[DLCursor] site cursor on (%.0f units, trail %d)."), LastSize, CVarCursorTrail.GetValueOnGameThread());
	return true;
}

void UDLCursorSubsystem::AddTrail()
{
	UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr;
	if (!GVC || !SparkTex) return;
	if (!Trail.IsValid())
	{
		SAssignNew(Trail, SDLCursorTrail, SparkTex.Get());
	}
	GVC->RemoveViewportWidgetContent(Trail.ToSharedRef());   // never twice
	GVC->AddViewportWidgetContent(Trail.ToSharedRef(), 100000);   // above every window, takes no clicks
}

void UDLCursorSubsystem::HandlePostLoadMap(UWorld* /*World*/)
{
	// Travel clears the viewport's widgets: put the trail back. Cursor widgets live in the viewport client and stay.
	if (bInstalled && CursorWidget) AddTrail();
}
