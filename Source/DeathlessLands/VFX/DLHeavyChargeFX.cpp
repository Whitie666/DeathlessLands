// DeathlessLands - see header (fix pack playtest_8dec_b).
#include "VFX/DLHeavyChargeFX.h"
#include "Abilities/DLSkillCueLibrary.h"
#include "Animation/DLHeroAnimSettings.h"
#include "Audio/DLSoundLibrary.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Particles/ParticleSystemComponent.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

namespace DLHeavyChargeFXPrivate
{
	static TAutoConsoleVariable<int32> CVarChargeFX(TEXT("dl.Heavy.ChargeFX"), 1,
		TEXT("1 = sound + glow while the heavy attack charges, burst on release. 0 = off."));
	static TAutoConsoleVariable<int32> CVarChargeBar(TEXT("dl.Heavy.ChargeBar"), 1,
		TEXT("1 = charge bar under the crosshair while the local hero charges a heavy attack. 0 = off."));
	static TAutoConsoleVariable<float> CVarChargeBarY(TEXT("dl.Heavy.ChargeBarY"), 0.62f,
		TEXT("Charge bar height on screen (0 top .. 1 bottom)."));

	static const FName HeavyChargeSkillId(TEXT("HeavyAttack"));
	static const FName Phys(TEXT("phys"));

	static float MaxChargeSec()
	{
		return FMath::Max(0.05f, UDLHeroAnimSettings::Get()->HeavyMaxChargeSec);
	}
	static bool IsServerOnly(const UWorld* W)
	{
		return !W || W->GetNetMode() == NM_DedicatedServer;
	}
}
using namespace DLHeavyChargeFXPrivate;

// ================================================================================================ component

UDLHeavyChargeFXComponent::UDLHeavyChargeFXComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(false);
}

UDLHeavyChargeFXComponent* UDLHeavyChargeFXComponent::Find(ACharacter* Hero, bool bCreate)
{
	if (!Hero || IsServerOnly(Hero->GetWorld())) return nullptr;
	UDLHeavyChargeFXComponent* C = Hero->FindComponentByClass<UDLHeavyChargeFXComponent>();
	if (!C && bCreate)
	{
		C = NewObject<UDLHeavyChargeFXComponent>(Hero, TEXT("DLHeavyChargeFX"), RF_Transient);
		C->RegisterComponent();
	}
	return C;
}

void UDLHeavyChargeFXComponent::OnChargeStart(ACharacter* Hero)
{
	if (UDLHeavyChargeFXComponent* C = Find(Hero, true)) C->Begin();
}

void UDLHeavyChargeFXComponent::OnChargeRelease(ACharacter* Hero)
{
	if (UDLHeavyChargeFXComponent* C = Find(Hero, false); C && C->StartTime >= 0.0) C->Finish(true);
}

void UDLHeavyChargeFXComponent::OnChargeCancel(ACharacter* Hero)
{
	if (UDLHeavyChargeFXComponent* C = Find(Hero, false); C && C->StartTime >= 0.0) C->Finish(false);
}

float UDLHeavyChargeFXComponent::GetChargeFrac() const
{
	const UWorld* W = GetWorld();
	if (StartTime < 0.0 || !W) return -1.f;
	return FMath::Clamp(static_cast<float>((W->GetTimeSeconds() - StartTime) / MaxChargeSec()), 0.f, 1.f);
}

float UDLHeavyChargeFXComponent::GetSinceRelease() const
{
	const UWorld* W = GetWorld();
	return W ? static_cast<float>(W->GetTimeSeconds() - ReleaseTime) : 1000.f;
}

USceneComponent* UDLHeavyChargeFXComponent::FXAttach() const
{
	const ACharacter* Hero = Cast<ACharacter>(GetOwner());
	return Hero ? static_cast<USceneComponent*>(Hero->GetMesh()) : nullptr;
}

void UDLHeavyChargeFXComponent::Begin()
{
	Finish(false);
	const UWorld* W = GetWorld();
	if (!W) return;
	StartTime = W->GetTimeSeconds();
	bFullPinged = false;
	SetComponentTickEnabled(true);
	if (CVarChargeFX.GetValueOnGameThread() == 0) return;

	USceneComponent* Mesh = FXAttach();
	if (!Mesh) return;
	Loop = UDLSoundLibrary::SpawnSkillLoop(HeavyChargeSkillId, TEXT("Charge"), Phys, Mesh);
	if (Loop) Loop->SetVolumeMultiplier(0.35f);
	Glow = UDLSkillCueLibrary::SpawnSlotAttached(this, HeavyChargeSkillId, TEXT("Aura"), Phys, Mesh, 0.45f);
	if (Glow)
	{
		USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(Mesh);
		static const FName Hand(TEXT("hand_r"));
		if (Skel && Skel->DoesSocketExist(Hand))
		{
			Glow->AttachToComponent(Skel, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Hand);
		}
	}
}

void UDLHeavyChargeFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (StartTime < 0.0)
	{
		if (GetSinceRelease() > 1.f) SetComponentTickEnabled(false);
		return;
	}
	const float Frac = GetChargeFrac();
	if (Loop) Loop->SetVolumeMultiplier(0.35f + 0.65f * Frac);
	if (Loop) Loop->SetPitchMultiplier(0.9f + 0.3f * Frac);
	if (Frac >= 1.f && !bFullPinged)
	{
		bFullPinged = true;
		if (CVarChargeFX.GetValueOnGameThread() != 0)
		{
			if (USceneComponent* Mesh = FXAttach())
			{
				UDLSkillCueLibrary::SpawnSlotAttached(this, HeavyChargeSkillId, TEXT("Cast"), Phys, Mesh, 0.5f);
			}
			if (const AActor* Owner = GetOwner())
			{
				UDLSoundLibrary::PlaySkillSound(this, HeavyChargeSkillId, TEXT("Cast"), Phys, Owner->GetActorLocation());
			}
		}
	}
	// Safety: no release or cancel came (lost packet, ability ended elsewhere).
	if ((GetWorld()->GetTimeSeconds() - StartTime) > MaxChargeSec() + 2.5) Finish(false);
}

void UDLHeavyChargeFXComponent::Finish(bool bReleased)
{
	const float Frac = GetChargeFrac();
	if (Loop) { UDLSoundLibrary::StopWithFade(Loop, bReleased ? 0.08f : 0.25f); Loop = nullptr; }
	if (Glow) { Glow->Deactivate(); Glow = nullptr; }
	const bool bWasCharging = StartTime >= 0.0;
	StartTime = -1.0;
	if (!bWasCharging) return;
	if (const UWorld* W = GetWorld()) ReleaseTime = W->GetTimeSeconds();
	LastReleaseFrac = FMath::Max(0.f, Frac);
	if (!bReleased || CVarChargeFX.GetValueOnGameThread() == 0) return;

	// A quick tap is the normal heavy: its own swing sound is enough. Any real charge gets the burst.
	const float TapFrac = UDLHeroAnimSettings::Get()->HeavyTapSec / MaxChargeSec();
	if (Frac <= TapFrac) return;
	const AActor* Owner = GetOwner();
	if (!Owner) return;
	const FVector Fwd = Owner->GetActorForwardVector();
	const FVector At = Owner->GetActorLocation() + Fwd * 110.f + FVector(0, 0, 30.f);
	const float Scale = 0.7f + 0.8f * Frac;
	UDLSkillCueLibrary::SpawnSlotAtLocation(this, HeavyChargeSkillId, TEXT("Cast"), Phys, At, Fwd.Rotation(), Scale);
	if (Frac >= 0.5f)
	{
		UDLSkillCueLibrary::SpawnSlotAtLocation(this, HeavyChargeSkillId, TEXT("Impact"), Phys, At, Fwd.Rotation(), Scale * 0.8f);
	}
	UDLSoundLibrary::PlaySkillSound(this, HeavyChargeSkillId, TEXT("Cast"), Phys, At);
	if (Frac >= 0.5f)
	{
		UDLSoundLibrary::PlaySkillSound(this, HeavyChargeSkillId, TEXT("Impact"), Phys, At);
	}
}

void UDLHeavyChargeFXComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Loop) { Loop->Stop(); Loop = nullptr; }
	if (Glow) { Glow->Deactivate(); Glow = nullptr; }
	StartTime = -1.0;
	Super::EndPlay(EndPlayReason);
}

// ================================================================================================ bar

namespace DLHeavyChargeFXPrivate
{
	class SDLChargeBar : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDLChargeBar) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, UDLChargeBarSubsystem* InOwner)
		{
			Owner = InOwner;
			SetVisibility(EVisibility::HitTestInvisible);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
			int32 LayerId, const FWidgetStyle& Style, bool) const override
		{
			const UDLChargeBarSubsystem* S = Owner.Get();
			float Alpha = 0.f; bool bFull = false;
			const float Frac = S ? S->GetBarFrac(Alpha, bFull) : -1.f;
			if (Frac < 0.f || Alpha <= 0.01f) return LayerId;

			// Royal look: dark rounded track with a thin gold rim, gold fill that turns bright and pulses when full.
			static const FSlateRoundedBoxBrush Track(FLinearColor(0.012f, 0.006f, 0.022f, 0.85f), 7.f, FLinearColor(0.55f, 0.38f, 0.12f, 1.f), 1.f);
			static const FSlateRoundedBoxBrush Fill(FLinearColor::White, 5.f);
			static const FSlateRoundedBoxBrush Glow(FLinearColor::White, 10.f);

			const FVector2D Size(G.GetLocalSize());
			const FVector2D BarSz(FMath::Clamp(Size.X * 0.13, 160.0, 320.0), 14.0);
			const FVector2D TL(Size.X * 0.5 - BarSz.X * 0.5, Size.Y * FMath::Clamp(CVarChargeBarY.GetValueOnGameThread(), 0.05f, 0.95f));
			const float T = static_cast<float>(FPlatformTime::Seconds());
			const float Pulse = bFull ? 0.75f + 0.25f * FMath::Sin(T * 12.f) : 1.f;

			if (bFull)
			{
				FLinearColor GC(1.f, 0.78f, 0.35f, 0.35f * Alpha * Pulse);
				FSlateDrawElement::MakeBox(Out, LayerId, G.ToPaintGeometry(FVector2f(BarSz + FVector2D(12, 12)), FSlateLayoutTransform(FVector2f(TL - FVector2D(6, 6)))),
					&Glow, ESlateDrawEffect::None, GC * Style.GetColorAndOpacityTint());
			}
			FSlateDrawElement::MakeBox(Out, LayerId + 1, G.ToPaintGeometry(FVector2f(BarSz), FSlateLayoutTransform(FVector2f(TL))),
				&Track, ESlateDrawEffect::None, FLinearColor(1, 1, 1, Alpha) * Style.GetColorAndOpacityTint());
			const FVector2D Inner = BarSz - FVector2D(4, 4);
			const double W = FMath::Max(0.0, Inner.X * Frac);
			if (W > 1.0)
			{
				const FLinearColor Dim(0.62f, 0.40f, 0.10f, 1.f), Bright(1.f, 0.86f, 0.45f, 1.f);
				FLinearColor C = FLinearColor::LerpUsingHSV(Dim, Bright, Frac);
				C = C * Pulse; C.A = Alpha;
				FSlateDrawElement::MakeBox(Out, LayerId + 2, G.ToPaintGeometry(FVector2f(W, Inner.Y), FSlateLayoutTransform(FVector2f(TL + FVector2D(2, 2)))),
					&Fill, ESlateDrawEffect::None, C * Style.GetColorAndOpacityTint());
			}
			// Small notch where a press stops being a tap (below it the swing is the plain heavy).
			const float TapFrac = UDLHeroAnimSettings::Get()->HeavyTapSec / MaxChargeSec();
			if (TapFrac > 0.f && TapFrac < 1.f)
			{
				const FVector2D N(TL.X + 2 + Inner.X * TapFrac, TL.Y + 2);
				TArray<FVector2f> Line = { FVector2f(N), FVector2f(N + FVector2D(0, Inner.Y)) };
				FSlateDrawElement::MakeLines(Out, LayerId + 3, G.ToPaintGeometry(), Line, ESlateDrawEffect::None,
					FLinearColor(0.f, 0.f, 0.f, 0.6f * Alpha), true, 1.f);
			}
			return LayerId + 4;
		}

	private:
		TWeakObjectPtr<UDLChargeBarSubsystem> Owner;
	};
}

UWorld* UDLChargeBarSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

void UDLChargeBarSubsystem::Deinitialize()
{
	if (Bar.IsValid() && AddedTo.IsValid()) AddedTo->RemoveViewportWidgetContent(Bar.ToSharedRef());
	Bar.Reset();
	AddedTo.Reset();
	Super::Deinitialize();
}

void UDLChargeBarSubsystem::Tick(float /*DeltaTime*/)
{
	ULocalPlayer* LP = GetLocalPlayer();
	UGameViewportClient* GVC = LP ? LP->ViewportClient.Get() : nullptr;
	if (!GVC || IsRunningDedicatedServer()) return;
	if (!Bar.IsValid())
	{
		Bar = SNew(DLHeavyChargeFXPrivate::SDLChargeBar, this);
	}
	// Re-added after a map change (the viewport content is cleared then).
	if (AddedTo.Get() != GVC || !Bar->GetParentWidget().IsValid())
	{
		GVC->RemoveViewportWidgetContent(Bar.ToSharedRef());
		GVC->AddViewportWidgetContent(Bar.ToSharedRef(), 40);
		AddedTo = GVC;
	}
}

float UDLChargeBarSubsystem::GetBarFrac(float& OutAlpha, bool& bOutFull) const
{
	OutAlpha = 0.f; bOutFull = false;
	if (CVarChargeBar.GetValueOnGameThread() == 0) return -1.f;
	const ULocalPlayer* LP = GetLocalPlayer();
	const APlayerController* PC = LP ? LP->GetPlayerController(LP->GetWorld()) : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UDLHeavyChargeFXComponent* C = Pawn ? Pawn->FindComponentByClass<UDLHeavyChargeFXComponent>() : nullptr;
	if (!C) return -1.f;
	const float Frac = C->GetChargeFrac();
	if (Frac >= 0.f)
	{
		OutAlpha = FMath::Clamp(Frac * 6.f, 0.f, 1.f);   // fades in over the first moment, so taps barely flash it
		bOutFull = Frac >= 1.f;
		return Frac;
	}
	const float Since = C->GetSinceRelease();
	if (Since < 0.35f)
	{
		OutAlpha = 1.f - Since / 0.35f;
		return C->GetLastReleaseFrac();
	}
	return -1.f;
}
