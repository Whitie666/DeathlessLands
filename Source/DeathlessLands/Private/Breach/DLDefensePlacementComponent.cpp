#include "Breach/DLDefensePlacementComponent.h"

#include "UI/DLHUD.h"
#include "Breach/DLTown.h"
#include "Breach/DLBreachSettings.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Audio/DLSoundLibrary.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "DLDefensePlacement"

namespace DLDefensePlacementPrivate
{
	FText PlaceResultText(EDLPlaceResult R)
	{
		switch (R)
		{
		case EDLPlaceResult::Ok:             return LOCTEXT("Ok", "Placed");
		case EDLPlaceResult::NoItem:         return LOCTEXT("NoItem", "You have none of those left");
		case EDLPlaceResult::TooFar:         return LOCTEXT("TooFar", "Too far away");
		case EDLPlaceResult::NotAllowedHere: return LOCTEXT("NotHere", "Only inside a town or near a march route");
		case EDLPlaceResult::Blocked:        return LOCTEXT("Blocked", "No room here");
		case EDLPlaceResult::InsideBreach:   return LOCTEXT("Breach", "Not inside a Breach");
		case EDLPlaceResult::UnknownDefense: return LOCTEXT("Unknown", "That is not a defence");
		}
		return FText::GetEmpty();
	}

	FString PlacementPrettyName(FName StackId)
	{
		FName Row; int32 Q = 0;
		FString S = UDLWorldEventsPlayerComponent::ParseDefenseStack(StackId, Row, Q) ? Row.ToString() : StackId.ToString();
		S.RemoveFromStart(TEXT("DEF_"));
		return FName::NameToDisplayString(S, false);
	}
}

// =============================================================================================
// Ghost
// =============================================================================================

ADLDefenseGhost::ADLDefenseGhost()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetActorEnableCollision(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Arrow = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Arrow"));
	Arrow->SetupAttachment(RootComponent);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (Cyl.Succeeded()) { Body->SetStaticMesh(Cyl.Object); }
	if (Cone.Succeeded()) { Arrow->SetStaticMesh(Cone.Object); }
	Body->SetRelativeScale3D(FVector(1.4f, 1.4f, 1.6f));
	Body->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
	Arrow->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.6f));
	Arrow->SetRelativeLocation(FVector(110.f, 0.f, 30.f));
	Arrow->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));   // points forward: shows the facing
	for (UStaticMeshComponent* C : { Body.Get(), Arrow.Get() })
	{
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCanEverAffectNavigation(false);
	}
}

void ADLDefenseGhost::SetValid(bool bValid)
{
	if (LastValid == (bValid ? 1 : 0)) { return; }
	LastValid = bValid ? 1 : 0;
	if (!MID)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			MID = UMaterialInstanceDynamic::Create(Base, this);
			Body->SetMaterial(0, MID);
			Arrow->SetMaterial(0, MID);
		}
	}
	if (MID) { MID->SetVectorParameterValue(TEXT("Color"), bValid ? FLinearColor(0.1f, 0.9f, 0.2f) : FLinearColor(0.95f, 0.1f, 0.08f)); }
}

// =============================================================================================
// Component
// =============================================================================================

UDLDefensePlacementComponent::UDLDefensePlacementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);   // ServerRepairNearest
}

void UDLDefensePlacementComponent::BeginPlay()
{
	Super::BeginPlay();
	if (const APlayerController* PC = GetPC(); PC && PC->IsLocalController())
	{
		SetComponentTickEnabled(true);
	}
}

void UDLDefensePlacementComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ADLDefenseGhost* G = Ghost.Get()) { G->Destroy(); }
	if (UDLInventoryComponent* Inv = BoundInventory.Get()) { Inv->OnConsumableNeedsUI.RemoveDynamic(this, &ThisClass::HandleConsumableNeedsUI); }
	Super::EndPlay(Reason);
}

APlayerController* UDLDefensePlacementComponent::GetPC() const
{
	return Cast<APlayerController>(GetOwner());
}

UDLWorldEventsPlayerComponent* UDLDefensePlacementComponent::GetWorldEventsPC() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UDLWorldEventsPlayerComponent>() : nullptr;
}

UDLInventoryComponent* UDLDefensePlacementComponent::GetInventory() const
{
	const APlayerController* PC = GetPC();
	const APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
	return PS ? UDLInventoryComponent::FindFor(PS) : nullptr;
}

void UDLDefensePlacementComponent::TryBindInventory()
{
	UDLInventoryComponent* Inv = GetInventory();
	if (Inv && Inv != BoundInventory.Get())
	{
		if (UDLInventoryComponent* Old = BoundInventory.Get()) { Old->OnConsumableNeedsUI.RemoveDynamic(this, &ThisClass::HandleConsumableNeedsUI); }
		Inv->OnConsumableNeedsUI.AddUniqueDynamic(this, &ThisClass::HandleConsumableNeedsUI);
		BoundInventory = Inv;
	}
	if (!bBoundPlaceResult)
	{
		if (UDLWorldEventsPlayerComponent* WE = GetWorldEventsPC())
		{
			WE->OnPlaceResult.AddUniqueDynamic(this, &ThisClass::HandlePlaceResult);
			bBoundPlaceResult = true;
		}
	}
}

void UDLDefensePlacementComponent::HandleConsumableNeedsUI(FName Effect, const FGuid& EntryId)
{
	if (Effect != TEXT("Defense")) { return; }
	FDLInventoryEntry E;
	if (UDLInventoryComponent* Inv = GetInventory(); Inv && Inv->FindEntry(EntryId, E))
	{
		BeginPlacement(E.StackId, E.StackLevel);
	}
}

void UDLDefensePlacementComponent::HandlePlaceResult(FName StackId, EDLPlaceResult Result)
{
	SetMessage(DLDefensePlacementPrivate::PlaceResultText(Result), Result == EDLPlaceResult::Ok);
	UDLSoundLibrary::PlayUISound(this, Result == EDLPlaceResult::Ok ? FName(TEXT("UI.Confirm")) : FName(TEXT("UI.Error")));
	if (Result == EDLPlaceResult::Ok && StackId == PlacingStack) { CancelPlacement(); }
}

void UDLDefensePlacementComponent::SetMessage(const FText& Text, bool bGood)
{
	Message = Text;
	bMessageGood = bGood;
	MessageUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + 3.0 : 0.0;
}

bool UDLDefensePlacementComponent::FindFirstDefenseStack(FName& OutStack, int32& OutLevel) const
{
	const UDLInventoryComponent* Inv = GetInventory();
	if (!Inv) { return false; }
	for (const FDLInventoryEntry& E : Inv->GetEntries())
	{
		if (E.Kind == EDLEntryKind::Stack && E.Count > 0 && E.StackId.ToString().StartsWith(TEXT("DEF_")))
		{
			OutStack = E.StackId;
			OutLevel = E.StackLevel;
			return true;
		}
	}
	return false;
}

void UDLDefensePlacementComponent::BeginPlacement(FName StackId, int32 StackLevel)
{
	if (StackId.IsNone()) { return; }
	PlacingStack = StackId;
	PlacingLevel = StackLevel;
	YawOffset = 0.f;
	if (!Ghost.IsValid() && GetWorld())
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		P.ObjectFlags |= RF_Transient;
		Ghost = GetWorld()->SpawnActor<ADLDefenseGhost>(ADLDefenseGhost::StaticClass(), FTransform::Identity, P);
	}
	if (ADLDefenseGhost* G = Ghost.Get()) { G->SetActorHiddenInGame(false); }
	UDLSoundLibrary::PlayUISound(this, TEXT("UI.Click"));
	UpdateGhost();
}

void UDLDefensePlacementComponent::CancelPlacement()
{
	PlacingStack = NAME_None;
	if (ADLDefenseGhost* G = Ghost.Get()) { G->SetActorHiddenInGame(true); }
}

void UDLDefensePlacementComponent::UpdateGhost()
{
	APlayerController* PC = GetPC();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UDLWorldEventsPlayerComponent* WE = GetWorldEventsPC();
	if (!PC || !Pawn || !WE) { return; }

	// Aim: the mouse cursor when it is shown, else the screen centre (the crosshair).
	FVector Origin, Dir;
	bool bAim = false;
	if (PC->bShowMouseCursor) { bAim = PC->DeprojectMousePositionToWorld(Origin, Dir); }
	if (!bAim)
	{
		int32 SX = 0, SY = 0;
		PC->GetViewportSize(SX, SY);
		bAim = PC->DeprojectScreenPositionToWorld(SX * 0.5f, SY * 0.5f, Origin, Dir);
	}
	const float Reach = UDLBreachSettings::Get()->PlaceReach_m * 100.f;
	FVector Target = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * FMath::Min(300.f, Reach);
	if (bAim)
	{
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(DLPlaceAim), false, Pawn);
		if (ADLDefenseGhost* G = Ghost.Get()) { Q.AddIgnoredActor(G); }
		if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 5000.f, ECC_Visibility, Q)) { Target = Hit.ImpactPoint; }
	}
	// Keep it inside the reach the server allows.
	FVector Flat = Target - Pawn->GetActorLocation();
	Flat.Z = 0.f;
	if (Flat.Size() > Reach - 25.f) { Target = Pawn->GetActorLocation() + Flat.GetSafeNormal() * (Reach - 25.f) + FVector(0.f, 0.f, Target.Z - Pawn->GetActorLocation().Z); }
	FHitResult Ground;
	FCollisionQueryParams GQ(SCENE_QUERY_STAT(DLPlaceGhostGround), false, Pawn);
	if (ADLDefenseGhost* G = Ghost.Get()) { GQ.AddIgnoredActor(G); }
	if (GetWorld()->LineTraceSingleByChannel(Ground, Target + FVector(0, 0, 300.f), Target - FVector(0, 0, 600.f), ECC_Visibility, GQ)) { Target = Ground.ImpactPoint; }

	GhostLocation = Target;
	GhostYaw = FRotator::NormalizeAxis(Pawn->GetActorRotation().Yaw + YawOffset);
	GhostResult = WE->CanPlaceAt(PlacingStack, GhostLocation);
	if (ADLDefenseGhost* G = Ghost.Get())
	{
		G->SetActorLocationAndRotation(GhostLocation, FRotator(0.f, GhostYaw, 0.f));
		G->SetValid(GhostResult == EDLPlaceResult::Ok);
	}
}

void UDLDefensePlacementComponent::Confirm()
{
	UDLWorldEventsPlayerComponent* WE = GetWorldEventsPC();
	if (!WE || !IsPlacing()) { return; }
	if (GhostResult != EDLPlaceResult::Ok)
	{
		SetMessage(DLDefensePlacementPrivate::PlaceResultText(GhostResult), false);
		UDLSoundLibrary::PlayUISound(this, TEXT("UI.Error"));
		return;
	}
	WE->RequestPlaceDefense(PlacingStack, PlacingLevel, GhostLocation, GhostYaw);   // the result comes back in HandlePlaceResult
}

UDLRaidTargetComponent* UDLDefensePlacementComponent::FindRuinedBuildingNear(const APawn* Pawn) const
{
	if (!Pawn || !GetWorld()) { return nullptr; }
	UDLRaidTargetComponent* Best = nullptr;
	float BestD2 = FMath::Square(RepairReach);
	for (TActorIterator<ADLTown> TownIt(GetWorld()); TownIt; ++TownIt)
	{
		if (!TownIt->IsInside(Pawn->GetActorLocation())) { continue; }
		// Buildings are the town's registered targets (server). Clients know only replicated buildings: walk the raid
		// target components of this world instead of every actor.
		const FVector PawnLoc = Pawn->GetActorLocation();
		auto ConsiderTarget = [&Best, &BestD2, &PawnLoc](UDLRaidTargetComponent* T)
		{
			const AActor* Owner = T ? T->GetOwner() : nullptr;
			if (!Owner || !T->IsBuilding() || !T->IsRuined()) { return; }
			const float D2 = FVector::DistSquared(Owner->GetActorLocation(), PawnLoc);
			if (D2 <= BestD2) { BestD2 = D2; Best = T; }
		};
		if (GetOwner() && GetOwner()->HasAuthority())
		{
			for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : TownIt->GetTargets()) { ConsiderTarget(W.Get()); }
		}
		else
		{
			for (TObjectIterator<UDLRaidTargetComponent> It; It; ++It)
			{
				if (It->GetWorld() == GetWorld() && IsValid(*It)) { ConsiderTarget(*It); }
			}
		}
		break;
	}
	return Best;
}

void UDLDefensePlacementComponent::RequestRepairNearest()
{
	ServerRepairNearest();
	SetMessage(LOCTEXT("RepairAsked", "Repairing... (needs the materials in your bag)"), true);
}

void UDLDefensePlacementComponent::ServerRepairNearest_Implementation()
{
	const APlayerController* PC = GetPC();
	UDLWorldEventsPlayerComponent* WE = GetWorldEventsPC();
	if (UDLRaidTargetComponent* B = WE ? FindRuinedBuildingNear(PC ? PC->GetPawn() : nullptr) : nullptr)
	{
		WE->RequestRepair(B);   // on the server this runs ServerRepair at once (range, town state and materials checked there)
	}
}

void UDLDefensePlacementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController()) { return; }
	TryBindInventory();
	const double Now = GetWorld()->GetTimeSeconds();

	if (IsPlacing())
	{
		if (!PC->GetPawn()) { CancelPlacement(); return; }
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp)) { YawOffset += 15.f; }
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown)) { YawOffset -= 15.f; }
		UpdateGhost();
		if (PC->WasInputKeyJustPressed(CancelKey) || PC->WasInputKeyJustPressed(EKeys::RightMouseButton))
		{
			CancelPlacement();
			UDLSoundLibrary::PlayUISound(this, TEXT("UI.Back"));
		}
		else if (PC->WasInputKeyJustPressed(PlaceKey) || PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			Confirm();
		}
		return;
	}

	// Not placing: refresh the repair hint twice a second; T repairs, else starts placing the first defence in the bag.
	if (Now >= NextRepairScan)
	{
		NextRepairScan = Now + 0.5;
		const UDLRaidTargetComponent* Ruin = FindRuinedBuildingNear(PC->GetPawn());
		RepairHint = Ruin ? FText::Format(LOCTEXT("RepairHint", "[{0}] Repair {1}"), PlaceKey.GetDisplayName(), FText::FromName(Ruin->ServiceRow)) : FText::GetEmpty();
	}
	if (PC->WasInputKeyJustPressed(PlaceKey) && PC->GetPawn())
	{
		if (!RepairHint.IsEmpty())
		{
			RequestRepairNearest();
		}
		else
		{
			FName Stack; int32 Level = 0;
			if (FindFirstDefenseStack(Stack, Level)) { BeginPlacement(Stack, Level); }
			else
			{
				// g7 R5: the client may not know a ruin the server knows (buildings attached at runtime on non-replicated
				// actors): let the server look for one itself; it answers through the normal repair result.
				ServerRepairNearest();
				SetMessage(LOCTEXT("NoDefense", "No town defence in your bag (craft one first)"), false);
			}
		}
	}
}

void UDLDefensePlacementComponent::DrawHUD(AHUD* HUD, float UIScale)
{
	const ADLHUD* DLHud = Cast<ADLHUD>(HUD);
	UCanvas* HudCanvas = DLHud ? DLHud->GetHUDCanvas() : nullptr;   // 5.8: AHUD::Canvas is protected
	if (!HUD || !HudCanvas || !GetWorld()) { return; }
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float CX = HudCanvas->ClipX * 0.5f;
	float Y = HudCanvas->ClipY * 0.72f;
	auto Line = [&](const FString& S, const FLinearColor& C)
	{
		float W = 0.f, H = 0.f;
		HUD->GetTextSize(S, W, H, Font, UIScale);
		HUD->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), CX - W * 0.5f - 8.f * UIScale, Y - 3.f * UIScale, W + 16.f * UIScale, H + 6.f * UIScale);
		HUD->DrawText(S, C, CX - W * 0.5f, Y, Font, UIScale);
		Y += H + 10.f * UIScale;
	};
	if (IsPlacing())
	{
		const bool bOk = GhostResult == EDLPlaceResult::Ok;
		Line(FString::Printf(TEXT("Place %s  -  [%s] / Enter / LMB place   [%s] / RMB cancel   wheel turns"),
			*DLDefensePlacementPrivate::PlacementPrettyName(PlacingStack), *PlaceKey.GetDisplayName().ToString(), *CancelKey.GetDisplayName().ToString()),
			FLinearColor(0.95f, 0.85f, 0.55f));
		if (!bOk) { Line(DLDefensePlacementPrivate::PlaceResultText(GhostResult).ToString(), FLinearColor(1.f, 0.35f, 0.3f)); }
	}
	else if (!RepairHint.IsEmpty())
	{
		Line(RepairHint.ToString(), FLinearColor(0.95f, 0.85f, 0.55f));
	}
	if (!Message.IsEmpty() && GetWorld()->GetTimeSeconds() < MessageUntil)
	{
		Line(Message.ToString(), bMessageGood ? FLinearColor(0.5f, 1.f, 0.55f) : FLinearColor(1.f, 0.35f, 0.3f));
	}
}

#undef LOCTEXT_NAMESPACE
