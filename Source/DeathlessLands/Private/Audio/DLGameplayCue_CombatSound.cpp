#include "Audio/DLGameplayCue_CombatSound.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLSoundLibrary.h"
#include "Engine/DataTable.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagsManager.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

bool UDLGameplayCue_CombatSound::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	const UObject* Ctx = MyTarget ? static_cast<const UObject*>(MyTarget) : Parameters.Instigator.Get();
	if (!Ctx || !Ctx->GetWorld() || Ctx->GetWorld()->GetNetMode() == NM_DedicatedServer) { return false; }
	UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(Ctx);
	if (!Audio) { return false; }

	const AActor* Instigator = Parameters.Instigator.Get();
	const FHitResult* Hit = Parameters.EffectContext.IsValid() ? Parameters.EffectContext.GetHitResult() : nullptr;
	FVector Loc = Parameters.Location;
	if (Loc.IsNearlyZero()) { Loc = Hit ? FVector(Hit->ImpactPoint) : (MyTarget ? MyTarget->GetActorLocation() : FVector::ZeroVector); }

	// Weapon type: tag on the spec, else ask the instigator.
	FName WeaponType = UDLSoundLibrary::WeaponTypeFromTags(Parameters.AggregatedSourceTags);
	if (WeaponType.IsNone() && Instigator && Instigator->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
	{
		WeaponType = IDLAudioActorInterface::Execute_GetMainWeaponType(Instigator);
	}

	switch (Kind)
	{
	case EDLCombatSoundKind::Swing:      UDLSoundLibrary::PlayWeaponSound(Ctx, WeaponType, TEXT("Swing"), Loc); return true;
	case EDLCombatSoundKind::SwingHeavy: UDLSoundLibrary::PlayWeaponSound(Ctx, WeaponType, TEXT("SwingHeavy"), Loc); return true;
	case EDLCombatSoundKind::Block:      Audio->PlaySlotAtLocation(Ctx, TEXT("Combat.Block"), Loc); return true;
	case EDLCombatSoundKind::Parry:      Audio->PlaySlotAtLocation(Ctx, TEXT("Combat.Parry"), Loc); return true;
	default: break;
	}

	// Hit: target material from its tags, else the physical material that was hit (walls, trees), else flesh.
	FName Material = UDLSoundLibrary::GetHitMaterial(MyTarget);
	const bool bTargetHasMaterialTag = MyTarget && Material != TEXT("Flesh");
	if (!bTargetHasMaterialTag && Hit && Hit->PhysMaterial.IsValid() && !Cast<APawn>(MyTarget))
	{
		const FName Surf = UDLAudioSubsystem::GetSurfaceName(Hit->PhysMaterial->SurfaceType);
		if (const UDataTable* T = Audio->GetFootstepSurfaces())
		{
			if (const FDLFootstepSurfaceRow* Row = T->FindRow<FDLFootstepSurfaceRow>(Surf, TEXT(""), false)) { Material = Row->HitMaterial; }
		}
	}

	static const FGameplayTag CritTag = UGameplayTagsManager::Get().RequestGameplayTag(TEXT("Damage.Crit"), /*ErrorIfNotFound*/ false);
	const bool bCrit = CritTag.IsValid() && (Parameters.AggregatedSourceTags.HasTagExact(CritTag) || Parameters.AggregatedTargetTags.HasTagExact(CritTag));
	const APawn* InstPawn = Cast<APawn>(Instigator);
	const bool bLocal = InstPawn && InstPawn->IsLocallyControlled();

	UDLSoundLibrary::PlayWeaponHit(Ctx, WeaponType, Material, Loc, bCrit, bLocal);
	return true;
}
