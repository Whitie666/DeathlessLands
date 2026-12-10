#include "UI/DLHUD.h"
#include "UI/Modern/DLUIModern.h"   // ui_modern: rounded glass plates / bars for the canvas HUD
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"   // hud_menus_help
#include "Localization/DLLoc.h"   // localization_sk
#include "Characters/DLHeroCharacter.h"
#include "Characters/DLEnemyCharacter.h"
#include "Combat/DLRangedComponent.h"
#include "Abilities/DLAttributeSet.h"
#include "Core/DLGameData.h"
#include "Loot/DLLootGenerator.h"
#include "Loot/DLLootPickup.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "VFX/DLSpellFX.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "CanvasItem.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Game/DLPlayerController.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"   // ui_modern: fade the own nameplate when zoomed in
#include "WorldSpawn/DLTownNPC.h"            // ui_modern: NPC names above heads
#include "Quests/DLQuestNPCComponent.h"
#include "Input/DLKeybindSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Abilities/DLSkillComponent.h"
#include "Social/DLTitleComponent.h"
#include "Breach/DLBossAffixComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "AI/DLThreatCueComponent.h"
#include "Breach/DLWorldEventsHUDComponent.h"     // g7 R5
#include "Breach/DLDefensePlacementComponent.h"   // g7 R5
#include "Inventory/DLLootDropActor.h"
#include "Loot/DLItemRarityLibrary.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "UI/Royal/DLRoyalCraftWindows.h"   // crafting_ui: "Craft" prompt
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Quests/DLQuestControlsComponent.h"
#include "VFX/DLGroundShapes.h"          // target_aggro: aggro ring/cone + telegraphs on the canvas (Shipping-safe)
#include "HUD/DLHUDAdapters.h"           // target_aggro: rank, stars, enemy's own target for the canvas target frame
#include "HUD/DLTargetCon.h"             // target_aggro: level colour vs your hero
#include "HUD/DLTargetFrameWidget.h"     // target_aggro: canvas frame only when the Royal one is not on screen

namespace DLStyle
{
	// Dark fantasy palette.
	const FLinearColor PanelBg(0.004f, 0.003f, 0.003f, 1.f);
	const FLinearColor PanelInner(0.018f, 0.013f, 0.011f, 1.f);
	const FLinearColor Bronze(0.42f, 0.26f, 0.08f, 1.f);
	const FLinearColor BronzeDim(0.12f, 0.075f, 0.025f, 1.f);
	const FLinearColor Gold(0.95f, 0.78f, 0.35f, 1.f);
	const FLinearColor Parchment(0.86f, 0.80f, 0.66f, 1.f);
	const FLinearColor Dim(0.52f, 0.48f, 0.42f, 1.f);
	const FLinearColor Blood(0.45f, 0.012f, 0.01f, 1.f);
	const FLinearColor BloodDark(0.03f, 0.003f, 0.003f, 1.f);
	const FLinearColor Mana(0.03f, 0.10f, 0.55f, 1.f);
	const FLinearColor ManaDark(0.003f, 0.006f, 0.03f, 1.f);
	const FLinearColor XP(0.55f, 0.35f, 0.75f, 1.f);
	const FLinearColor Stamina(0.75f, 0.70f, 0.45f, 1.f);
	// Enemies that will not start a fight get an amber bar instead of red.
	const FLinearColor Passive(0.55f, 0.36f, 0.03f, 1.f);
	const FLinearColor PassiveDark(0.05f, 0.03f, 0.004f, 1.f);
}

// ===================== Helpers =====================

/** "[G]" as the local player has Interact bound, on the device used last ("[X]", "[Square]" on a pad).
 *  The built-in label while the rebindable input assets are missing. */
static FString DLHUDKeyTag(const APlayerController* PC, FName MappingName, const TCHAR* Fallback)
{
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	if (Keys && Keys->HasMappableRows())
	{
		const FText Prompt = Keys->GetPromptText(MappingName);
		if (!Prompt.IsEmpty())
		{
			return FString::Printf(TEXT("[%s]"), *Prompt.ToString());
		}
	}
	return FString(Fallback);
}

// ui_modern (8 Dec 2026): rounded rectangles for the canvas HUD (nameplates, log, prompts, old canvas parts) drawn
// from a small anti-aliased disc: four quarter-disc corners and three rectangles that never overlap (no double alpha).
namespace DLHUDModern
{
	static void RoundedRect(UCanvas* Canvas, float X, float Y, float W, float H, float Radius, const FLinearColor& Color)
	{
		if (!Canvas || W <= 0.f || H <= 0.f || Color.A <= 0.f) return;
		const float R = FMath::Max(0.f, FMath::Min3(Radius, W * 0.5f, H * 0.5f));
		UTexture2D* Disc = R >= 1.f ? DLUIModern::DiscTexture() : nullptr;
		auto Tile = [Canvas, &Color](float TX, float TY, float TW, float TH, const FTextureResource* Res, FVector2D UV0, FVector2D UV1)
		{
			if (TW <= 0.f || TH <= 0.f) return;
			if (Res)
			{
				FCanvasTileItem Item(FVector2D(TX, TY), Res, FVector2D(TW, TH), UV0, UV1, Color);
				Item.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(Item);
			}
			else
			{
				FCanvasTileItem Item(FVector2D(TX, TY), FVector2D(TW, TH), Color);   // engine white texture
				Item.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(Item);
			}
		};
		if (!Disc || !Disc->GetResource())
		{
			Tile(X, Y, W, H, nullptr, FVector2D(0.f, 0.f), FVector2D(1.f, 1.f));
			return;
		}
		const FTextureResource* D = Disc->GetResource();
		Tile(X, Y, R, R, D, FVector2D(0.f, 0.f), FVector2D(0.5f, 0.5f));
		Tile(X + W - R, Y, R, R, D, FVector2D(0.5f, 0.f), FVector2D(1.f, 0.5f));
		Tile(X, Y + H - R, R, R, D, FVector2D(0.f, 0.5f), FVector2D(0.5f, 1.f));
		Tile(X + W - R, Y + H - R, R, R, D, FVector2D(0.5f, 0.5f), FVector2D(1.f, 1.f));
		Tile(X + R, Y, W - 2.f * R, H, nullptr, FVector2D(0.f, 0.f), FVector2D(1.f, 1.f));
		Tile(X, Y + R, R, H - 2.f * R, nullptr, FVector2D(0.f, 0.f), FVector2D(1.f, 1.f));
		Tile(X + W - R, Y + R, R, H - 2.f * R, nullptr, FVector2D(0.f, 0.f), FVector2D(1.f, 1.f));
	}
}

void ADLHUD::Panel(float X, float Y, float W, float H, float Alpha)
{
	if (DLUIModern::IsEnabled())
	{
		// ui_modern: rounded plum glass plate with a gold hairline (open at the rounded corners).
		const float S = UIScale;
		const float R = 10.f * S;
		DLHUDModern::RoundedRect(Canvas, X, Y, W, H, R, DLUIModern::GlassTop().CopyWithNewOpacity(Alpha * 0.85f));
		DLHUDModern::RoundedRect(Canvas, X + 2.f, Y + 2.f, W - 4.f, FMath::Max(2.f, H * 0.35f), R - 2.f, FLinearColor(1.f, 1.f, 1.f, 0.035f));
		Frame(X, Y, W, H, DLUIModern::Hairline(), 1.f);
		return;
	}
	FLinearColor Bg = DLStyle::PanelBg;
	Bg.A = Alpha;
	DrawRect(Bg, X, Y, W, H);
	// Double trim: dark bronze outside, bright bronze hairline inside.
	Frame(X, Y, W, H, DLStyle::BronzeDim, 2.f);
	Frame(X + 3.f, Y + 3.f, W - 6.f, H - 6.f, DLStyle::Bronze * FLinearColor(1.f, 1.f, 1.f, 0.55f), 1.f);
	// Corner studs.
	const float S = 5.f * UIScale;
	DrawRect(DLStyle::Bronze, X - 1.f, Y - 1.f, S, S);
	DrawRect(DLStyle::Bronze, X + W - S + 1.f, Y - 1.f, S, S);
	DrawRect(DLStyle::Bronze, X - 1.f, Y + H - S + 1.f, S, S);
	DrawRect(DLStyle::Bronze, X + W - S + 1.f, Y + H - S + 1.f, S, S);
}

void ADLHUD::Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness)
{
	if (DLUIModern::IsEnabled())
	{
		// ui_modern: hairline edges that stop before the corners, so the frame reads as rounded.
		const float G = FMath::Min3(8.f * UIScale, W * 0.3f, H * 0.3f);
		DrawRect(Color, X + G, Y, W - 2.f * G, Thickness);
		DrawRect(Color, X + G, Y + H - Thickness, W - 2.f * G, Thickness);
		DrawRect(Color, X, Y + G, Thickness, H - 2.f * G);
		DrawRect(Color, X + W - Thickness, Y + G, Thickness, H - 2.f * G);
		return;
	}
	DrawRect(Color, X, Y, W, Thickness);
	DrawRect(Color, X, Y + H - Thickness, W, Thickness);
	DrawRect(Color, X, Y, Thickness, H);
	DrawRect(Color, X + W - Thickness, Y, Thickness, H);
}

void ADLHUD::Bar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill, const FLinearColor& Back)
{
	Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
	if (DLUIModern::IsEnabled())
	{
		// ui_modern: rounded pill bar: dark trough, rounded fill, soft top highlight, thin dark rim.
		const float R = H * 0.5f;
		DLHUDModern::RoundedRect(Canvas, X - 1.f, Y - 1.f, W + 2.f, H + 2.f, R + 1.f, FLinearColor(0.f, 0.f, 0.f, 0.55f));
		DLHUDModern::RoundedRect(Canvas, X, Y, W, H, R, Back);
		if (Fraction > 0.f)
		{
			DLHUDModern::RoundedRect(Canvas, X, Y, W * Fraction, H, R, Fill);
			DLHUDModern::RoundedRect(Canvas, X + 1.f, Y + 1.f, FMath::Max(0.f, W * Fraction - 2.f), FMath::Max(1.f, H * 0.35f), R, FLinearColor(1.f, 1.f, 1.f, 0.16f));
		}
		return;
	}
	DrawRect(Back, X, Y, W, H);
	if (Fraction > 0.f)
	{
		DrawRect(Fill, X, Y, W * Fraction, H);
		// Soft highlight along the top, so bars read as glass vials rather than flat blocks.
		DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.12f), X, Y, W * Fraction, FMath::Max(1.f, H * 0.3f));
	}
	Frame(X - 1.f, Y - 1.f, W + 2.f, H + 2.f, DLStyle::BronzeDim, 1.f);
}

void ADLHUD::Text(const FString& Str, float X, float Y, const FLinearColor& Color, float Scale, bool bCentered, UFont* Font)
{
	if (!Canvas || Str.IsEmpty())
	{
		return;
	}
	if (!Font)
	{
		Font = GEngine->GetMediumFont();
	}
	const float S = Scale * UIScale * 1.2f;
	if (bCentered)
	{
		X -= TextWidth(Str, Scale, Font) * 0.5f;
	}
	FCanvasTextItem Item(FVector2D(X, Y), DLLoc::T(Str), Font, Color);   // localization_sk
	Item.Scale = FVector2D(S, S);
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.9f), FVector2D(1.f, 1.f));
	Canvas->DrawItem(Item);
}

float ADLHUD::TextWidth(const FString& Str, float Scale, UFont* Font) const
{
	if (!Canvas)
	{
		return 0.f;
	}
	if (!Font)
	{
		Font = GEngine->GetMediumFont();
	}
	float XL = 0.f, YL = 0.f;
	Canvas->TextSize(Font, Str, XL, YL, Scale * UIScale * 1.2f, Scale * UIScale * 1.2f);
	return XL;
}

void ADLHUD::DrawStar(float CenterX, float CenterY, float Radius, const FLinearColor& Color)
{
	// Solid-looking star: dark backing, then the five points drawn as a pentagram.
	FVector2D Points[5];
	for (int32 i = 0; i < 5; ++i)
	{
		const float Angle = -PI / 2.f + i * (2.f * PI / 5.f);
		Points[i] = FVector2D(CenterX + FMath::Cos(Angle) * Radius, CenterY + FMath::Sin(Angle) * Radius);
	}
	const float Thickness = FMath::Max(1.5f, Radius * 0.32f);
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const FLinearColor Line = Pass == 0 ? FLinearColor(0.f, 0.f, 0.f, 0.85f) : Color;
		const float T = Pass == 0 ? Thickness + 2.f : Thickness;
		for (int32 i = 0; i < 5; ++i)
		{
			const FVector2D& A = Points[i];
			const FVector2D& B = Points[(i + 2) % 5];
			DrawLine(A.X, A.Y, B.X, B.Y, Line, T);
		}
	}
}

void ADLHUD::DrawStars(float LeftX, float CenterY, int32 Count, float Radius)
{
	for (int32 i = 0; i < Count; ++i)
	{
		DrawStar(LeftX + Radius + i * (Radius * 2.f + 2.f), CenterY, Radius, DLStyle::Gold);
	}
}

void ADLHUD::DrawStarBadge(float CenterX, float CenterY, float Radius, int32 Count, const FLinearColor& Rim)
{
	// Dark disc, built from horizontal strips.
	const int32 Strips = FMath::Clamp(FMath::CeilToInt(Radius), 6, 28);
	for (int32 i = 0; i < Strips; ++i)
	{
		const float T0 = -1.f + 2.f * i / Strips;
		const float T1 = -1.f + 2.f * (i + 1) / Strips;
		const float Mid = (T0 + T1) * 0.5f;
		const float HalfWidth = Radius * FMath::Sqrt(FMath::Max(0.f, 1.f - Mid * Mid));
		DrawRect(FLinearColor(0.004f, 0.003f, 0.003f, 0.92f), CenterX - HalfWidth, CenterY + T0 * Radius, HalfWidth * 2.f, (T1 - T0) * Radius + 0.5f);
	}
	// Rim.
	const int32 Segments = 28;
	for (int32 i = 0; i < Segments; ++i)
	{
		const float A0 = 2.f * PI * i / Segments;
		const float A1 = 2.f * PI * (i + 1) / Segments;
		DrawLine(CenterX + FMath::Cos(A0) * Radius, CenterY + FMath::Sin(A0) * Radius,
			CenterX + FMath::Cos(A1) * Radius, CenterY + FMath::Sin(A1) * Radius, Rim, FMath::Max(1.5f, Radius * 0.14f));
	}
	if (Count >= 5)
	{
		// Legend: purple ring inside the rim.
		const float Inner = Radius * 0.86f;
		for (int32 i = 0; i < Segments; ++i)
		{
			const float A0 = 2.f * PI * i / Segments;
			const float A1 = 2.f * PI * (i + 1) / Segments;
			DrawLine(CenterX + FMath::Cos(A0) * Inner, CenterY + FMath::Sin(A0) * Inner,
				CenterX + FMath::Cos(A1) * Inner, CenterY + FMath::Sin(A1) * Inner, FLinearColor(0.55f, 0.20f, 0.85f), FMath::Max(1.f, Radius * 0.1f));
		}
	}
	// Stars on a circle inside the badge.
	Count = FMath::Clamp(Count, 1, 8);
	if (Count == 1)
	{
		DrawStar(CenterX, CenterY, Radius * 0.62f, DLStyle::Gold);
		return;
	}
	const float Orbit = Radius * (Count == 2 ? 0.42f : 0.5f);
	const float StarRadius = Radius * (Count <= 3 ? 0.36f : 0.28f);
	for (int32 i = 0; i < Count; ++i)
	{
		// Start at the top so 3 stars make an upright triangle; 2 sit side by side.
		const float Angle = (Count == 2 ? 0.f : -PI / 2.f) + i * (2.f * PI / Count);
		DrawStar(CenterX + FMath::Cos(Angle) * Orbit, CenterY + FMath::Sin(Angle) * Orbit, StarRadius, DLStyle::Gold);
	}
}

void ADLHUD::AddFloatingText(const FString& InText, FLinearColor Color, const FVector& WorldLocation)
{
	FDLFloatingText T;
	T.Text = InText;
	T.Color = Color;
	T.WorldLocation = WorldLocation;
	T.StartTime = GetWorld()->GetTimeSeconds();
	FloatingTexts.Add(T);
	if (FloatingTexts.Num() > 60)
	{
		FloatingTexts.RemoveAt(0);
	}
}

// ===================== Main =====================

void ADLHUD::UpdateUnderwaterView(ADLHeroCharacter* Hero)
{
	UCameraComponent* Camera = Hero->FindComponentByClass<UCameraComponent>();
	const UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(Hero->GetCharacterMovement());
	if (!Camera || !Move)
	{
		return;
	}
	// Cheap check first: only look for water while the hero swims or the camera is near the hero's water.
	float SurfaceZ = 0.f;
	const FVector CamLoc = Camera->GetComponentLocation();
	const bool bNearWater = Move->IsSwimmingDL() || bUnderwaterViewActive;
	const float Depth = (bNearWater && Move->QueryWaterSurface(CamLoc, SurfaceZ)) ? SurfaceZ - CamLoc.Z : -1.f;
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	if (Depth <= 5.f)
	{
		if (bUnderwaterViewActive)
		{
			PP.bOverride_SceneColorTint = PP.bOverride_AutoExposureBias = PP.bOverride_VignetteIntensity = PP.bOverride_ColorSaturation = false;
			bUnderwaterViewActive = false;
		}
		return;
	}
	bUnderwaterViewActive = true;
	// 0 just under the surface, 1 at 15 m: light fades, colour drains to deep green-blue, edges close in.
	const float A = FMath::Clamp(Depth / 1500.f, 0.f, 1.f);
	const float Ease = 1.f - FMath::Square(1.f - A);
	PP.bOverride_SceneColorTint = true;
	PP.SceneColorTint = FLinearColor::LerpUsingHSV(FLinearColor(0.62f, 0.86f, 1.0f), FLinearColor(0.06f, 0.2f, 0.28f), Ease);
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = FMath::Lerp(-0.2f, -2.6f, Ease);
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = FMath::Lerp(0.45f, 1.1f, Ease);
	PP.bOverride_ColorSaturation = true;
	PP.ColorSaturation = FVector4(1.f, 1.f, 1.f, FMath::Lerp(0.9f, 0.45f, Ease));
}

void ADLHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}
	UIScale = FMath::Clamp(Canvas->ClipY / 1080.f, 0.6f, 2.5f);

	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetOwningPawn());
	if (!Hero)
	{
		return;
	}

	UpdateUnderwaterView(Hero);
	DrawWorldRings(Hero);
	DLGroundShapes::DrawQueued(Canvas, GetWorld(), UIScale);   // target_aggro: spell / enemy telegraph rings (Shipping)
	DrawNameplates(Hero);
	DrawNPCNames(Hero);   // ui_modern (Whitie 8 Dec: "npcs should have their names above head too")
	DrawLootLabels(Hero);
	DrawFloatingTexts();
	DrawThreatMarkers();
	UDLQuestControlsComponent::DrawHUDOverlay(this, Canvas, Hero, UIScale);   // R5: NPC ! ?, barks, kill markers, Return picker + fade

	// The pack UMG HUD (when its root widget class is set) replaces these three canvas parts.
	const ADLPlayerController* DLPC = Cast<ADLPlayerController>(PlayerOwner);
	if (!DLPC || !DLPC->IsPackHUDShown())
	{
		DrawVitals(Hero);
		DrawSkillBar(Hero);
		DrawTargetFrame(Hero);
	}
	else
	{
		// target_aggro (Whitie 8 Dec: "when tab targeting the enemy HP and difficulty show on top center of my screen,
		// with its target shown below"): the Royal WBP_TargetFrame does it when it is on screen; when it is not (WBP
		// missing from the cook, part hidden by a broken layout...), the canvas frame below takes its place.
		static IConsoleVariable* CVarTFFallback = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.TargetFrameFallback"), 1,
			TEXT("target_aggro: 1 = draw the canvas target frame (top centre) when the Royal target frame is not on screen."), ECVF_Default);
		if (CVarTFFallback && CVarTFFallback->GetInt() != 0 && !UDLTargetFrameWidget::IsShowingFor(PlayerOwner))
		{
			DrawTargetFrame(Hero);
		}
	}
	// hud_menus_help: the old square stat box (top left) is not part of the movable HUD; with the pack HUD it is off
	// (name/level/XP are on the Vitals part, stats in the Character window C). dl.HUD.CanvasCharPanel 1 = show it again.
	static IConsoleVariable* CVarCharPanel = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.CanvasCharPanel"), 0,
		TEXT("1 = draw the old canvas character panel (top left) even when the Royal pack HUD is shown."), ECVF_Default);
	if (!(DLPC && DLPC->IsPackHUDShown()) || (CVarCharPanel && CVarCharPanel->GetInt() != 0))
	{
		DrawCharacterPanel(Hero);
	}
	DrawLog(Hero);
	DrawItemTooltip(Hero);
	DrawPickupPrompt(Hero);
	DrawPairedInvite(Hero);
	// g7 R5: world-event banners/markers and the defence placement prompt (components live on the PC).
	if (PlayerOwner)
	{
		if (UDLWorldEventsHUDComponent* WEHud = PlayerOwner->FindComponentByClass<UDLWorldEventsHUDComponent>()) { WEHud->DrawHUD(this, UIScale); }
		if (UDLDefensePlacementComponent* DefPlace = PlayerOwner->FindComponentByClass<UDLDefensePlacementComponent>()) { DefPlace->DrawHUD(this, UIScale); }
	}
	// Post-revive damage immunity (UDLDeathComponent::StartReviveProtection, ReviveProtectionSeconds).
	if (const UDLDeathComponent* ProtDeath = UDLDeathComponent::FindFor(Hero))
	{
		const float ProtLeft = ProtDeath->GetReviveProtectionSecondsLeft();
		if (ProtLeft > 0.f)
		{
			Text(FString::Printf(TEXT("Protected %ds"), FMath::CeilToInt(ProtLeft)), Canvas->ClipX * 0.5f, Canvas->ClipY * 0.30f, DLStyle::Gold, 1.1f, true);
		}
	}

	// hud_menus_help: the F1 help panel and its "F1 controls" hint are gone; help is the pause menu HELP page.
	if (Hero->IsDead())
	{
		DrawDeathScreen(Hero);
	}
	else if (Hero->IsDowned() && !(DLPC && DLPC->IsPackHUDShown()))
	{
		DrawDownedScreen(Hero);   // hud_menus_help: the Royal revive panel (WBP_ReviveCountdown) replaces it in the pack HUD
	}

	// Crosshair dot.
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.5f;
	// Fix pack "bows": aim marks and the draw meter while a bow or crossbow is out.
	if (const UDLRangedComponent* RangedAim = UDLRangedComponent::Get(Hero))
	{
		RangedAim->DrawHUD(this, CX, CY, UIScale);
	}
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), CX - 2.f, CY - 2.f, 5.f, 5.f);
	DrawRect(DLStyle::Parchment, CX - 1.f, CY - 1.f, 3.f, 3.f);
}

// ===================== Sections =====================

void ADLHUD::DrawThreatMarkers()
{
	UDLThreatCueComponent* Cues = PlayerOwner ? PlayerOwner->FindComponentByClass<UDLThreatCueComponent>() : nullptr;
	if (!Cues)
	{
		return;
	}
	const float S = UIScale;
	const FLinearColor Red(0.95f, 0.08f, 0.06f, 1.f);
	const float Pulse = 0.75f + 0.25f * FMath::Sin((float)GetWorld()->GetTimeSeconds() * 12.f);
	const float Margin = 40.f * S;
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.5f;
	FVector CamLoc; FRotator CamRot;
	PlayerOwner->GetPlayerViewPoint(CamLoc, CamRot);
	for (const UDLThreatCueComponent::FMarker& M : Cues->GetMarkers())
	{
		const AActor* Enemy = M.Enemy.Get();
		if (!Enemy) { continue; }
		const float HalfHeight = Enemy->GetSimpleCollisionHalfHeight();
		const FVector Head = Enemy->GetActorLocation() + FVector(0.f, 0.f, HalfHeight + 60.f);
		const bool bInFront = FVector::DotProduct(CamRot.Vector(), Head - CamLoc) > 0.f;
		FVector Screen = Canvas->Project(Head);
		bool bOnScreen = bInFront && Screen.X >= Margin && Screen.X <= Canvas->ClipX - Margin && Screen.Y >= Margin && Screen.Y <= Canvas->ClipY - Margin;
		float X = Screen.X, Y = Screen.Y;
		if (!bOnScreen)
		{
			// Direction from the screen centre, flipped when the enemy is behind the camera, pushed to the edge.
			FVector2D Dir(Screen.X - CX, Screen.Y - CY);
			if (!bInFront) { Dir = -Dir; }
			if (Dir.IsNearlyZero()) { Dir = FVector2D(0.f, 1.f); }
			Dir.Normalize();
			const float Tx = FMath::Abs(Dir.X) > KINDA_SMALL_NUMBER ? (CX - Margin) / FMath::Abs(Dir.X) : BIG_NUMBER;
			const float Ty = FMath::Abs(Dir.Y) > KINDA_SMALL_NUMBER ? (CY - Margin) / FMath::Abs(Dir.Y) : BIG_NUMBER;
			const float T = FMath::Min(Tx, Ty);
			X = CX + Dir.X * T;
			Y = CY + Dir.Y * T;
		}
		const float R = (bOnScreen ? 15.f : 18.f) * S;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f * Pulse), X - R, Y - R, R * 2.f, R * 2.f);
		Frame(X - R, Y - R, R * 2.f, R * 2.f, Red * Pulse, 2.f * S);
		Text(TEXT("!"), X, Y - 13.f * S, FLinearColor(Red.R, Red.G, Red.B, Pulse), 1.6f, true);
	}
}

void ADLHUD::DrawVitals(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const float BarW = 330.f * S, BarH = 20.f * S;
	const float CenterX = Canvas->ClipX * 0.5f;
	const float Y = Canvas->ClipY - 166.f * S;

	// Life (left of centre) and mana (right of centre), above the skill bar.
	const float LifeX = CenterX - BarW - 8.f * S;
	const float ManaX = CenterX + 8.f * S;
	Bar(LifeX, Y, BarW, BarH, Hero->GetHealth() / Hero->GetMaxHealth(), DLStyle::Blood, DLStyle::BloodDark);
	Bar(ManaX, Y, BarW, BarH, Hero->GetMana() / Hero->GetMaxMana(), DLStyle::Mana, DLStyle::ManaDark);
	Text(FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Hero->GetHealth()), FMath::RoundToInt(Hero->GetMaxHealth())), LifeX + BarW * 0.5f, Y + 1.f * S, DLStyle::Parchment, 0.9f, true);
	Text(FString::Printf(TEXT("%d / %d"), FMath::FloorToInt(Hero->GetMana()), FMath::RoundToInt(Hero->GetMaxMana())), ManaX + BarW * 0.5f, Y + 1.f * S, DLStyle::Parchment, 0.9f, true);

	// XP: thin band under both bars.
	const float XPY = Y + BarH + 5.f * S;
	Bar(LifeX, XPY, BarW * 2.f + 16.f * S, 5.f * S, (float)Hero->GetXP() / FMath::Max(1, Hero->GetXPToNextLevel()), DLStyle::XP, FLinearColor(0.05f, 0.03f, 0.07f, 0.9f));

	// Level medallion between the bars.
	const float M = 34.f * S;
	DrawRect(DLStyle::PanelBg, CenterX - M * 0.5f, Y - 7.f * S, M, M);
	Frame(CenterX - M * 0.5f, Y - 7.f * S, M, M, DLStyle::Bronze, 2.f);
	Text(FString::FromInt(Hero->GetCharacterLevel()), CenterX, Y - 1.f * S, DLStyle::Gold, 1.15f, true);

	// Dodge charges (diamonds as small squares) and the attack-ready bar, above the life bar.
	if (const UDLCharacterMovementComponent* Move = Hero->GetDLMovement())
	{
		const int32 MaxCharges = Move->GetMaxDodgeCharges();
		const float Pip = 12.f * S;
		for (int32 i = 0; i < MaxCharges; ++i)
		{
			const float PX = LifeX + i * (Pip + 5.f * S);
			const float PY = Y - Pip - 8.f * S;
			const bool bFull = i < Move->GetDodgeCharges();
			DrawRect(bFull ? DLStyle::Stamina : FLinearColor(0.1f, 0.09f, 0.06f, 0.9f), PX, PY, Pip, Pip);
			if (!bFull && i == Move->GetDodgeCharges())
			{
				DrawRect(DLStyle::Stamina * FLinearColor(1.f, 1.f, 1.f, 0.5f), PX, PY + Pip * (1.f - Move->GetDodgeRechargeAlpha()), Pip, Pip * Move->GetDodgeRechargeAlpha());
			}
			Frame(PX - 1.f, PY - 1.f, Pip + 2.f, Pip + 2.f, DLStyle::BronzeDim, 1.f);
		}
		Text(TEXT("DODGE"), LifeX + MaxCharges * (Pip + 5.f * S) + 4.f * S, Y - Pip - 10.f * S, DLStyle::Dim, 0.7f);

		// Breath bar: only while under water or catching breath.
		if (Move->GetBreathAlpha() < 0.999f)
		{
			const float BW = 180.f * S, BH = 8.f * S, BX = CenterX - BW * 0.5f, BY = Y - 46.f * S;
			DrawRect(FLinearColor(0.04f, 0.06f, 0.08f, 0.85f), BX, BY, BW, BH);
			const FLinearColor Air = Move->GetBreathAlpha() > 0.25f ? FLinearColor(0.35f, 0.75f, 0.95f, 1.f) : FLinearColor(0.9f, 0.25f, 0.2f, 1.f);
			DrawRect(Air, BX, BY, BW * Move->GetBreathAlpha(), BH);
			Frame(BX - 1.f, BY - 1.f, BW + 2.f, BH + 2.f, DLStyle::BronzeDim, 1.f);
			Text(TEXT("BREATH"), CenterX, BY - 13.f * S, DLStyle::Dim, 0.7f, true);
		}

		// Glider stamina (100 s of gliding): only while gliding or refilling, above the breath bar.
		const UDLTraversalMovementComponent* GlideMove = Cast<UDLTraversalMovementComponent>(Move);
		if (GlideMove && GlideMove->GetMaxStamina() > 0.f && (GlideMove->IsGliding() || GlideMove->GetStamina() < GlideMove->GetMaxStamina() - 0.01f))
		{
			const float StaminaAlpha = FMath::Clamp(GlideMove->GetStamina() / GlideMove->GetMaxStamina(), 0.f, 1.f);
			const float SW = 180.f * S, SH = 8.f * S, SX = CenterX - SW * 0.5f, SY = Y - 76.f * S;
			DrawRect(FLinearColor(0.06f, 0.05f, 0.03f, 0.85f), SX, SY, SW, SH);
			DrawRect(StaminaAlpha > 0.2f ? DLStyle::Stamina : FLinearColor(0.9f, 0.25f, 0.2f, 1.f), SX, SY, SW * StaminaAlpha, SH);
			Frame(SX - 1.f, SY - 1.f, SW + 2.f, SH + 2.f, DLStyle::BronzeDim, 1.f);
			Text(TEXT("GLIDER"), CenterX, SY - 13.f * S, DLStyle::Dim, 0.7f, true);
		}

		FString MoveState;
		if (GlideMove && GlideMove->IsGliding()) { MoveState = GlideMove->IsDiving() ? TEXT("DIVE") : TEXT("GLIDING"); }
		else if (Move->IsSwimmingDL())    { MoveState = Move->IsUnderwater() ? TEXT("DIVING") : TEXT("SWIMMING"); }
		else if (Move->IsClimbing()) { MoveState = TEXT("CLIMBING"); }
		else if (Move->IsMantling()) { MoveState = TEXT("VAULT"); }
		else if (Move->IsSliding())  { MoveState = TEXT("SLIDING"); }
		else if (Move->IsSprinting()){ MoveState = TEXT("SPRINT"); }
		if (!MoveState.IsEmpty())
		{
			Text(MoveState, CenterX, Y - 30.f * S, DLStyle::Gold, 0.85f, true);
		}

		// Height indicator while falling / gliding (white, orange, red = lethal fall below).
		const UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(Hero);
		const EDLHeightWarning HeightWarning = Fall ? Fall->GetHeightWarning() : EDLHeightWarning::None;
		if (GlideMove && HeightWarning != EDLHeightWarning::None)
		{
			const FLinearColor HeightColor = HeightWarning == EDLHeightWarning::Red ? FLinearColor(0.95f, 0.2f, 0.15f, 1.f)
				: (HeightWarning == EDLHeightWarning::Orange ? FLinearColor(1.f, 0.6f, 0.15f, 1.f) : DLStyle::Parchment);
			Text(FString::Printf(TEXT("HEIGHT  %d m"), FMath::RoundToInt(GlideMove->GetHeightAboveGround_m())), CenterX, Y - 106.f * S, HeightColor, 0.85f, true);
		}
	}

	// Attack swing timer: fills as the next left-click attack becomes ready.
	const float AW = 150.f * S;
	const float AX = ManaX + BarW - AW;
	const float AY = Y - 16.f * S;
	Bar(AX, AY, AW, 6.f * S, Hero->GetAttackReadyFraction(), DLStyle::Parchment, FLinearColor(0.08f, 0.07f, 0.06f, 0.9f));
	Text(FString::Printf(TEXT("%.2f attacks/s"), Hero->GetAttacksPerSecond()), AX - 8.f * S - TextWidth(TEXT("0.00 attacks/s"), 0.7f), AY - 5.f * S, DLStyle::Dim, 0.7f);
}

void ADLHUD::DrawSkillBar(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const float Slot = 68.f * S;
	const float Gap = 5.f * S;
	const float GroupGap = 18.f * S;
	const int32 N = ADLHeroCharacter::NumSkillSlots;

	// Pack skill slots 9-11 (keys 0 - =, key slots 12..14) join the 1-8 group only while the pack has a skill there.
	int32 PackExtraKeySlots[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
	int32 NumPackExtra = 0;
	if (const UDLSkillComponent* ExtraSkills = UDLSkillComponent::FindFor(Hero))
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const int32 ExtraInput = Hero->ResolvePackSkillInput(12 + k);
			if (ExtraInput != INDEX_NONE && !ExtraSkills->GetSkillInSlot(ExtraInput).IsNone()) { PackExtraKeySlots[NumPackExtra++] = 12 + k; }
		}
	}
	const float ExtraW = NumPackExtra * (Slot + Gap);

	// Groups: [1-8 (+0 - =)] [Q E] [R] [9]  (legendary spell on 9 since R4; F is pick up)
	auto GroupGapBefore = [&](int32 v) { return (v == 8 + NumPackExtra || v == 10 + NumPackExtra || v == 11 + NumPackExtra) ? GroupGap : 0.f; };
	float TotalW = N * Slot + (N - 1) * Gap + 3.f * GroupGap + ExtraW;
	const float PanelPad = 10.f * S;
	const float X0 = Canvas->ClipX * 0.5f - TotalW * 0.5f;
	const float Y0 = Canvas->ClipY - Slot - 34.f * S;

	Panel(X0 - PanelPad, Y0 - PanelPad, TotalW + PanelPad * 2.f, Slot + PanelPad * 2.f + 14.f * S, 0.88f);

	// Paired ultimate (R): an eligible partner is close, so R sends the paired invite. Rose-gold glow + partner name.
	const UDLPairedUltimateComponent* PairedForBar = UDLPairedUltimateComponent::FindFor(Hero);
	// Only while the meter is full: TryPairedUltimateInput refuses below 1 and R then casts the normal ultimate.
	const UDLSkillComponent* PairedSkills = UDLSkillComponent::FindFor(Hero);
	const APawn* PairedPartner = (PairedForBar && PairedSkills && PairedSkills->GetUltimateCharge() >= 1.f) ? PairedForBar->GetCandidate() : nullptr;
	const APlayerState* PairedPartnerPS = PairedPartner ? PairedPartner->GetPlayerState() : nullptr;
	const FLinearColor PairedRoseGold(0.88f, 0.66f, 0.56f, 1.f);

	float X = X0;
	for (int32 v = 0; v < N + NumPackExtra; ++v)
	{
		X += GroupGapBefore(v);
		// v = draw order; i = key slot (0-7, then the pack extras 12..14, then Q E R 9).
		const int32 i = v < 8 ? v : (v < 8 + NumPackExtra ? PackExtraKeySlots[v - 8] : v - NumPackExtra);
		// R5: a pack skill (UDLSkillComponent) owns this key: draw it instead of the prototype slot.
		const int32 PackInput = Hero->ResolvePackSkillInput(i);
		const UDLSkillComponent* PackSkills = PackInput != INDEX_NONE ? UDLSkillComponent::FindFor(Hero) : nullptr;
		const FName PackSkill = PackSkills ? PackSkills->GetSkillInSlot(PackInput) : NAME_None;
		if (!PackSkill.IsNone())
		{
			DrawRect(DLStyle::PanelInner, X, Y0, Slot, Slot);
			const UDLSkillDataSubsystem* PackData = UDLSkillDataSubsystem::Get(Hero);
			FString PackLine1 = PackData ? PackData->GetSkillDisplayName(PackSkill).ToString() : PackSkill.ToString(), PackLine2;
			int32 PackSpace;
			if (PackLine1.Len() > 9 && PackLine1.FindChar(TEXT(' '), PackSpace))
			{
				PackLine2 = PackLine1.Mid(PackSpace + 1);
				PackLine1 = PackLine1.Left(PackSpace);
			}
			Text(PackLine1.Left(10), X + Slot * 0.5f, Y0 + 18.f * S, DLStyle::Parchment, 0.68f, true);
			Text(PackLine2.Left(10), X + Slot * 0.5f, Y0 + 30.f * S, DLStyle::Parchment, 0.68f, true);
			const FDLSkillParams PackParams = PackSkills->GetResolvedParams(PackSkill);
			const bool bPackNoMana = Hero->GetMana() < PackParams.ManaCost;
			const FString PackMana = FString::FromInt(FMath::RoundToInt(PackParams.ManaCost));
			Text(PackMana, X + Slot - 4.f * S - TextWidth(PackMana, 0.65f), Y0 + Slot - 19.f * S, bPackNoMana ? FLinearColor(1.f, 0.3f, 0.3f) : FLinearColor(0.45f, 0.65f, 1.f), 0.65f);
			float PackLeft = 0.f, PackDuration = 0.f;
			PackSkills->GetCooldown(PackSkill, PackInput, PackLeft, PackDuration);
			if (PackLeft > 0.f && PackDuration > 0.f)
			{
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.72f), X, Y0, Slot, Slot * FMath::Clamp(PackLeft / PackDuration, 0.f, 1.f));
				Text(FString::Printf(TEXT("%.1f"), PackLeft), X + Slot * 0.5f, Y0 + Slot * 0.5f - 9.f * S, FLinearColor::White, 1.05f, true);
			}
			Frame(X, Y0, Slot, Slot, i == ADLHeroCharacter::SlotUltimate ? DLStyle::Gold : (i == ADLHeroCharacter::SlotLegendary ? DLUtil::RarityColor(EDLRarity::Legendary) : DLStyle::BronzeDim), 2.f);
			static const TCHAR* const ExtraKeyLabels[] = { TEXT("0"), TEXT("-"), TEXT("=") }; // built-in keys of IA_DLSkillExtra09..11
			const FString PackKey = i >= 12 ? FString(ExtraKeyLabels[FMath::Clamp(i - 12, 0, 2)]) : Hero->GetBoundSlotKeyLabel(i);
			DrawRect(DLStyle::PanelBg, X + 2.f, Y0 + 2.f, 15.f * S, 15.f * S);
			Text(PackKey, X + 5.f * S, Y0 + 1.f * S, DLStyle::Gold, 0.75f);
			X += Slot + Gap;
			continue;
		}
		if (i >= N)
		{
			X += Slot + Gap; // not reached (extras are listed only with a pack skill), but never index the prototype with them
			continue;
		}
		const FDLSkillDef* Def = Hero->GetSkillDefForSlot(i);

		DrawRect(DLStyle::PanelInner, X, Y0, Slot, Slot);

		FLinearColor Border = DLStyle::BronzeDim;
		if (i == ADLHeroCharacter::SlotUltimate) { Border = DLStyle::Gold; }
		if (i == ADLHeroCharacter::SlotLegendary && Def) { Border = DLUtil::RarityColor(EDLRarity::Legendary); }

		if (Def)
		{
			const FLinearColor Elem = DLUtil::ElementColor(Hero->GetSkillElementForSlot(i));
			// Element wash + strip, so a converted spell changes colour on the bar too.
			DrawRect(Elem * FLinearColor(1.f, 1.f, 1.f, 0.16f), X, Y0, Slot, Slot);
			DrawRect(Elem, X, Y0 + Slot - 4.f * S, Slot, 4.f * S);

			// Name on up to two lines.
			FString Line1 = Def->DisplayName, Line2;
			int32 Space;
			if (Line1.Len() > 9 && Line1.FindChar(TEXT(' '), Space))
			{
				Line2 = Line1.Mid(Space + 1);
				Line1 = Line1.Left(Space);
			}
			Text(Line1.Left(10), X + Slot * 0.5f, Y0 + 18.f * S, DLStyle::Parchment, 0.68f, true);
			Text(Line2.Left(10), X + Slot * 0.5f, Y0 + 30.f * S, DLStyle::Parchment, 0.68f, true);

			const bool bNoMana = Hero->GetMana() < Def->ManaCost;
			Text(FString::FromInt(FMath::RoundToInt(Def->ManaCost)), X + Slot - 4.f * S - TextWidth(FString::FromInt(FMath::RoundToInt(Def->ManaCost)), 0.65f), Y0 + Slot - 19.f * S,
				bNoMana ? FLinearColor(1.f, 0.3f, 0.3f) : FLinearColor(0.45f, 0.65f, 1.f), 0.65f);

			const int32 Level = Hero->GetSkillLevelForSlot(i);
			if (Level > 1)
			{
				Text(FString::Printf(TEXT("L%d"), Level), X + 4.f * S, Y0 + Slot - 19.f * S, DLStyle::Gold, 0.65f);
			}

			const float Frac = Hero->GetCooldownFraction(i);
			if (Frac > 0.f)
			{
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.72f), X, Y0, Slot, Slot * Frac);
				Text(FString::Printf(TEXT("%.1f"), Hero->GetCooldownRemaining(i)), X + Slot * 0.5f, Y0 + Slot * 0.5f - 9.f * S, FLinearColor::White, 1.05f, true);
			}
			else if (bNoMana)
			{
				DrawRect(FLinearColor(0.02f, 0.03f, 0.15f, 0.55f), X, Y0, Slot, Slot);
			}
		}
		else
		{
			// Locked or empty.
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), X, Y0, Slot, Slot);
			if (i < 8 || i == ADLHeroCharacter::SlotUltimate)
			{
				const int32 UnlockLevel = i == ADLHeroCharacter::SlotUltimate ? 22 : i * 2;
				Text(FString::Printf(TEXT("Lv %d"), UnlockLevel), X + Slot * 0.5f, Y0 + Slot * 0.5f - 6.f * S, DLStyle::BronzeDim * 1.6f, 0.75f, true);
			}
		}

		Frame(X, Y0, Slot, Slot, Border, 2.f);
		if (i == ADLHeroCharacter::SlotUltimate && PairedPartnerPS)
		{
			const float Pulse = 0.55f + 0.45f * FMath::Abs(FMath::Sin(GetWorld()->GetTimeSeconds() * 3.f));
			Frame(X - 3.f, Y0 - 3.f, Slot + 6.f, Slot + 6.f, PairedRoseGold * FLinearColor(1.f, 1.f, 1.f, Pulse), 2.f);
			DrawRect(PairedRoseGold * FLinearColor(1.f, 1.f, 1.f, 0.14f * Pulse), X, Y0, Slot, Slot);
			Text(PairedPartnerPS->GetPlayerName(), X + Slot * 0.5f, Y0 - 18.f * S, PairedRoseGold, 0.66f, true);
		}
		// Key cap.
		const FString Key = Hero->GetBoundSlotKeyLabel(i);	// follows Settings > Keybinds and the device used last
		DrawRect(DLStyle::PanelBg, X + 2.f, Y0 + 2.f, 15.f * S, 15.f * S);
		Text(Key, X + 5.f * S, Y0 + 1.f * S, DLStyle::Gold, 0.75f);

		X += Slot + Gap;
	}

	// Group captions.
	const float CapY = Y0 + Slot + 3.f * S;
	Text(TEXT("SKILLS"), X0 + (8 * Slot + 7 * Gap + ExtraW) * 0.5f, CapY, DLStyle::Dim, 0.62f, true);
	const float WX = X0 + 8 * (Slot + Gap) + ExtraW + GroupGap;
	Text(TEXT("WEAPON"), WX + Slot + Gap * 0.5f, CapY, DLStyle::Dim, 0.62f, true);
	const float UX = WX + 2 * (Slot + Gap) + GroupGap;
	Text(TEXT("ULTIMATE"), UX + Slot * 0.5f, CapY, DLStyle::Dim, 0.62f, true);
	const float FX = UX + Slot + Gap + GroupGap;
	Text(TEXT("LEGENDARY"), FX + Slot * 0.5f, CapY, DLStyle::Dim, 0.62f, true);
}

void ADLHUD::DrawTargetFrame(ADLHeroCharacter* Hero)
{
	// target_aggro (8 Dec 2026): top-centre target frame. Line 1: rank badge (stars in a circle: 1 normal, 2 elite /
	// named, 3 boss), name in its rank colour, rank word, level in its colour against your level. Line 2: health bar
	// (red = aggressive, amber = passive / neutral, violet tint = enraged) with numbers. Line 3: what the target is
	// attacking ("Target: YOU" in red) and the distance.
	ADLCharacterBase* Target = Hero->GetCurrentTarget();
	if (!Target || Target->IsDead())
	{
		return;
	}
	const FDLHUDTargetInfo Info = DLHUDAdapters::GetTargetInfo(Target, PlayerOwner);
	const float S = UIScale;
	const float W = 440.f * S, H = 78.f * S;
	const float X = Canvas->ClipX * 0.5f - W * 0.5f, Y = 22.f * S;

	Panel(X, Y, W, H, 0.88f);

	// Difficulty badge before the frame.
	if (Info.Stars > 0)
	{
		const float BadgeRadius = 28.f * S;
		DrawStarBadge(X - BadgeRadius - 8.f * S, Y + H * 0.5f, BadgeRadius, Info.Stars, Info.Stars >= 2 ? DLStyle::Gold : DLStyle::Bronze);
	}

	// Line 1: name (+ rank word) left, level right.
	const FString Name = Info.Name.ToString();
	Text(Name, X + 14.f * S, Y + 7.f * S, Info.NameColor, 1.0f);
	FString Rank = Info.Subtitle.ToString();
	// Whitie 8 Dec: Champion (4 stars: S-rank Breach Warden) and Legend (5 stars: SS Paragon) keep rank Boss in the
	// brain, so the subtitle said "Boss"; the star count tells them apart.
	if (!Info.bIsPlayer && Info.Stars >= 4)
	{
		Rank = Info.Stars >= 5 ? FString(TEXT("Legend")) : FString(TEXT("Champion"));
	}
	if (!Info.bIsPlayer && !Info.bAggressive)
	{
		Rank = Rank.IsEmpty() ? FString(TEXT("Passive")) : Rank;
	}
	if (!Rank.IsEmpty())
	{
		const float NameW = TextWidth(Name, 1.0f);
		Text(Rank, X + 22.f * S + NameW, Y + 10.f * S, Info.Stars >= 2 ? DLStyle::Gold : DLStyle::Dim, 0.75f);
	}
	const FString LevelStr = FString::Printf(TEXT("Level %d"), Info.Level);
	Text(LevelStr, X + W - 14.f * S - TextWidth(LevelStr, 0.85f), Y + 9.f * S,
		Info.bIsPlayer ? DLStyle::Parchment : DLTargetCon::LevelColor(Info.Level, Hero->GetCharacterLevel()), 0.85f);

	// Line 2: health.
	const bool bRed = Info.bIsPlayer ? false : Info.bAggressive;
	FLinearColor Fill = bRed ? DLStyle::Blood : DLStyle::Passive;
	FLinearColor Back = bRed ? DLStyle::BloodDark : DLStyle::PassiveDark;
	if (Info.bIsPlayer) { Fill = FLinearColor(0.15f, 0.55f, 0.2f); Back = DLStyle::BloodDark; }
	if (Info.bEnraged)  { Fill = FMath::Lerp(Fill, FLinearColor(0.40f, 0.10f, 0.85f), 0.35f); }
	const float MaxHP = FMath::Max(Target->GetMaxHealth(), 1.f);
	const float Frac = FMath::Clamp(Target->GetHealth() / MaxHP, 0.f, 1.f);
	const float BX = X + 14.f * S, BY = Y + 33.f * S, BW = W - 28.f * S, BH = 17.f * S;
	Bar(BX, BY, BW, BH, Frac, Fill, Back);
	Text(FString::Printf(TEXT("%d / %d  (%d %%)"), FMath::CeilToInt(Target->GetHealth()), FMath::RoundToInt(MaxHP), FMath::CeilToInt(Frac * 100.f)),
		X + W * 0.5f, BY - 1.f * S, DLStyle::Parchment, 0.8f, true);

	// Line 3: the target's own target, distance on the right.
	const float LY = Y + 55.f * S;
	if (const AActor* ToT = Info.TargetOfTarget.Get())
	{
		const APawn* ToTPawn = Cast<APawn>(ToT);
		const bool bMe = ToT == Hero;
		FString ToTName;
		if (!bMe)
		{
			if (const ADLCharacterBase* ToTChar = Cast<ADLCharacterBase>(ToT)) { ToTName = ToTChar->GetDisplayName(); }
			else if (const APlayerState* PS = ToTPawn ? ToTPawn->GetPlayerState() : nullptr) { ToTName = PS->GetPlayerName(); }
		}
		if (bMe || !ToTName.IsEmpty())
		{
			// "Target: YOU" in red: you are the one it is hitting. Another hero: green; anything else: parchment.
			const FLinearColor ToTColor = bMe ? FLinearColor(1.f, 0.16f, 0.10f) : ((ToTPawn && ToTPawn->GetPlayerState()) ? FLinearColor(0.5f, 0.9f, 0.55f) : DLStyle::Parchment);
			Text(FString::Printf(TEXT("Target: %s"), bMe ? TEXT("YOU") : *ToTName), X + 14.f * S, LY, ToTColor, 0.78f);
		}
	}
	const float Dist = FVector::Dist(Target->GetActorLocation(), Hero->GetActorLocation()) / 100.f;
	const FString DistStr = FString::Printf(TEXT("%.0f m"), Dist);
	Text(DistStr, X + W - 14.f * S - TextWidth(DistStr, 0.75f), LY + 1.f * S, DLStyle::Dim, 0.75f);
}

void ADLHUD::DrawWorldRings(ADLHeroCharacter* Hero)
{
	// Aggro indicator for the targeted enemy only: where it notices you. Forward cone for normal enemies, full circle
	// for special ones (360 aggro), full red circle once it has aggro. Amber while it is calm.
	// target_aggro (8 Dec 2026): drawn on the HUD canvas, lying on the ground (traces under the edge). The old debug
	// lines are compiled out of the Shipping game, so players never saw it. Passive / neutral enemies: no aggro shape.
	const ADLEnemyCharacter* Enemy = Cast<ADLEnemyCharacter>(Hero->GetCurrentTarget());
	if (!Enemy || Enemy->IsDead())
	{
		return;
	}
	static IConsoleVariable* CVarAggroRing = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.AggroRing"), 1,
		TEXT("target_aggro: 1 = aggro cone/circle under the tab-targeted enemy, 0 = off."), ECVF_Default);
	const FVector Feet = Enemy->GetActorLocation() - FVector(0.f, 0.f, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 4.f);
	const TArray<const AActor*> Ignore = { Enemy, Hero };
	if (Enemy->IsAggressive() && (!CVarAggroRing || CVarAggroRing->GetInt() != 0))
	{
		const bool bAggroed = Enemy->IsAggroed();
		DLGroundShapes::FStyle Style;
		const FLinearColor Base = bAggroed ? FLinearColor(0.85f, 0.05f, 0.03f) : FLinearColor(0.95f, 0.62f, 0.06f);
		Style.Edge = Base.CopyWithNewOpacity(0.85f);
		Style.Fill = Base.CopyWithNewOpacity(bAggroed ? 0.06f : 0.10f);
		Style.Thickness = 2.5f * FMath::Clamp(UIScale, 0.75f, 2.f);
		Style.Segments = 56;
		Style.bFollowGround = true;
		if (Enemy->HasFullCircleAggro() || bAggroed)
		{
			DLGroundShapes::DrawRing(Canvas, GetWorld(), Feet, Enemy->GetAggroRadius(), Style, Ignore);
		}
		else
		{
			DLGroundShapes::DrawCone(Canvas, GetWorld(), Feet, Enemy->GetActorForwardVector(), Enemy->GetAggroRadius(), Enemy->GetAggroConeHalfAngle(), Style, Ignore);
		}
	}
	// Selection circle under the target (gold, small, flat).
	DLGroundShapes::FStyle Sel;
	Sel.Edge = FLinearColor(0.95f, 0.72f, 0.22f, 0.95f);
	Sel.Fill = FLinearColor(0.95f, 0.72f, 0.22f, 0.0f);
	Sel.Thickness = 3.f * FMath::Clamp(UIScale, 0.75f, 2.f);
	Sel.Segments = 28;
	DLGroundShapes::DrawRing(Canvas, GetWorld(), Feet, Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius() + 30.f, Sel, Ignore);
}

void ADLHUD::DrawNameplates(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const FVector Here = Hero->GetActorLocation();
	for (TActorIterator<ADLCharacterBase> It(GetWorld()); It; ++It)
	{
		ADLCharacterBase* Other = *It;
		// ui_modern (Whitie 8 Dec: "player name and title should be above head"): your own hero shows its name and
		// title too (no health bar: that is on the HUD). dl.HUD.SelfNameplate 0 = old behaviour (nothing over you).
		static IConsoleVariable* CVarSelfPlate = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.SelfNameplate"), 1,
			TEXT("ui_modern: 1 = your own hero's name and title above its head, 0 = none."), ECVF_Default);
		const bool bSelf = Other == Hero;
		if ((bSelf && (!CVarSelfPlate || CVarSelfPlate->GetInt() == 0)) || Other->IsDead())
		{
			continue;
		}
		if (bSelf)
		{
			DrawHeroNameTitle(Other, Hero, true);
			continue;
		}
		const float Dist = FVector::Dist(Other->GetActorLocation(), Here);
		if (Dist > 3500.f)
		{
			continue;
		}
		const FVector Head = Other->GetActorLocation() + FVector(0.f, 0.f, Other->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 35.f);
		const FVector Screen = Canvas->Project(Head);
		if (Screen.Z <= 0.f || Screen.X < 0.f || Screen.X > Canvas->ClipX || Screen.Y < 0.f || Screen.Y > Canvas->ClipY)
		{
			continue;
		}

		const ADLEnemyCharacter* Enemy = Cast<ADLEnemyCharacter>(Other);
		const EDLEnemyRank EnemyRank = Enemy ? Enemy->GetRank() : EDLEnemyRank::Normal;
		const bool bPassive = Enemy && !Enemy->IsAggressive();

		// Bigger, fancier bars for higher ranks.
		float W = 96.f * S, H = 8.f * S;
		FLinearColor NameColor = Other->IsHero() ? FLinearColor(0.5f, 0.9f, 0.55f) : DLStyle::Parchment;
		if (EnemyRank == EDLEnemyRank::Elite) { W = 140.f * S; H = 11.f * S; NameColor = FLinearColor(1.f, 0.9f, 0.15f); }
		if (EnemyRank == EDLEnemyRank::Boss)  { W = 230.f * S; H = 15.f * S; NameColor = DLUtil::RarityColor(EDLRarity::Legendary); }

		FLinearColor Fill = DLStyle::Blood, Back = DLStyle::BloodDark;
		if (Other->IsHero()) { Fill = FLinearColor(0.15f, 0.55f, 0.2f); }
		else if (bPassive)   { Fill = DLStyle::Passive; Back = DLStyle::PassiveDark; }

		const bool bIsTarget = Hero->GetCurrentTarget() == Other;
		const float X = Screen.X - W * 0.5f, Y = Screen.Y - H;

		if (EnemyRank != EDLEnemyRank::Normal)
		{
			// Dark plate with bronze trim behind the bar; bosses get a second gold frame and end caps.
			if (DLUIModern::IsEnabled())
			{
				// ui_modern: rounded glass plate with a gold hairline behind elite / boss bars
				DLHUDModern::RoundedRect(Canvas, X - 5.f, Y - 5.f, W + 10.f, H + 10.f, (H + 10.f) * 0.5f, DLUIModern::GlassTop().CopyWithNewOpacity(0.72f));
				Frame(X - 5.f, Y - 5.f, W + 10.f, H + 10.f, DLUIModern::Hairline(), 1.f);
			}
			else
			{
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.75f), X - 5.f, Y - 5.f, W + 10.f, H + 10.f);
				Frame(X - 5.f, Y - 5.f, W + 10.f, H + 10.f, DLStyle::Bronze, 2.f);
			}
			if (EnemyRank == EDLEnemyRank::Boss)
			{
				Frame(X - 9.f, Y - 9.f, W + 18.f, H + 18.f, DLStyle::Gold, 1.f);
				const float Cap = 7.f * S;
				DrawRect(DLStyle::Gold, X - 9.f - Cap * 0.5f, Y + H * 0.5f - Cap * 0.5f, Cap, Cap);
				DrawRect(DLStyle::Gold, X + W + 9.f - Cap * 0.5f, Y + H * 0.5f - Cap * 0.5f, Cap, Cap);
			}
		}
		Bar(X, Y, W, H, Other->GetHealth() / Other->GetMaxHealth(), Fill, Back);
		if (bIsTarget)
		{
			const float Pad = EnemyRank == EDLEnemyRank::Boss ? 12.f : (EnemyRank == EDLEnemyRank::Elite ? 8.f : 3.f);
			Frame(X - Pad, Y - Pad, W + Pad * 2.f, H + Pad * 2.f, FLinearColor::White, 1.f);
		}
		// Rank badge before the bar: stars in a circle, 1 normal, 2 elite, 3 boss.
		if (Enemy)
		{
			const float BadgeRadius = (EnemyRank == EDLEnemyRank::Boss ? 21.f : (EnemyRank == EDLEnemyRank::Elite ? 15.f : 10.f)) * S;
			const float BadgeGap = EnemyRank == EDLEnemyRank::Boss ? 12.f : (EnemyRank == EDLEnemyRank::Elite ? 7.f : 3.f);
			DrawStarBadge(X - BadgeGap - BadgeRadius, Y + H * 0.5f, BadgeRadius, Enemy->GetStarCount(),
				EnemyRank == EDLEnemyRank::Normal ? DLStyle::Bronze : DLStyle::Gold);
		}
		const float NameGap = EnemyRank == EDLEnemyRank::Boss ? 30.f : (EnemyRank == EDLEnemyRank::Elite ? 25.f : 18.f);
		Text(FString::Printf(TEXT("%s  %d"), *Other->GetDisplayName(), Other->GetCharacterLevel()), Screen.X, Y - NameGap * S, NameColor, EnemyRank == EDLEnemyRank::Normal ? 0.72f : 0.85f, true);
		// Boss affixes: the rolled SubTitle under the boss bar; the affix hints under it while the boss is the target.
		if (EnemyRank == EDLEnemyRank::Boss)
		{
			if (const UDLBossAffixComponent* Affix = Other->FindComponentByClass<UDLBossAffixComponent>())
			{
				float LineY = Y + H + 12.f * S;
				if (!Affix->GetSubTitle().IsEmpty())
				{
					Text(Affix->GetSubTitle().ToString(), Screen.X, LineY, DLStyle::Parchment, 0.66f, true);
					LineY += 16.f * S;
				}
				if (bIsTarget)
				{
					for (const FText& Hint : Affix->GetHints())
					{
						Text(Hint.ToString(), Screen.X, LineY, DLStyle::Gold, 0.58f, true);
						LineY += 14.f * S;
					}
				}
			}
		}
		// Social pack: the hero's equipped title above the name, in its tier colour.
		if (Other->IsHero())
		{
			if (const UDLTitleComponent* Titles = UDLTitleComponent::FindFor(Other))
			{
				const FText TitleText = Titles->GetEquippedTitleText();
				if (!TitleText.IsEmpty())
				{
					Text(TitleText.ToString(), Screen.X, Y - (NameGap + 16.f) * S, Titles->GetEquippedTitleColor(), 0.62f, true);
				}
			}
		}
	}
}

// ui_modern: name + equipped title over a hero's head (used for your own hero; other heroes keep the nameplate above).
void ADLHUD::DrawHeroNameTitle(ADLCharacterBase* Other, ADLHeroCharacter* Hero, bool bSelf)
{
	if (!Canvas || !Other)
	{
		return;
	}
	const float S = UIScale;
	const FVector Head = Other->GetActorLocation() + FVector(0.f, 0.f, Other->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 30.f);
	const FVector Screen = Canvas->Project(Head);
	if (Screen.Z <= 0.f || Screen.X < 0.f || Screen.X > Canvas->ClipX || Screen.Y < 0.f || Screen.Y > Canvas->ClipY)
	{
		return;
	}
	// Fade out when the camera is very close (zoomed onto the hero) so the name never covers the screen centre.
	const APlayerController* PC = PlayerOwner;
	float Alpha = 1.f;
	if (PC && PC->PlayerCameraManager)
	{
		const float CamDist = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), Head);
		Alpha = FMath::Clamp((CamDist - 90.f) / 120.f, 0.f, 1.f);
	}
	if (Alpha <= 0.01f)
	{
		return;
	}
	const FLinearColor NameColor = (bSelf ? DLStyle::Gold : FLinearColor(0.5f, 0.9f, 0.55f)) * FLinearColor(1.f, 1.f, 1.f, Alpha);
	const float NameY = Screen.Y - 18.f * S;
	Text(FString::Printf(TEXT("%s  %d"), *Other->GetDisplayName(), Other->GetCharacterLevel()), Screen.X, NameY, NameColor, 0.74f, true);
	if (const UDLTitleComponent* Titles = UDLTitleComponent::FindFor(Other))
	{
		const FText TitleText = Titles->GetEquippedTitleText();
		if (!TitleText.IsEmpty())
		{
			Text(TitleText.ToString(), Screen.X, NameY - 15.f * S, Titles->GetEquippedTitleColor() * FLinearColor(1.f, 1.f, 1.f, Alpha), 0.62f, true);
		}
	}
}

// ui_modern: quest givers, vendors, smiths and boards show their name (and their service, small, under it) above
// their head, fading out with distance. Ambient crowd walkers have no names and show nothing.
//   dl.HUD.NPCNames 1 (0 = off), dl.HUD.NPCNameDistance 1800 (cm)
void ADLHUD::DrawNPCNames(ADLHeroCharacter* Hero)
{
	static IConsoleVariable* CVarOn = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.NPCNames"), 1,
		TEXT("ui_modern: 1 = names above quest givers, vendors and other town NPCs, 0 = off."), ECVF_Default);
	static IConsoleVariable* CVarDist = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.HUD.NPCNameDistance"), 1800.f,
		TEXT("ui_modern: how far (cm) NPC names are shown; they fade out over the last quarter."), ECVF_Default);
	if (!Canvas || !Hero || (CVarOn && CVarOn->GetInt() == 0))
	{
		return;
	}
	const float S = UIScale;
	const float MaxDist = CVarDist ? FMath::Max(200.f, CVarDist->GetFloat()) : 1800.f;
	const FVector Here = Hero->GetActorLocation();
	for (TActorIterator<ADLTownNPC> It(GetWorld()); It; ++It)
	{
		ADLTownNPC* NPC = *It;
		if (!NPC || NPC->IsHidden())
		{
			continue;
		}
		const float Dist = FVector::Dist(NPC->GetActorLocation(), Here);
		if (Dist > MaxDist)
		{
			continue;
		}
		FString Name;
		if (const UDLQuestNPCComponent* Q = NPC->GetQuestNPC())
		{
			Name = Q->GetDisplayName().ToString();
		}
		if (Name.IsEmpty())
		{
			Name = NPC->GetSpawnLabel();
		}
		if (Name.IsEmpty())
		{
			continue;
		}
		FVector Origin, Extent;
		NPC->GetActorBounds(true, Origin, Extent);
		const FVector Screen = Canvas->Project(FVector(NPC->GetActorLocation().X, NPC->GetActorLocation().Y, Origin.Z + Extent.Z + 18.f));
		if (Screen.Z <= 0.f || Screen.X < 0.f || Screen.X > Canvas->ClipX || Screen.Y < 0.f || Screen.Y > Canvas->ClipY)
		{
			continue;
		}
		const float Alpha = 1.f - FMath::Clamp((Dist - MaxDist * 0.75f) / (MaxDist * 0.25f), 0.f, 1.f);
		const FLinearColor NameColor = DLStyle::Parchment * FLinearColor(1.f, 1.f, 1.f, Alpha);
		Text(Name, Screen.X, Screen.Y - 16.f * S, NameColor, 0.70f, true);
		// Role under the name, from the spawn Services codes (Vendor;Craft;Enchant -> Blacksmith), in soft lavender.
		// Quest givers and boards get none (their ! / ? marker says it). Text() translates it (sk.dltext).
		static const TPair<const TCHAR*, const TCHAR*> Roles[] = {
			{ TEXT("Craft"), TEXT("Blacksmith") }, { TEXT("Enchant"), TEXT("Enchanter") }, { TEXT("DefenceCraft"), TEXT("Siegewright") },
			{ TEXT("Stable"), TEXT("Stable Master") }, { TEXT("Rest"), TEXT("Innkeeper") }, { TEXT("Ferry"), TEXT("Ferryman") },
			{ TEXT("Blessing"), TEXT("Priest") }, { TEXT("Waystone"), TEXT("Waystone Keeper") }, { TEXT("Duel"), TEXT("Duel Master") },
			{ TEXT("Vendor"), TEXT("Merchant") } };
		TArray<FString> Codes;
		NPC->GetServices().ParseIntoArray(Codes, TEXT(";"), true);
		const TCHAR* RoleLabel = nullptr;
		for (const TPair<const TCHAR*, const TCHAR*>& R : Roles)
		{
			if (Codes.ContainsByPredicate([&R](const FString& C) { return C.TrimStartAndEnd().Equals(R.Key, ESearchCase::IgnoreCase); }))
			{
				RoleLabel = R.Value;
				break;
			}
		}
		if (RoleLabel && !NPC->IsBoard())
		{
			Text(FString::Printf(TEXT("<%s>"), *DLLoc::T(FString(RoleLabel)).ToString()), Screen.X, Screen.Y - 2.f * S,
				FLinearColor(0.578f, 0.45f, 0.85f, 0.9f * Alpha), 0.56f, true);
		}
	}
}

void ADLHUD::DrawLootLabels(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const FVector Here = Hero->GetActorLocation();
	for (TActorIterator<ADLLootPickup> It(GetWorld()); It; ++It)
	{
		const FDLItem& Item = It->GetItem();
		if (!Item.IsValid() || FVector::Dist(It->GetActorLocation(), Here) > 3000.f)
		{
			continue;
		}
		const FVector Screen = Canvas->Project(It->GetActorLocation() + FVector(0.f, 0.f, 55.f));
		if (Screen.Z <= 0.f)
		{
			continue;
		}
		const FLinearColor Color = DLUtil::RarityColor(Item.Rarity);
		const float Scale = 0.78f + 0.06f * (int32)Item.Rarity;
		const float W = TextWidth(Item.Name, Scale) + 14.f * S;
		const float H = 20.f * S;
		if (DLUIModern::IsEnabled())
		{
			// ui_modern: rounded glass pill in the rarity colour
			DLHUDModern::RoundedRect(Canvas, Screen.X - W * 0.5f, Screen.Y - H * 0.5f, W, H, H * 0.5f, DLUIModern::GlassBase().CopyWithNewOpacity(0.78f));
			Frame(Screen.X - W * 0.5f, Screen.Y - H * 0.5f, W, H, Color * FLinearColor(1.f, 1.f, 1.f, 0.7f), 1.f);
		}
		else
		{
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.72f), Screen.X - W * 0.5f, Screen.Y - H * 0.5f, W, H);
			Frame(Screen.X - W * 0.5f, Screen.Y - H * 0.5f, W, H, Color * FLinearColor(1.f, 1.f, 1.f, 0.8f), 1.f);
		}
		Text(Item.Name, Screen.X, Screen.Y - H * 0.5f + 2.f * S, Color, Scale, true);
	}
}

void ADLHUD::DrawPickupPrompt(ADLHeroCharacter* Hero)
{
	if (Hero->IsDead() || Hero->IsDowned())
	{
		return;
	}
	TArray<ADLLootDropActor*> Drops;
	FString Verb;
	FString ItemName;
	FString More;
	FLinearColor NameColor = DLStyle::Parchment;
	if (Hero->GetPickupCandidates(Drops) > 0)
	{
		const ADLLootDropActor* Nearest = Drops[0];
		Verb = TEXT("Pick up ");
		ItemName = Nearest->GetDisplayName().ToString();
		More = Drops.Num() > 1 ? FString::Printf(TEXT("   (+%d more)"), Drops.Num() - 1) : FString();
		NameColor = UDLItemRarityLibrary::GetRarityColor(Nearest->GetRarity());
	}
	else
	{
		// No drop in range: the same key opens the nearest grave, else vendor (Royal UI, ADLHeroCharacter::Input_PickUp).
		// FindInteractTarget iterates actors, so it is asked every 0.25 s, not every frame.
		const float Now = GetWorld()->GetTimeSeconds();
		if (Now >= NextRoyalPromptProbe)
		{
			NextRoyalPromptProbe = Now + 0.25f;
			CachedRoyalPrompt = 0;
			if (const UDLRoyalWindowSubsystem* Royal = Hero->GetRoyalWindows())
			{
				ADLGraveActor* PromptGrave = nullptr;
				UDLVendorComponent* PromptVendor = nullptr;
				const bool bFound = !Royal->HasOpenWindow() && Royal->FindInteractTarget(PromptGrave, PromptVendor);
				if (bFound)
				{
					CachedRoyalPrompt = PromptGrave ? 1 : 2;
				}
				// crafting_ui: a Blacksmith / Enchanter in range wins over a farther shop (same rule as TryInteract)
				if (!PromptGrave && !Royal->HasOpenWindow())
				{
					const APlayerController* CraftPC = GetOwningPlayerController();
					const ULocalPlayer* CraftLP = CraftPC ? CraftPC->GetLocalPlayer() : nullptr;
					const UDLRoyalCraftUISubsystem* Craft = CraftLP ? CraftLP->GetSubsystem<UDLRoyalCraftUISubsystem>() : nullptr;
					if (Craft && Craft->PrefersStationOver(PromptVendor))
					{
						CachedRoyalPrompt = 3;
					}
				}
			}
		}
		if (CachedRoyalPrompt == 0)
		{
			return;
		}
		// Controller: Interact (X / Square) loots a grave's items at once before the window (ADLHeroCharacter::Input_Equip).
		const APlayerController* PromptPC = GetOwningPlayerController();
		const ULocalPlayer* PromptLP = PromptPC ? PromptPC->GetLocalPlayer() : nullptr;
		const UDLKeybindSubsystem* PromptKeys = PromptLP ? PromptLP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		const bool bPadPrompt = PromptKeys && PromptKeys->IsUsingGamepad();
		Verb = CachedRoyalPrompt == 1 ? (bPadPrompt ? TEXT("Loot grave") : TEXT("Open grave")) : (CachedRoyalPrompt == 3 ? TEXT("Craft") : TEXT("Trade"));
	}
	const float S = UIScale;
	// Key from Settings > Keybinds on the device used last ("F", "X", "Square"); "F" with the built-in keys.
	const FString KeyLabel = Hero->GetPickupKeyLabel();

	const float TextScale = 0.95f;
	const float KeyScale = 0.85f;
	const float Pad = 12.f * S;
	const float Gap = 10.f * S;
	const float KeyW = FMath::Max(24.f * S, TextWidth(KeyLabel, KeyScale) + 12.f * S);
	const float VerbW = TextWidth(Verb, TextScale);
	const float NameW = ItemName.IsEmpty() ? 0.f : TextWidth(ItemName, TextScale);
	const float MoreW = More.IsEmpty() ? 0.f : TextWidth(More, 0.8f);
	const float W = Pad + KeyW + Gap + VerbW + NameW + MoreW + Pad;
	const float H = 34.f * S;
	const float X = Canvas->ClipX * 0.5f - W * 0.5f;
	// Bottom-centre, just above the skill bar (its panel top is at ClipY - 112 * S).
	const float Y = Canvas->ClipY - 126.f * S - H;

	Panel(X, Y, W, H, 0.85f);
	// Key cap.
	const float KeyX = X + Pad, KeyY = Y + 5.f * S, KeyH = H - 10.f * S;
	DrawRect(DLStyle::PanelInner, KeyX, KeyY, KeyW, KeyH);
	Frame(KeyX, KeyY, KeyW, KeyH, DLStyle::Gold, 1.f);
	Text(KeyLabel, KeyX + KeyW * 0.5f, KeyY + 3.f * S, DLStyle::Gold, KeyScale, true);
	// "Pick up <name in rarity colour>  (+N more)".
	float TX = KeyX + KeyW + Gap;
	const float TY = Y + 7.f * S;
	Text(Verb, TX, TY, DLStyle::Parchment, TextScale);
	TX += VerbW;
	if (!ItemName.IsEmpty())
	{
		Text(ItemName, TX, TY, NameColor, TextScale);
	}
	TX += NameW;
	if (!More.IsEmpty())
	{
		Text(More, TX, TY + 2.f * S, DLStyle::Dim, 0.8f);
	}
}

void ADLHUD::DrawFloatingTexts()
{
	const float Now = GetWorld()->GetTimeSeconds();
	const float Life = 1.1f;
	FloatingTexts.RemoveAll([Now, Life](const FDLFloatingText& T) { return Now - T.StartTime > Life; });

	for (const FDLFloatingText& T : FloatingTexts)
	{
		const float Alpha = (Now - T.StartTime) / Life;
		const FVector Screen = Canvas->Project(T.WorldLocation + FVector(0.f, 0.f, Alpha * 90.f));
		if (Screen.Z <= 0.f)
		{
			continue;
		}
		FLinearColor Color = T.Color;
		Color.A = 1.f - FMath::Square(Alpha);
		const bool bBig = T.Text.EndsWith(TEXT("!")) || T.Text.StartsWith(TEXT("LEVEL"));
		Text(T.Text, Screen.X, Screen.Y, Color, bBig ? 1.6f : 1.1f, true);
	}
}

void ADLHUD::DrawLog(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const TArray<FDLLogLine>& Lines = Hero->GetLogLines();
	const float Now = GetWorld()->GetTimeSeconds();
	float Y = Canvas->ClipY - 205.f * S;
	for (int32 i = Lines.Num() - 1; i >= 0; --i)
	{
		FLinearColor Color = Lines[i].Color;
		Color.A = FMath::Clamp(10.f - (Now - Lines[i].Time), 0.f, 1.f);
		Text(Lines[i].Text, 18.f * S, Y, Color, 0.85f);
		Y -= 22.f * S;
	}
}

void ADLHUD::DrawItemTooltip(ADLHeroCharacter* Hero)
{
	const FDLItem* Item = Hero->GetLastPickedItem();
	if (!Item)
	{
		return;
	}
	const float S = UIScale;
	const TArray<FString> Lines = DLLoot::DescribeItem(*Item);
	const float W = 400.f * S;
	const float H = (64.f + Lines.Num() * 21.f) * S;
	const float X = Canvas->ClipX - W - 20.f * S;
	const float Y = Canvas->ClipY - H - 215.f * S;

	Panel(X, Y, W, H, 0.9f);
	const FLinearColor Color = DLUtil::RarityColor(Item->Rarity);
	DrawRect(Color * FLinearColor(1.f, 1.f, 1.f, 0.18f), X + 4.f, Y + 4.f, W - 8.f, 26.f * S);
	Text(Item->Name, X + W * 0.5f, Y + 8.f * S, Color, 1.0f, true);

	float LY = Y + 40.f * S;
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		FLinearColor LineColor = DLStyle::Parchment;
		if (i == 0)                               { LineColor = DLStyle::Dim; }
		else if (Lines[i].StartsWith(TEXT("*")))   { LineColor = FLinearColor(0.55f, 0.7f, 1.f); }
		else if (Lines[i].StartsWith(TEXT("Grants"))) { LineColor = FLinearColor(0.6f, 0.95f, 0.65f); }
		else if (Lines[i].StartsWith(TEXT("LEGENDARY"))) { LineColor = DLUtil::RarityColor(EDLRarity::Legendary); }
		Text(Lines[i], X + 14.f * S, LY, LineColor, 0.8f);
		LY += 21.f * S;
	}
	Text(DLHUDKeyTag(GetOwningPlayerController(), TEXT("Interact"), TEXT("[G]")) + TEXT("  equip"), X + W * 0.5f, Y + H - 24.f * S, DLStyle::Gold, 0.8f, true);
}

void ADLHUD::DrawCharacterPanel(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	const float W = 340.f * S;
	const float X = 18.f * S, Y = 18.f * S;

	TArray<TPair<FString, FLinearColor>> Lines;
	const TArray<FDLItem>& Equipped = Hero->GetEquipped();
	for (int32 i = 0; i < Equipped.Num(); ++i)
	{
		if (Equipped[i].IsValid())
		{
			Lines.Add({ FString::Printf(TEXT("%s: %s"), *DLUtil::EquipSlotName((EDLEquipSlot)i), *Equipped[i].Name), DLUtil::RarityColor(Equipped[i].Rarity) });
		}
	}

	const float H = (70.f + Lines.Num() * 19.f) * S;
	Panel(X, Y, W, H, 0.8f);
	Text(Hero->GetDisplayName(), X + 12.f * S, Y + 8.f * S, DLStyle::Gold, 1.0f);
	const FString LevelStr = FString::Printf(TEXT("Level %d"), Hero->GetCharacterLevel());
	Text(LevelStr, X + W - 12.f * S - TextWidth(LevelStr, 0.85f), Y + 9.f * S, DLStyle::Parchment, 0.85f);

	if (const UDLAttributeSet* A = Hero->GetAttributes())
	{
		Text(FString::Printf(TEXT("Dmg %d   Crit %d%%   Def %d   Speed +%d%%"),
			FMath::RoundToInt(A->GetWeaponDamage() + A->GetAttackPower()), FMath::RoundToInt(A->GetCritChance() + Hero->GetAttackHand().CritChance),
			FMath::RoundToInt(A->GetDefense()), FMath::RoundToInt(A->GetMoveSpeed())), X + 12.f * S, Y + 30.f * S, DLStyle::Dim, 0.72f);
	}

	float LY = Y + 56.f * S;
	for (const TPair<FString, FLinearColor>& Line : Lines)
	{
		Text(Line.Key, X + 12.f * S, LY, Line.Value, 0.72f);
		LY += 19.f * S;
	}

	const int32 Bag = Hero->GetInventory().Num();
	if (Bag > 0)
	{
		Text(FString::Printf(TEXT("Bag: %d items"), Bag), X + 12.f * S, Y + H + 4.f * S, DLStyle::Dim, 0.72f);
	}
}

void ADLHUD::DrawHelp()
{
	const float S = UIScale;
	static const TCHAR* Lines[] =
	{
		TEXT("W A S D          Move"),
		TEXT("Mouse            Look          Wheel: zoom"),
		TEXT("Left click       Light attack (hold to keep attacking)"),
		TEXT("Right click      Heavy attack"),
		TEXT("Tab              Target next enemy (shows its aggro ring)"),
		TEXT("1 - 8            Personal skills (a new one every 2 levels)"),
		TEXT("Q  E             Weapon spells"),
		TEXT("R                Ultimate (unlocks at level 24)"),
		TEXT("9                Legendary weapon spell"),
		TEXT("0  -  =          Skills 9-11 (skill bar slots past 8)"),
		TEXT("F5  V            4th weapon spell / full armour set spell"),
		TEXT("K                Open the card draft (Draft ready), again: Later"),
		TEXT("Left Ctrl        Dodge (brief invulnerability, uses a charge)"),
		TEXT("Caps Lock        Sprint (toggle by default: Settings)"),
		TEXT("Shift + 1 - 8    Relic bar"),
		TEXT("C                Crouch. While sprinting: slide"),
		TEXT("In water          Swim. Look down or hold C to dive, look up or Space to rise"),
		TEXT("Space            Jump. Hold into a wall: climb. Hold at a ledge: pull up"),
		TEXT("Sprint + Space   Vault low walls while sprinting"),
		TEXT("Space in air     Glider (if owned, 6 m up). C: dive. Click: Dive Strike"),
		TEXT("H                Mount / dismount (equipped mount)"),
		TEXT("F                Pick up item on the ground (again: the next one). None: open grave / trade"),
		TEXT("G                Interact. Else equip the last item you picked up"),
		TEXT("I                Inventory    N / G / P: Need / Greed / Pass a loot roll"),
		TEXT("B                Return Spell (once learned)"),
		TEXT("F1               Show or hide this panel"),
		TEXT("Esc or F10       Close window, else menu: settings, main menu, quit"),
	};
	const int32 Num = UE_ARRAY_COUNT(Lines);
	const float W = 660.f * S, H = (62.f + Num * 23.f) * S;
	const float X = Canvas->ClipX - W - 20.f * S, Y = 20.f * S;

	Panel(X, Y, W, H, 0.9f);
	Text(TEXT("DEATHLESS LANDS"), X + W * 0.5f, Y + 10.f * S, DLStyle::Gold, 1.25f, true);
	DrawRect(DLStyle::BronzeDim, X + 20.f * S, Y + 42.f * S, W - 40.f * S, 1.f);
	float LY = Y + 50.f * S;
	for (int32 i = 0; i < Num; ++i)
	{
		Text(Lines[i], X + 20.f * S, LY, DLStyle::Parchment, 0.82f, false, GEngine->GetMediumFont());
		LY += 23.f * S;
	}
}

void ADLHUD::DrawDownedScreen(ADLHeroCharacter* Hero)
{
	const UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero);
	if (!Death)
	{
		return;
	}
	const float S = UIScale;
	DrawRect(FLinearColor(0.05f, 0.f, 0.f, 0.45f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.38f;
	const float W = 620.f * S, H = 150.f * S;
	Panel(CX - W * 0.5f, CY - 30.f * S, W, H, 0.92f);
	const int32 Secs = FMath::CeilToInt(Death->GetReviveSecondsLeft());
	Text(FString::Printf(TEXT("DOWNED  %d:%02d"), Secs / 60, Secs % 60), CX, CY - 8.f * S, DLStyle::Blood * 1.6f, 2.0f, true);
	const int32 Free = Death->GetFreeRevives();
	if (Free > 0)
	{
		// The free revive is a button (never automatic): show the key the player really has on Interact.
		Text(FString::Printf(TEXT("%s  Rise again  (%d free revive%s left)"), *DLHUDKeyTag(GetOwningPlayerController(), TEXT("Interact"), TEXT("[G]")), Free, Free == 1 ? TEXT("") : TEXT("s")), CX, CY + 48.f * S, DLStyle::Gold, 1.0f, true);
	}
	else
	{
		Text(TEXT("No free revive left. An ally can still cast Revive."), CX, CY + 48.f * S, DLStyle::Parchment, 1.0f, true);
	}
	Text(TEXT("When the timer runs out, death is permanent."), CX, CY + 76.f * S, DLStyle::Dim, 0.9f, true);
}

void ADLHUD::DrawPairedInvite(ADLHeroCharacter* Hero)
{
	UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(Hero);
	if (!Paired || !Paired->HasIncomingInvite())
	{
		return;
	}
	// Accept Y / Decline N (paired README). Polled here so the prompt never takes mouse focus from combat;
	// a second answer (the UMG prompt's own buttons) is ignored by AnswerInvite.
	if (const APlayerController* PC = GetOwningPlayerController())
	{
		if (PC->WasInputKeyJustPressed(EKeys::Y) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up))
		{
			Paired->AnswerInvite(true);
			return;
		}
		if (PC->WasInputKeyJustPressed(EKeys::N) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down))
		{
			Paired->AnswerInvite(false);
			return;
		}
	}
	if (Paired->HasInvitePromptWidget())
	{
		return; // WBP_PairedInvite shows it
	}
	const FDLPairedInviteView& Invite = Paired->GetIncomingInvite();
	const float S = UIScale;
	const float CX = Canvas->ClipX * 0.5f, Y = Canvas->ClipY * 0.16f;
	const float W = 560.f * S, H = 112.f * S;
	Panel(CX - W * 0.5f, Y, W, H, 0.92f);
	Text(FString::Printf(TEXT("%s invites you to a Paired Ultimate"), *Invite.FromName.ToString()), CX, Y + 12.f * S, DLStyle::Gold, 1.0f, true);
	Text(Invite.ComboName.ToString(), CX, Y + 40.f * S, DLStyle::Parchment, 0.9f, true);
	Text(TEXT("[Y / D-pad Up]  Accept      [N / D-pad Down]  Decline"), CX, Y + 68.f * S, DLStyle::Gold, 0.9f, true);
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (GS && Invite.TimeoutSec > 0.f)
	{
		const float Left = FMath::Clamp((Invite.ExpiresServerTime - GS->GetServerWorldTimeSeconds()) / Invite.TimeoutSec, 0.f, 1.f);
		Bar(CX - W * 0.5f + 12.f * S, Y + H - 10.f * S, W - 24.f * S, 4.f * S, Left, DLStyle::Gold, DLStyle::BronzeDim);
	}
}

void ADLHUD::DrawDeathScreen(ADLHeroCharacter* Hero)
{
	const float S = UIScale;
	DrawRect(FLinearColor(0.12f, 0.f, 0.f, 0.55f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.38f;
	const float W = 620.f * S, H = 150.f * S;
	Panel(CX - W * 0.5f, CY - 30.f * S, W, H, 0.92f);
	Text(FString::Printf(TEXT("%s HAS FALLEN"), *Hero->GetDisplayName().ToUpper()), CX, CY - 8.f * S, DLStyle::Blood * 1.6f, 2.0f, true);
	Text(TEXT("Death is permanent. Your gear lies where you fell."), CX, CY + 48.f * S, DLStyle::Parchment, 1.0f, true);
	Text(TEXT("A new hero rises shortly..."), CX, CY + 76.f * S, DLStyle::Dim, 0.9f, true);
}
