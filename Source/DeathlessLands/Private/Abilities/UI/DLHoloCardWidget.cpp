#include "Abilities/UI/DLHoloCardWidget.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "InputCoreTypes.h"

#define LOCTEXT_NAMESPACE "DLHoloCard"

void UDLHoloCardWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);   // gamepad: d-pad between cards, A to pick
	if (CardFace) { Mid = CardFace->GetDynamicMaterial(); }
	SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	ApplyMaterial();
}

void UDLHoloCardWidget::SetCard(const FDLCardView& InView, int32 InIndex)
{
	View = InView;
	Index = InIndex;
	if (QualityText) { QualityText->SetText(DLLoc::T(View.QualityName.ToString().ToUpper())); QualityText->SetColorAndOpacity(View.QualityColour); }   // localization_sk
	if (NameText) { NameText->SetText(View.Name); }
	if (BodyText) { BodyText->SetText(View.Body); }
	if (SkillText) { SkillText->SetText(FText::Format(LOCTEXT("For", "→ {0}"), View.SkillName)); }
	if (StackText)
	{
		StackText->SetText(View.PickedLevel > 0 ? FText::Format(LOCTEXT("Stack", "×{0}"), View.OwnedStacks)
			: View.OwnedStacks > 0 ? FText::Format(LOCTEXT("Owned", "Owned ×{0} → ×{1}"), View.OwnedStacks, View.OwnedStacks + 1)
			: LOCTEXT("New", "New"));
	}
	if (FooterText)
	{
		FooterText->SetText(View.PickedLevel <= 0 ? (View.bCursed ? LOCTEXT("CursedOffer", "Optional · big upside, real downside") : FText::GetEmpty())
			: View.bRerolled ? FText::Format(LOCTEXT("PickedR", "Picked Lv {0} · rerolled"), View.PickedLevel)
			: FText::Format(LOCTEXT("Picked", "Picked Lv {0}"), View.PickedLevel));
	}
	if (CursedBadge) { CursedBadge->SetVisibility(View.bCursed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	ApplyMaterial();
	OnCardSet(View);
}

void UDLHoloCardWidget::PlayReveal(float Delay)
{
	RevealAlpha = 0.f;
	RevealDelay = Delay;
}

void UDLHoloCardWidget::ApplyMaterial()
{
	if (!Mid) { return; }
	float Foil, Sparkle, Rainbow;
	UDLSkillLibrary::GetHoloPreset(View.Quality, Foil, Sparkle, Rainbow);
	Mid->SetVectorParameterValue(TEXT("QualityColour"), View.QualityColour);
	Mid->SetScalarParameterValue(TEXT("Foil"), Foil);
	Mid->SetScalarParameterValue(TEXT("Sparkle"), Sparkle);
	Mid->SetScalarParameterValue(TEXT("Rainbow"), Rainbow);
	Mid->SetScalarParameterValue(TEXT("Cursed"), View.bCursed ? 1.f : 0.f);
}

void UDLHoloCardWidget::NativeTick(const FGeometry& MyGeometry, float Dt)
{
	Super::NativeTick(MyGeometry, Dt);
	if (RevealDelay > 0.f) { RevealDelay -= Dt; }
	else if (RevealAlpha < 1.f) { RevealAlpha = FMath::Min(1.f, RevealAlpha + Dt / FMath::Max(0.05f, RevealSeconds)); }

	const float K = 1.f - FMath::Exp(-FollowSpeed * Dt);
	Tilt = FMath::Lerp(Tilt, bHover ? TargetTilt : FVector2D::ZeroVector, K);
	HoverAlpha = FMath::Lerp(HoverAlpha, bHover ? 1.f : 0.f, K);

	// Reveal = a flip on Y: scale X 0 -> 1 with an ease-out; tilt = a shear that reads as perspective in UMG.
	const float Ease = 1.f - FMath::Square(1.f - RevealAlpha);
	FWidgetTransform T;
	T.Scale = FVector2D(FMath::Max(0.02f, Ease), 1.f) * FMath::Lerp(1.f, HoverScale, HoverAlpha);
	T.Translation = FVector2D(0.f, -HoverLiftPx * HoverAlpha);
	T.Shear = FVector2D(Tilt.X, Tilt.Y) * MaxTiltDegrees * 0.6f;
	T.Angle = Tilt.X * MaxTiltDegrees * 0.25f;
	SetRenderTransform(T);
	SetRenderOpacity(FMath::Clamp(RevealAlpha * 1.5f, 0.f, 1.f));

	if (Mid)
	{
		Mid->SetScalarParameterValue(TEXT("TiltX"), Tilt.X);
		Mid->SetScalarParameterValue(TEXT("TiltY"), Tilt.Y);
		Mid->SetScalarParameterValue(TEXT("Hover"), HoverAlpha);
		Mid->SetScalarParameterValue(TEXT("Reveal"), RevealAlpha);
	}
}

void UDLHoloCardWidget::NativeOnMouseEnter(const FGeometry& G, const FPointerEvent& E)
{
	Super::NativeOnMouseEnter(G, E);
	bHover = true;
	OnHovered.Broadcast(Index, true);
}

void UDLHoloCardWidget::NativeOnMouseLeave(const FPointerEvent& E)
{
	Super::NativeOnMouseLeave(E);
	bHover = false;
	OnHovered.Broadcast(Index, false);
}

FReply UDLHoloCardWidget::NativeOnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
	const FVector2D Local = G.AbsoluteToLocal(E.GetScreenSpacePosition());
	const FVector2D Size = G.GetLocalSize();
	if (Size.X > 0.f && Size.Y > 0.f)
	{
		TargetTilt = FVector2D(Local.X / Size.X * 2.f - 1.f, Local.Y / Size.Y * 2.f - 1.f).ClampAxes(-1.f, 1.f);
	}
	return Super::NativeOnMouseMove(G, E);
}

FReply UDLHoloCardWidget::NativeOnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
	if (bSelectable && RevealAlpha >= 1.f && E.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OnPicked();
		OnClicked.Broadcast(Index);
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonUp(G, E);
}

void UDLHoloCardWidget::NativeOnAddedToFocusPath(const FFocusEvent& F)
{
	Super::NativeOnAddedToFocusPath(F);
	bHover = true;
	TargetTilt = FVector2D(0.35f, -0.25f); // gamepad focus: a fixed pleasant lean
	OnHovered.Broadcast(Index, true);
}

void UDLHoloCardWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& F)
{
	Super::NativeOnRemovedFromFocusPath(F);
	bHover = false;
	OnHovered.Broadcast(Index, false);
}

FReply UDLHoloCardWidget::NativeOnKeyDown(const FGeometry& G, const FKeyEvent& K)
{
	if (bSelectable && RevealAlpha >= 1.f && (K.GetKey() == EKeys::Gamepad_FaceButton_Bottom || K.GetKey() == EKeys::Enter))
	{
		OnPicked();
		OnClicked.Broadcast(Index);
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(G, K);
}

#undef LOCTEXT_NAMESPACE
