#include "PairedUltimate/DLPairedLibrary.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedBodyInterface.h"
#include "Abilities/DLSkillComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerState.h"

static UDataTable* DLPairedTable(const TSoftObjectPtr<UDataTable>& Soft) { return Soft.IsNull() ? nullptr : Soft.LoadSynchronous(); }

FName UDLPairedLibrary::GetUltimateTheme(const APlayerState* PS)
{
	const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PS);
	if (!Skills) { return NAME_None; }
	const FString Ult = Skills->GetSkillInSlot(UDLSkillComponent::UltimateInput).ToString(); // ULT_Ember_Supernova
	TArray<FString> Parts;
	Ult.ParseIntoArray(Parts, TEXT("_"));
	return (Parts.Num() >= 3 && Parts[0] == TEXT("ULT")) ? FName(*Parts[1]) : NAME_None;
}

const FDLPairedComboRow* UDLPairedLibrary::FindCombo(const UObject* WorldContext, FName ThemeA, FName ThemeB, FName* OutRow)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	UDataTable* T = DLPairedTable(S->ComboTable);
	if (!T) { return nullptr; }
	FName Row = S->FallbackCombo;
	if (!ThemeA.IsNone() && !ThemeB.IsNone())
	{
		const FString A = ThemeA.ToString(), B = ThemeB.ToString();
		Row = FName(*(A < B ? A + TEXT("_") + B : B + TEXT("_") + A));
	}
	const FDLPairedComboRow* R = T->FindRow<FDLPairedComboRow>(Row, TEXT("Paired"), false);
	if (!R) { Row = S->FallbackCombo; R = T->FindRow<FDLPairedComboRow>(Row, TEXT("Paired"), false); }
	if (OutRow) { *OutRow = Row; }
	(void)WorldContext;
	return R;
}

const FDLPairedSceneRow* UDLPairedLibrary::FindScene(FName Row)
{
	UDataTable* T = DLPairedTable(UDLPairedSettings::Get()->SceneTable);
	return T ? T->FindRow<FDLPairedSceneRow>(Row, TEXT("Paired"), false) : nullptr;
}

const FDLPairedCameraShotRow* UDLPairedLibrary::FindCameraShot(FName Row)
{
	UDataTable* T = DLPairedTable(UDLPairedSettings::Get()->CameraTable);
	return T ? T->FindRow<FDLPairedCameraShotRow>(Row, TEXT("Paired"), false) : nullptr;
}

FDLPairedBodyInfo UDLPairedLibrary::GetBodyInfo(const APawn* Pawn)
{
	if (Pawn && Pawn->GetClass()->ImplementsInterface(UDLPairedBody::StaticClass()))
	{
		return IDLPairedBody::Execute_GetPairedBodyInfo(const_cast<APawn*>(Pawn));
	}
	FDLPairedBodyInfo Info;
	if (const ACharacter* C = Cast<ACharacter>(Pawn))
	{
		Info.HeightCm = C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.f;
	}
	return Info;
}

static bool DLFrameMatches(EDLBodyFrame RowFrame, EDLBodyFrame Hero)
{
	return RowFrame == EDLBodyFrame::Any || RowFrame == Hero;
}

FName UDLPairedLibrary::PickScene(const UObject* WorldContext, const APawn* Initiator, const APawn* Partner, EDLTouchLevel MaxTouch,
	FName AvoidRow, FRandomStream& Rng, bool& bOutSwapRoles)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	bOutSwapRoles = false;
	UDataTable* T = DLPairedTable(S->SceneTable);
	if (!T || !Initiator || !Partner) { return S->FallbackScene; }

	const FDLPairedBodyInfo BI = GetBodyInfo(Initiator);
	const FDLPairedBodyInfo BP = GetBodyInfo(Partner);
	const FVector Mid = (Initiator->GetActorLocation() + Partner->GetActorLocation()) * 0.5f;
	const TArray<const AActor*> Ignore = { Initiator, Partner };

	// Biggest footprint the ground allows.
	float Slope = 0.f;
	MeasureGround(WorldContext, Mid, Ignore, Slope);
	int32 MaxFootprint = 0;
	if (Slope <= S->MaxSlopeDegForMedium)
	{
		if (HasClearance(WorldContext, Mid, S->ClearanceRadiusCm.Z, Ignore)) { MaxFootprint = 2; }
		else if (HasClearance(WorldContext, Mid, S->ClearanceRadiusCm.Y, Ignore)) { MaxFootprint = 1; }
	}

	struct FCand { FName Row; bool bSwap; float W; };
	TArray<FCand> Cands;
	float Total = 0.f;
	for (const TPair<FName, uint8*>& It : T->GetRowMap())
	{
		const FDLPairedSceneRow* R = reinterpret_cast<const FDLPairedSceneRow*>(It.Value);
		if (!R || R->Weight <= 0.f) { continue; }
		if (static_cast<uint8>(R->TouchLevel) > static_cast<uint8>(MaxTouch)) { continue; }
		if (static_cast<int32>(R->Footprint) > MaxFootprint) { continue; }
		if (R->LeadMontage.IsNull() && R->LeadMontageFemale.IsNull() && R->LeadMontageMale.IsNull()) { continue; } // not authored yet

		auto Fits = [R](const FDLPairedBodyInfo& L, const FDLPairedBodyInfo& F)
		{
			if (!DLFrameMatches(R->LeadFrame, L.Frame) || !DLFrameMatches(R->FollowFrame, F.Frame)) { return false; }
			const float Ratio = L.HeightCm / FMath::Max(1.f, F.HeightCm);
			return Ratio >= R->MinHeightRatio && Ratio <= R->MaxHeightRatio;
		};
		bool bSwap = false;
		if (!Fits(BI, BP))
		{
			if (!Fits(BP, BI)) { continue; }
			bSwap = true;
		}
		// Avoid repeating the last scene of this pair, unless it is the only one.
		const float W = R->Weight * (It.Key == AvoidRow ? 0.05f : 1.f);
		Cands.Add({ It.Key, bSwap, W });
		Total += W;
	}
	if (Cands.Num() == 0 || Total <= 0.f) { return S->FallbackScene; }
	float Pick = Rng.FRandRange(0.f, Total);
	for (const FCand& C : Cands)
	{
		Pick -= C.W;
		if (Pick <= 0.f) { bOutSwapRoles = C.bSwap; return C.Row; }
	}
	bOutSwapRoles = Cands.Last().bSwap;
	return Cands.Last().Row;
}

UAnimMontage* UDLPairedLibrary::LoadMontage(const FDLPairedSceneRow& Row, bool bLead, EDLBodyFrame Frame)
{
	const TSoftObjectPtr<UAnimMontage>& Female = bLead ? Row.LeadMontageFemale : Row.FollowMontageFemale;
	const TSoftObjectPtr<UAnimMontage>& Male = bLead ? Row.LeadMontageMale : Row.FollowMontageMale;
	const TSoftObjectPtr<UAnimMontage>& Generic = bLead ? Row.LeadMontage : Row.FollowMontage;
	if (Frame == EDLBodyFrame::Female && !Female.IsNull()) { return Female.LoadSynchronous(); }
	if (Frame == EDLBodyFrame::Male && !Male.IsNull()) { return Male.LoadSynchronous(); }
	if (!Generic.IsNull()) { return Generic.LoadSynchronous(); }
	if (!Female.IsNull()) { return Female.LoadSynchronous(); }
	return Male.IsNull() ? nullptr : Male.LoadSynchronous();
}

FTransform UDLPairedLibrary::FollowTransform(const FDLPairedSceneRow& Row, const FTransform& Origin)
{
	const FVector Local(Row.FollowOffsetCm, 0.f, 0.f);
	const FVector Loc = Origin.TransformPosition(Local);
	const FRotator Rot(0.f, Origin.Rotator().Yaw + Row.FollowYawDeg, 0.f);
	return FTransform(Rot, Loc);
}

bool UDLPairedLibrary::MeasureGround(const UObject* WorldContext, const FVector& Location, const TArray<const AActor*>& Ignore, float& OutSlopeDeg)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) { return false; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLPairedGround), false);
	for (const AActor* A : Ignore) { Q.AddIgnoredActor(A); }
	FHitResult Hit;
	if (!W->LineTraceSingleByChannel(Hit, Location + FVector(0, 0, 100), Location - FVector(0, 0, 250), ECC_Visibility, Q)) { return false; }
	OutSlopeDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Hit.ImpactNormal.Z, -1.f, 1.f)));
	return true;
}

bool UDLPairedLibrary::HasClearance(const UObject* WorldContext, const FVector& Location, float Radius, const TArray<const AActor*>& Ignore)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) { return false; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLPairedClear), false);
	for (const AActor* A : Ignore) { Q.AddIgnoredActor(A); }
	// Capsule from knee height up to above the head, so small ground clutter (grass, pebbles) doesn't count.
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, 80.f);
	return !W->OverlapAnyTestByChannel(Location + FVector(0, 0, 40 + 80), FQuat::Identity, ECC_WorldStatic, Shape, Q);
}

FTransform UDLPairedLibrary::ComputeOrigin(const APawn* Lead, const APawn* Follow, const FDLPairedSceneRow& Row)
{
	const FVector A = Lead->GetActorLocation();
	const FVector B = Follow->GetActorLocation();
	FVector Dir = (B - A).GetSafeNormal2D();
	if (Dir.IsNearlyZero()) { Dir = Lead->GetActorForwardVector().GetSafeNormal2D(); }
	// Centre the authored layout on the midpoint so neither hero walks far: lead stands half the offset back.
	const FVector Mid = (A + B) * 0.5f;
	FVector Origin = Mid - Dir * (Row.FollowOffsetCm * 0.5f);
	Origin.Z = A.Z; // capsule-centre height of the lead; both are on the ground (validated)
	return FTransform(Dir.Rotation(), Origin);
}
