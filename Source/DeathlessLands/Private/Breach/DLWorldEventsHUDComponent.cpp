#include "Breach/DLWorldEventsHUDComponent.h"
#include "UI/DLHUD.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Audio/DLSoundLibrary.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "DLWorldEventsHUD"

namespace DLWorldEventsHUDPrivate
{
	/** 5.8: AHUD::Canvas is protected; our HUD exposes it. */
	static UCanvas* HUDCanvas(const AHUD* HUD)
	{
		const ADLHUD* H = Cast<ADLHUD>(HUD);
		return H ? H->GetHUDCanvas() : nullptr;
	}

	bool WorldEventHUDIsImportant(EDLWorldEventKind Kind)
	{
		return Kind == EDLWorldEventKind::RaidMarch || Kind == EDLWorldEventKind::TownRaid || Kind == EDLWorldEventKind::WorldBoss;
	}

	FLinearColor WorldEventAnnouncementColor(EDLWorldAnnouncement Kind)
	{
		switch (Kind)
		{
		case EDLWorldAnnouncement::RaidVictory:
		case EDLWorldAnnouncement::BreachCleared:
		case EDLWorldAnnouncement::MarchBroken:
		case EDLWorldAnnouncement::BuildingRepaired:
		case EDLWorldAnnouncement::TownRestored:      return FLinearColor(0.55f, 1.f, 0.6f);
		case EDLWorldAnnouncement::RaidHorn:
		case EDLWorldAnnouncement::MarchBegun:
		case EDLWorldAnnouncement::MarchArrived:
		case EDLWorldAnnouncement::WaveIncoming:
		case EDLWorldAnnouncement::RaidDefeat:
		case EDLWorldAnnouncement::BuildingRuined:
		case EDLWorldAnnouncement::WorldBossWarning:
		case EDLWorldAnnouncement::WorldBossAppeared: return FLinearColor(1.f, 0.4f, 0.3f);
		default:                                      return FLinearColor(0.95f, 0.82f, 0.5f);
		}
	}
}

UDLWorldEventsHUDComponent::UDLWorldEventsHUDComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UDLWorldEventsHUDComponent::TryBind()
{
	UDLWorldEventsComponent* WE = UDLWorldEventsComponent::GetWorldEvents(this);   // on the GameState; may arrive late
	if (WE && WE != Bound.Get())
	{
		if (UDLWorldEventsComponent* Old = Bound.Get()) { Old->OnAnnouncement.RemoveDynamic(this, &ThisClass::HandleAnnouncement); }
		WE->OnAnnouncement.AddUniqueDynamic(this, &ThisClass::HandleAnnouncement);
		Bound = WE;
	}
}

void UDLWorldEventsHUDComponent::HandleAnnouncement(EDLWorldAnnouncement Kind, const FText& Text, FVector Location)
{
	FBanner B;
	B.Kind = Kind;
	B.Text = Text.IsEmpty() ? UEnum::GetDisplayValueAsText(Kind) : Text;
	Banners.Add(B);
	if (Banners.Num() > 6) { Banners.RemoveAt(0); }   // a burst (waves, ruins) never floods the screen
}

FLinearColor UDLWorldEventsHUDComponent::GetMarkerColor(const FDLWorldEventMarker& M)
{
	switch (M.Kind)
	{
	case EDLWorldEventKind::Breach:
		return M.Tier >= EDLBreachTier::S ? FLinearColor(1.f, 0.25f, 0.2f) : FLinearColor(0.62f, 0.32f, 1.f);
	case EDLWorldEventKind::RaidMarch:
	case EDLWorldEventKind::TownRaid:  return FLinearColor(1.f, 0.2f, 0.15f);
	case EDLWorldEventKind::RareBoss:  return FLinearColor(1.f, 0.55f, 0.1f);
	case EDLWorldEventKind::WorldBoss: return FLinearColor(1.f, 0.85f, 0.2f);
	}
	return FLinearColor::White;
}

FText UDLWorldEventsHUDComponent::GetMarkerTitle(const FDLWorldEventMarker& M)
{
	if (!M.Label.IsEmpty()) { return M.Label; }
	switch (M.Kind)
	{
	case EDLWorldEventKind::Breach:    return FText::Format(LOCTEXT("Breach", "Breach {0}"), UEnum::GetDisplayValueAsText(M.Tier));
	case EDLWorldEventKind::RaidMarch: return LOCTEXT("March", "Army on the march");
	case EDLWorldEventKind::TownRaid:  return LOCTEXT("Raid", "Town raid");
	case EDLWorldEventKind::RareBoss:  return LOCTEXT("RareBoss", "Rare boss");
	case EDLWorldEventKind::WorldBoss: return LOCTEXT("WorldBoss", "World boss");
	}
	return FText::GetEmpty();
}

TArray<FDLHUDMapMarker> UDLWorldEventsHUDComponent::GetMinimapMarkers(const UObject* WorldContext)
{
	TArray<FDLHUDMapMarker> Out;
	const UDLWorldEventsComponent* WE = UDLWorldEventsComponent::GetWorldEvents(WorldContext);
	if (!WE) { return Out; }
	for (const FDLWorldEventMarker& M : WE->GetMarkers())
	{
		if (!M.bShowOnMap) { continue; }
		FDLHUDMapMarker& H = Out.AddDefaulted_GetRef();
		H.Location = FVector(M.Location);
		H.Color = GetMarkerColor(M);
		H.Kind = M.Kind == EDLWorldEventKind::Breach ? EDLMinimapMarkerKind::Breach
			: (M.Kind == EDLWorldEventKind::RareBoss || M.Kind == EDLWorldEventKind::WorldBoss) ? EDLMinimapMarkerKind::Boss
			: EDLMinimapMarkerKind::WorldEvent;
		H.bTracked = DLWorldEventsHUDPrivate::WorldEventHUDIsImportant(M.Kind);   // sticks to the minimap edge
	}
	return Out;
}

void UDLWorldEventsHUDComponent::DrawHUD(AHUD* HUD, float UIScale)
{
	if (!HUD || !DLWorldEventsHUDPrivate::HUDCanvas(HUD)) { return; }
	TryBind();
	DrawMarkers(HUD, UIScale);
	DrawBanner(HUD, UIScale);
}

void UDLWorldEventsHUDComponent::DrawBanner(AHUD* HUD, float UIScale)
{
	if (Banners.Num() == 0) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	FBanner& B = Banners[0];
	if (B.ShownAt < 0.0)
	{
		B.ShownAt = Now;
		UDLSoundLibrary::PlayUISound(this, TEXT("UI.Notify"));
	}
	const float Age = static_cast<float>(Now - B.ShownAt);
	// Shorter while others wait in the queue.
	const float Life = Banners.Num() > 1 ? FMath::Min(BannerSeconds, 3.f) : BannerSeconds;
	if (Age > Life)
	{
		Banners.RemoveAt(0);
		return;
	}
	const float Alpha = FMath::Clamp(FMath::Min(Age / 0.3f, (Life - Age) / 0.6f), 0.f, 1.f);
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	const FString S = B.Text.ToString();
	const float Scale = UIScale * 1.1f;
	float W = 0.f, H = 0.f;
	HUD->GetTextSize(S, W, H, Font, Scale);
	const float CX = DLWorldEventsHUDPrivate::HUDCanvas(HUD)->ClipX * 0.5f;
	const float Y = DLWorldEventsHUDPrivate::HUDCanvas(HUD)->ClipY * 0.16f;
	const FLinearColor C = DLWorldEventsHUDPrivate::WorldEventAnnouncementColor(B.Kind);
	HUD->DrawRect(FLinearColor(0.02f, 0.01f, 0.03f, 0.7f * Alpha), CX - W * 0.5f - 24.f * UIScale, Y - 8.f * UIScale, W + 48.f * UIScale, H + 16.f * UIScale);
	HUD->DrawRect(FLinearColor(C.R, C.G, C.B, 0.9f * Alpha), CX - W * 0.5f - 24.f * UIScale, Y + H + 6.f * UIScale, W + 48.f * UIScale, 2.f * UIScale);
	HUD->DrawText(S, FLinearColor(C.R, C.G, C.B, Alpha), CX - W * 0.5f, Y, Font, Scale);
}

void UDLWorldEventsHUDComponent::DrawMarkers(AHUD* HUD, float UIScale)
{
	const UDLWorldEventsComponent* WE = Bound.Get();
	APlayerController* PC = HUD->PlayerOwner;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!WE || !PC || !Pawn) { return; }
	UCanvas* Canvas = DLWorldEventsHUDPrivate::HUDCanvas(HUD);
	if (!Canvas) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	FVector CamLoc; FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const float Margin = 48.f * UIScale;
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.5f;
	for (const FDLWorldEventMarker& M : WE->GetMarkers())
	{
		if (!M.bShowOnMap) { continue; }
		const FVector Where = FVector(M.Location) + FVector(0.f, 0.f, 600.f);
		const float Dist_m = FVector::Dist(Pawn->GetActorLocation(), Where) / 100.f;
		const bool bImportant = DLWorldEventsHUDPrivate::WorldEventHUDIsImportant(M.Kind);
		if (Dist_m > ScreenMarkerRange_m && !bImportant) { continue; }
		const bool bInFront = FVector::DotProduct(CamRot.Vector(), Where - CamLoc) > 0.f;
		const FVector P = Canvas->Project(Where);
		const bool bOnScreen = bInFront && P.X >= Margin && P.X <= Canvas->ClipX - Margin && P.Y >= Margin && P.Y <= Canvas->ClipY - Margin;
		const FLinearColor Col = GetMarkerColor(M);
		if (bOnScreen && Dist_m <= ScreenMarkerRange_m * (bImportant ? 4.f : 1.f))
		{
			const float R = 9.f * UIScale;
			// Diamond: two rotated-looking rects stacked (canvas has no rotated rect; a small cross reads fine).
			HUD->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), P.X - R - 2.f, P.Y - R - 2.f, 2.f * R + 4.f, 2.f * R + 4.f);
			HUD->DrawRect(Col, P.X - R, P.Y - 2.f * UIScale, 2.f * R, 4.f * UIScale);
			HUD->DrawRect(Col, P.X - 2.f * UIScale, P.Y - R, 4.f * UIScale, 2.f * R);
			FString Label = GetMarkerTitle(M).ToString();
			if (M.Level > 0) { Label += FString::Printf(TEXT("  Lv %d"), M.Level); }
			Label += FString::Printf(TEXT("  %d m"), FMath::RoundToInt(Dist_m));
			const float Left = WE->GetLiveRemaining(M);
			if (Left > 0.f) { Label += FString::Printf(TEXT("  %d:%02d"), FMath::FloorToInt(Left / 60.f), FMath::FloorToInt(FMath::Fmod(Left, 60.f))); }
			float W = 0.f, H = 0.f;
			HUD->GetTextSize(Label, W, H, Font, UIScale);
			HUD->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), P.X - W * 0.5f - 4.f, P.Y + R + 4.f, W + 8.f, H + 2.f);
			HUD->DrawText(Label, Col, P.X - W * 0.5f, P.Y + R + 5.f, Font, UIScale);
		}
		else if (bImportant)
		{
			// Edge pointer: from the screen centre toward the marker (flipped when it is behind the camera).
			FVector2D Dir(P.X - CX, P.Y - CY);
			if (!bInFront) { Dir = -Dir; }
			if (Dir.IsNearlyZero()) { Dir = FVector2D(0.f, -1.f); }
			Dir.Normalize();
			const float Tx = FMath::Abs(Dir.X) > KINDA_SMALL_NUMBER ? (CX - Margin) / FMath::Abs(Dir.X) : BIG_NUMBER;
			const float Ty = FMath::Abs(Dir.Y) > KINDA_SMALL_NUMBER ? (CY - Margin) / FMath::Abs(Dir.Y) : BIG_NUMBER;
			const float T = FMath::Min(Tx, Ty);
			const float X = CX + Dir.X * T, Y = CY + Dir.Y * T;
			const float R = 8.f * UIScale;
			HUD->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - R - 2.f, Y - R - 2.f, 2.f * R + 4.f, 2.f * R + 4.f);
			HUD->DrawRect(Col, X - R, Y - R, 2.f * R, 2.f * R);
			const FString D = FString::Printf(TEXT("%d m"), FMath::RoundToInt(Dist_m));
			HUD->DrawText(D, Col, X - 14.f * UIScale, Y + R + 3.f, Font, UIScale);
		}
	}
}

#undef LOCTEXT_NAMESPACE
