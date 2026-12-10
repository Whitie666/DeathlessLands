#include "Inventory/DLLootDropActor.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Inventory/DLLootDropLookComponent.h"
#include "Loot/DLItemRarityLibrary.h"
#include "Audio/DLSoundLibrary.h"	// g3 (R5): loot drop sounds
#include "Audio/DLLootAudio.h"   // g7 R5: drop sound by rarity + legendary ground loop

#include "Components/SphereComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "UObject/ObjectKey.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace DLLootDropPrivate
{
	static float DropServerNow(const UWorld* W)
	{
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : (W ? W->GetTimeSeconds() : 0.f);
	}

	// Light budget registry (clients and listen hosts; never on a dedicated server). Drops of every world in this
	// process (PIE runs several), so each entry is filtered by its world.
	static TArray<TWeakObjectPtr<ADLLootDropActor>>& LootDropLightRegistry()
	{
		static TArray<TWeakObjectPtr<ADLLootDropActor>> Registry;
		return Registry;
	}
	// Last budget update time per world (one re-rank per world every LootDropLightInterval).
	static TMap<TObjectKey<UWorld>, double>& LootDropLightLastUpdate()
	{
		static TMap<TObjectKey<UWorld>, double> LastUpdate;
		return LastUpdate;
	}
	static constexpr float LootDropLightInterval = 0.5f;
}

ADLLootDropActor::ADLLootDropActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetUpdateFrequency(2.f);
	SetNetCullDistanceSquared(FMath::Square(8000.f)); // 80 m: beams visible from a distance

	Interact = CreateDefaultSubobject<USphereComponent>(TEXT("Interact"));
	Interact->InitSphereRadius(60.f);
	Interact->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Interact->SetGenerateOverlapEvents(true);
	SetRootComponent(Interact);

	// Same look as the prototype pickup's light; colour and strength are set from the rarity in ApplyRarityLook.
	RarityLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("RarityLight"));
	RarityLight->SetupAttachment(Interact);
	RarityLight->SetRelativeLocation(FVector(0.f, 0.f, 40.f));
	RarityLight->SetAttenuationRadius(300.f);
	RarityLight->SetCastShadows(false);
	RarityLight->SetIntensity(0.f);

	Look = CreateDefaultSubobject<UDLLootDropLookComponent>(TEXT("Look"));
}

void ADLLootDropActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLLootDropActor, Entry);
	DOREPLIFETIME(ADLLootDropActor, bRolling);
	DOREPLIFETIME(ADLLootDropActor, ReserveEndServerTime);
	DOREPLIFETIME(ADLLootDropActor, Allowed);
}

void ADLLootDropActor::InitDrop(const FDLInventoryEntry& InEntry, const TArray<APlayerState*>& InAllowed, float LockSeconds, float DespawnSeconds)
{
	check(HasAuthority());
	Entry = InEntry;
	Entry.bTradeLocked = false;
	Entry.bNew = false;
	Reserve(InAllowed, LockSeconds);
	if (DespawnSeconds > 0.f) GetWorldTimerManager().SetTimer(DespawnTimer, this, &ADLLootDropActor::Despawn, DespawnSeconds, false);
	OnRep_Entry();
}

void ADLLootDropActor::Reserve(const TArray<APlayerState*>& Players, float Seconds)
{
	Allowed.Reset();
	for (APlayerState* P : Players) { if (P) Allowed.Add(P); }
	// Reserved with no end time = until it despawns (a solo killer's own drop, overflow from a full bag).
	ReserveEndServerTime = Allowed.Num() == 0 ? 0.f : (Seconds > 0.f ? DLLootDropPrivate::DropServerNow(GetWorld()) + Seconds : TNumericLimits<float>::Max());
	ForceNetUpdate();
}

float ADLLootDropActor::GetReserveSecondsLeft() const
{
	if (Allowed.Num() == 0) return 0.f;
	return FMath::Max(0.f, ReserveEndServerTime - DLLootDropPrivate::DropServerNow(GetWorld()));
}

bool ADLLootDropActor::CanBePickedUpBy(const APlayerState* PS) const
{
	if (!PS || bConsumed || bRolling) return false;
	if (GetReserveSecondsLeft() <= 0.f) return true;
	return Allowed.ContainsByPredicate([PS](const TObjectPtr<APlayerState>& P) { return P.Get() == PS; });
}

bool ADLLootDropActor::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
	if (GetReserveSecondsLeft() > 0.f)
	{
		const APlayerController* PC = Cast<APlayerController>(RealViewer);
		const APlayerState* ViewerPS = PC ? PC->PlayerState.Get() : nullptr;
		if (!ViewerPS || !Allowed.ContainsByPredicate([ViewerPS](const TObjectPtr<APlayerState>& P) { return P.Get() == ViewerPS; })) return false; // other players don't even see reserved loot
	}
	return Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
}

EDLRarity ADLLootDropActor::GetRarity() const { return UDLInventoryRules::GetEntryRarity(Entry); }
FText ADLLootDropActor::GetDisplayName() const { return UDLInventoryRules::GetEntryDisplayName(Entry); }

void ADLLootDropActor::SetRolling(bool bInRolling)
{
	bRolling = bInRolling;
	OnRep_Rolling();
	ForceNetUpdate();
}

void ADLLootDropActor::ConsumeForPickup()
{
	if (!HasAuthority() || bConsumed) return;
	bConsumed = true;
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		if (Entry.Kind != EDLEntryKind::Stack) LD->ReleaseUniqueId(Entry.EntryId);
	}
	SetLifeSpan(0.1f);
	SetActorHiddenInGame(true);
}

void ADLLootDropActor::RestoreAfterFailedPickup(const FDLInventoryEntry& InEntry)
{
	if (!HasAuthority()) return;
	bConsumed = false;
	Entry = InEntry;
	SetLifeSpan(0.f);
	SetActorHiddenInGame(false);
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		if (Entry.Kind != EDLEntryKind::Stack) LD->ClaimUniqueId(Entry.EntryId, this);
	}
}

void ADLLootDropActor::OnRep_Entry()
{
	ApplyRarityLook();
	BP_OnEntrySet(GetRarity(), GetDisplayName());
	UDLSoundLibrary::PlayLootDropped(this, (int32)GetRarity()); // g3 (R5): Loot.Drop.<Rarity> + legendary loop, once per drop
}

void ADLLootDropActor::ApplyRarityLook()
{
	if (GetNetMode() == NM_DedicatedServer) return; // nothing renders there
	const EDLRarity Rarity = GetRarity();
	const int32 Tier = static_cast<int32>(Rarity); // 0 Common .. 5 Legendary
	const FLinearColor Color = UDLItemRarityLibrary::GetRarityColor(Rarity);
	// 6 Dec: was 2500 + 3500 x Tier, which blew the floor and the pouch out to flat colour from Heroic up (pouch shots).
	const float RarityIntensity = 400.f + 500.f * Tier;
	if (RarityLight)
	{
		RarityLight->SetLightColor(Color);
		RarityLight->SetIntensity(RarityIntensity);
		RarityLight->SetAttenuationRadius(300.f + 120.f * Tier);
	}
	// Every point light of the drop (the BP's LootGlow was a fixed pale yellow) takes the rarity colour and joins the
	// light budget with its own intensity as the base.
	{
		// A BP light's base is its own intensity the first time (a later call must not take the budget-scaled value).
		TArray<TPair<TWeakObjectPtr<UPointLightComponent>, float>> OldBudget = MoveTemp(BudgetLights);
		BudgetLights.Reset();
		TArray<UPointLightComponent*> Lights;
		GetComponents<UPointLightComponent>(Lights);
		for (UPointLightComponent* L : Lights)
		{
			if (!L) continue;
			float Base = RarityIntensity;
			if (L != RarityLight)
			{
				L->SetLightColor(Color);
				const TPair<TWeakObjectPtr<UPointLightComponent>, float>* Old = OldBudget.FindByPredicate(
					[L](const TPair<TWeakObjectPtr<UPointLightComponent>, float>& P) { return P.Key.Get() == L; });
				Base = Old ? Old->Value : L->Intensity;
			}
			BudgetLights.Emplace(L, Base);
		}
	}
	SetLightBudget(bBudgetLit, BudgetScale);

	// Pouch / chest look (code/loot-visuals): swaps the mesh and puts colour + glow in Custom Primitive Data, no MIDs, so
	// same-look drops stay auto-instanced. It runs first; when it has a valid look (its pouch / chest mesh is on the
	// mesh component) that component owns the colour and the MID tint below leaves it alone. Its sparkle is Niagara
	// (no point light); the light budget above covers the drop's point lights either way.
	const UMeshComponent* LookOwnedMesh = nullptr;
	if (Look)
	{
		Look->ApplyLook(Rarity, Color, RarityGlowScale * (1.f + 0.4f * Tier)); // 6 Dec: rim 1..3 instead of 1..6
		if (Look->HasValidLook()) LookOwnedMesh = Look->GetLootMesh();
	}

	// Mesh colour: a dynamic material instance per slot with the rarity colour on MeshColorParam ("Color" on the engine
	// BasicShapeMaterial of the placeholder cube) and RarityColorParam / RarityGlowParam (a real loot material).
	// Only meshes the Look component does not own (the placeholder cube until setup_loot_look.py made SM_LootPouch).
	static TWeakObjectPtr<UMaterialInterface> LootDropFallbackMaterial;
	TArray<UMeshComponent*> Meshes;
	GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* M : Meshes)
	{
		if (!M || M == LookOwnedMesh) continue;
		for (int32 i = 0; i < M->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Mat = M->GetMaterial(i);
			if (!Mat)
			{
				// No material = engine default (grey checker): use the basic shape material so the colour shows.
				if (!LootDropFallbackMaterial.IsValid())
				{
					LootDropFallbackMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
				}
				Mat = LootDropFallbackMaterial.Get();
				if (!Mat) continue;
			}
			UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Mat);
			if (!MID || MID->GetOuter() != M)
			{
				MID = UMaterialInstanceDynamic::Create(Mat, M);
				if (!MID) continue;
				M->SetMaterial(i, MID);
			}
			if (!MeshColorParam.IsNone()) MID->SetVectorParameterValue(MeshColorParam, Color);
			if (!RarityColorParam.IsNone()) MID->SetVectorParameterValue(RarityColorParam, Color);
			if (!RarityGlowParam.IsNone()) MID->SetScalarParameterValue(RarityGlowParam, RarityGlowScale * (1.f + Tier));
		}
		// Same values through the component path too (covers slots a BP added after the loop, harmless otherwise).
		if (!MeshColorParam.IsNone()) M->SetVectorParameterValueOnMaterials(MeshColorParam, FVector(Color.R, Color.G, Color.B));
		if (!RarityColorParam.IsNone()) M->SetVectorParameterValueOnMaterials(RarityColorParam, FVector(Color.R, Color.G, Color.B));
		if (!RarityGlowParam.IsNone()) M->SetScalarParameterValueOnMaterials(RarityGlowParam, RarityGlowScale * (1.f + Tier));
	}
}

void ADLLootDropActor::SetLightBudget(bool bLit, float IntensityScale)
{
	bBudgetLit = bLit;
	BudgetScale = IntensityScale;
	for (const TPair<TWeakObjectPtr<UPointLightComponent>, float>& L : BudgetLights)
	{
		UPointLightComponent* Light = L.Key.Get();
		if (!Light) continue;
		if (Light->IsVisible() != bLit) Light->SetVisibility(bLit);
		if (bLit) Light->SetIntensity(L.Value * IntensityScale);
	}
}

void ADLLootDropActor::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) return;
	DLLootDropPrivate::LootDropLightRegistry().Add(this);
	// Staggered start; whichever drop of this world fires first after the interval re-ranks them all.
	GetWorldTimerManager().SetTimer(LightBudgetTimer, this, &ADLLootDropActor::UpdateLightBudget, DLLootDropPrivate::LootDropLightInterval, true,
		FMath::FRandRange(0.05f, DLLootDropPrivate::LootDropLightInterval));
}

void ADLLootDropActor::UpdateLightBudget()
{
	UWorld* World = GetWorld();
	if (!World) return;
	const double Now = World->GetTimeSeconds();
	double& Last = DLLootDropPrivate::LootDropLightLastUpdate().FindOrAdd(TObjectKey<UWorld>(World), -1000.0);
	if (Now - Last < DLLootDropPrivate::LootDropLightInterval * 0.9f) return;
	Last = Now;

	// Where the local player is (pawn, else camera).
	const APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->IsLocalController()) return;
	FVector Viewer;
	if (const APawn* P = PC->GetPawn()) Viewer = P->GetActorLocation();
	else if (PC->PlayerCameraManager) Viewer = PC->PlayerCameraManager->GetCameraLocation();
	else return;

	struct FLootDropLightRank { ADLLootDropActor* Drop; float DistSq; };
	TArray<FLootDropLightRank> Ranked;
	TArray<TWeakObjectPtr<ADLLootDropActor>>& Registry = DLLootDropPrivate::LootDropLightRegistry();
	for (int32 i = Registry.Num() - 1; i >= 0; --i)
	{
		ADLLootDropActor* D = Registry[i].Get();
		if (!D) { Registry.RemoveAtSwap(i); continue; }
		if (D->GetWorld() != World || D->IsHidden()) continue;
		Ranked.Add({ D, static_cast<float>(FVector::DistSquared(D->GetActorLocation(), Viewer)) });
	}
	Ranked.Sort([](const FLootDropLightRank& A, const FLootDropLightRank& B) { return A.DistSq < B.DistSq; });

	const float CrowdSq = FMath::Square(CrowdRadius);
	int32 Crowd = 0;
	for (const FLootDropLightRank& R : Ranked) { if (R.DistSq <= CrowdSq) ++Crowd; else break; }
	const float Scale = (CrowdSoftCap > 0 && Crowd > CrowdSoftCap)
		? FMath::Max(CrowdMinIntensityScale, FMath::Sqrt(static_cast<float>(CrowdSoftCap) / static_cast<float>(Crowd)))
		: 1.f;
	for (int32 i = 0; i < Ranked.Num(); ++i)
	{
		const bool bLit = MaxLitDrops <= 0 || i < MaxLitDrops;
		if (Ranked[i].Drop->bBudgetLit != bLit || !FMath::IsNearlyEqual(Ranked[i].Drop->BudgetScale, Scale, 0.01f))
		{
			Ranked[i].Drop->SetLightBudget(bLit, Scale);
		}
	}
}
void ADLLootDropActor::OnRep_Rolling() { BP_OnRollingChanged(bRolling); }

void ADLLootDropActor::Despawn()
{
	if (!HasAuthority() || bConsumed) return;
	if (bRolling) // never vanish mid-roll; check again shortly
	{
		GetWorldTimerManager().SetTimer(DespawnTimer, this, &ADLLootDropActor::Despawn, 10.f, false);
		return;
	}
	bConsumed = true;
	Destroy();
}

void ADLLootDropActor::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(DespawnTimer);
	GetWorldTimerManager().ClearTimer(LightBudgetTimer);
	{
		TArray<TWeakObjectPtr<ADLLootDropActor>>& Registry = DLLootDropPrivate::LootDropLightRegistry();
		Registry.RemoveAllSwap([this](const TWeakObjectPtr<ADLLootDropActor>& W) { return !W.IsValid() || W.Get() == this; });
		if (UWorld* World = GetWorld())
		{
			const bool bWorldHasDrops = Registry.ContainsByPredicate([World](const TWeakObjectPtr<ADLLootDropActor>& W) { return W.IsValid() && W->GetWorld() == World; });
			if (!bWorldHasDrops) DLLootDropPrivate::LootDropLightLastUpdate().Remove(TObjectKey<UWorld>(World));
		}
	}
	if (HasAuthority() && Entry.Kind != EDLEntryKind::Stack && !bConsumed)
	{
		if (UDLLootDistributionSubsystem* LD = GetWorld() ? GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr) LD->ReleaseUniqueId(Entry.EntryId);
	}
	Super::EndPlay(Reason);
}
