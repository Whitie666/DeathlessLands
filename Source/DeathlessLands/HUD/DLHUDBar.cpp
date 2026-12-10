// DeathlessLands - see header.

#include "HUD/DLHUDBar.h"
#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace DLHUDBarParams
{
	static const FName Fill(TEXT("Fill"));
	static const FName Lag(TEXT("Lag"));
	static const FName Shield(TEXT("Shield"));
	static const FName ColorA(TEXT("ColorA"));
	static const FName ColorB(TEXT("ColorB"));
	static const FName Pulse(TEXT("Pulse"));
	static constexpr float TimerRate = 1.f / 30.f;
}

void FDLHUDBar::Init(UImage* InImage, const FLinearColor& ColorA, const FLinearColor& ColorB)
{
	MID = InImage ? InImage->GetDynamicMaterial() : nullptr;
	SetColors(ColorA, ColorB);
	if (UMaterialInstanceDynamic* M = MID.Get())
	{
		M->SetScalarParameterValue(DLHUDBarParams::Fill, Fill);
		M->SetScalarParameterValue(DLHUDBarParams::Lag, Lag);
	}
}

void FDLHUDBar::SetColors(const FLinearColor& ColorA, const FLinearColor& ColorB)
{
	if (UMaterialInstanceDynamic* M = MID.Get())
	{
		M->SetVectorParameterValue(DLHUDBarParams::ColorA, ColorA);
		M->SetVectorParameterValue(DLHUDBarParams::ColorB, ColorB);
	}
}

void FDLHUDBar::SetShield(float ShieldFraction)
{
	if (UMaterialInstanceDynamic* M = MID.Get())
	{
		M->SetScalarParameterValue(DLHUDBarParams::Shield, FMath::Clamp(ShieldFraction, 0.f, 1.f));
	}
}

void FDLHUDBar::SetPulse(float Pulse)
{
	if (UMaterialInstanceDynamic* M = MID.Get())
	{
		M->SetScalarParameterValue(DLHUDBarParams::Pulse, Pulse);
	}
}

void FDLHUDBar::SetFraction(UUserWidget* Owner, float NewFill, bool bInstant)
{
	NewFill = FMath::Clamp(FMath::IsFinite(NewFill) ? NewFill : 0.f, 0.f, 1.f);
	UMaterialInstanceDynamic* M = MID.Get();
	if (!M)
	{
		Fill = Lag = NewFill;
		return;
	}
	const bool bDrop = NewFill < Fill - KINDA_SMALL_NUMBER;
	Fill = NewFill;
	M->SetScalarParameterValue(DLHUDBarParams::Fill, Fill);

	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (bInstant || !World)
	{
		Lag = Fill;
		M->SetScalarParameterValue(DLHUDBarParams::Lag, Lag);
		if (World) { World->GetTimerManager().ClearTimer(LagTimer); }
		return;
	}
	if (!bDrop)
	{
		Lag = FMath::Max(Lag, Fill); // a heal under a draining chunk keeps the chunk
		M->SetScalarParameterValue(DLHUDBarParams::Lag, Lag);
		return;
	}
	// A drop: keep the old value as the lag chunk, restart the delay, start the drain timer if idle.
	LagStartTime = World->GetRealTimeSeconds() + LagDelay;
	if (!World->GetTimerManager().IsTimerActive(LagTimer))
	{
		TWeakObjectPtr<UUserWidget> WeakOwner(Owner);
		World->GetTimerManager().SetTimer(LagTimer, FTimerDelegate::CreateWeakLambda(Owner, [this, WeakOwner]()
		{
			TickLag(WeakOwner.Get());
		}), DLHUDBarParams::TimerRate, true);
	}
}

void FDLHUDBar::TickLag(UUserWidget* Owner)
{
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	UMaterialInstanceDynamic* M = MID.Get();
	if (!World || !M)
	{
		return;
	}
	if (World->GetRealTimeSeconds() >= LagStartTime)
	{
		Lag = FMath::Max(Fill, Lag - LagSpeed * DLHUDBarParams::TimerRate);
		M->SetScalarParameterValue(DLHUDBarParams::Lag, Lag);
	}
	if (Lag <= Fill + KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().ClearTimer(LagTimer);
	}
}

void FDLHUDBar::Stop(UUserWidget* Owner)
{
	if (UWorld* World = Owner ? Owner->GetWorld() : nullptr)
	{
		World->GetTimerManager().ClearTimer(LagTimer);
	}
}

FText DLFormatCompact(double Value)
{
	const double A = FMath::Abs(Value);
	FNumberFormattingOptions One;
	One.MinimumFractionalDigits = 0;
	One.MaximumFractionalDigits = 1;
	FNumberFormattingOptions Two;
	Two.MaximumFractionalDigits = 2;
	if (A >= 1.0e9) { return FText::Format(NSLOCTEXT("DLHUD", "Bn", "{0}B"), FText::AsNumber(Value / 1.0e9, &Two)); }
	if (A >= 1.0e6) { return FText::Format(NSLOCTEXT("DLHUD", "Mn", "{0}M"), FText::AsNumber(Value / 1.0e6, &Two)); }
	if (A >= 1.0e4) { return FText::Format(NSLOCTEXT("DLHUD", "Kn", "{0}k"), FText::AsNumber(Value / 1.0e3, &One)); }
	FNumberFormattingOptions Int;
	Int.MaximumFractionalDigits = 0;
	return FText::AsNumber(Value, &Int);
}

FText DLFormatSeconds(float Seconds, bool bTenthsUnder10)
{
	if (Seconds >= 60.f)
	{
		const int32 S = FMath::CeilToInt(Seconds);
		return FText::FromString(FString::Printf(TEXT("%d:%02d"), S / 60, S % 60));
	}
	if (bTenthsUnder10 && Seconds < 10.f)
	{
		return FText::FromString(FString::Printf(TEXT("%.1f"), FMath::Max(Seconds, 0.f)));
	}
	return FText::AsNumber(FMath::CeilToInt(Seconds));
}
