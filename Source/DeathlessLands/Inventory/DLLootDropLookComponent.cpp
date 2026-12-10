#include "Inventory/DLLootDropLookComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

// Asset paths made by code/loot-visuals/ue_python/setup_loot_look.py (owned packs only: Dungeon tavern pouch + chest,
// LootDropVFX rarity systems). A BP child or BP_LootDrop can override any of them in the Look component's defaults.
namespace DLLootLookDefaults
{
	static const TCHAR* Pouch = TEXT("/Game/DeathlessLands/Loot/Meshes/SM_LootPouch.SM_LootPouch");
	static const TCHAR* Chest = TEXT("/Game/DeathlessLands/Loot/Meshes/SM_LootChest.SM_LootChest");
	static const TCHAR* RimOverlay = TEXT("/Game/DeathlessLands/Loot/Materials/M_DL_LootRimOverlay.M_DL_LootRimOverlay");
	static const TCHAR* FxCommon = TEXT("/Game/LootDropVFX/Systems/Rarity/NS_LootDrop_Common.NS_LootDrop_Common");
	static const TCHAR* FxUncommon = TEXT("/Game/LootDropVFX/Systems/Rarity/NS_LootDrop_Uncommon.NS_LootDrop_Uncommon");
	static const TCHAR* FxRare = TEXT("/Game/LootDropVFX/Systems/Rarity/NS_LootDrop_Rare.NS_LootDrop_Rare");
	static const TCHAR* FxEpic = TEXT("/Game/LootDropVFX/Systems/Rarity/NS_LootDrop_Epic.NS_LootDrop_Epic");
	static const TCHAR* FxMythic = TEXT("/Game/LootDropVFX/Systems/Rarity/NS_LootDrop_Mythic.NS_LootDrop_Mythic");

	static FDLLootDropLook MakeLook(const TCHAR* Mesh, float SizeCm, float BobCm, float Spin, const TCHAR* Fx, float FxScale)
	{
		FDLLootDropLook L;
		L.Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(Mesh));
		L.SizeCm = SizeCm;
		L.BobCm = BobCm;
		L.SpinTurnsPerSec = Spin;
		if (Fx) L.Sparkle = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(Fx));
		L.SparkleScale = FxScale;
		return L;
	}
}

UDLLootDropLookComponent::UDLLootDropLookComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false); // purely cosmetic, every machine builds it from the replicated entry

	using namespace DLLootLookDefaults;
	// Index = EDLRarity: Common, Magic, Rare, Epic, Heroic, Legendary. Sparkle tier rises with rarity; the colour
	// always comes from DT_Rarity (Whitie's colours), not from the pack system's own tint.
	RarityLooks.Add(MakeLook(Pouch, 30.f, 2.0f, 0.00f, nullptr, 1.0f));     // Common: pouch + light only (most drops)
	RarityLooks.Add(MakeLook(Pouch, 30.f, 2.0f, 0.00f, FxCommon, 0.5f));    // Magic
	RarityLooks.Add(MakeLook(Pouch, 36.f, 2.5f, 0.00f, FxUncommon, 0.6f));  // Rare
	RarityLooks.Add(MakeLook(Pouch, 40.f, 2.5f, 0.00f, FxRare, 0.7f));      // Epic
	RarityLooks.Add(MakeLook(Pouch, 42.f, 3.0f, 0.08f, FxEpic, 0.8f));      // Heroic: slow turn
	RarityLooks.Add(MakeLook(Chest, 48.f, 0.0f, 0.00f, FxMythic, 1.0f));    // Legendary: small chest, full beam

	RimOverlayMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(RimOverlay));
	for (const TCHAR* P : { TEXT("Color"), TEXT("C_Rays"), TEXT("C_Smoke"), TEXT("C_Circle"), TEXT("C_M_Flame"), TEXT("C_Magic_Floor"), TEXT("C_Fade_Magic") })
	{
		SparkleColorParams.Add(P);
	}
}

UStaticMeshComponent* UDLLootDropLookComponent::ResolveMeshComponent()
{
	if (LootMesh.IsValid()) return LootMesh.Get();
	AActor* Owner = GetOwner();
	if (!Owner) return nullptr;

	UStaticMeshComponent* Found = nullptr;
	TInlineComponentArray<UStaticMeshComponent*> Comps(Owner);
	for (UStaticMeshComponent* C : Comps)
	{
		if (C && C->GetFName() == MeshComponentName) { Found = C; break; }
	}
	if (!Found && Comps.Num() > 0) Found = Comps[0];
	if (!Found) // bare ADLLootDropActor (no BP_LootDrop): make the mesh at runtime
	{
		Found = NewObject<UStaticMeshComponent>(Owner, MeshComponentName);
		Found->SetupAttachment(Owner->GetRootComponent());
		Found->RegisterComponent();
		Owner->AddInstanceComponent(Found);
	}
	Found->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Found->SetGenerateOverlapEvents(false);
	Found->SetCanEverAffectNavigation(false);
	Found->SetCastShadow(false);
	Found->bReceivesDecals = false;
	Found->WorldPositionOffsetDisableDistance = WPODisableDistance;
	if (DrawDistance > 0.f) Found->SetCullDistance(DrawDistance);
	Found->MarkRenderStateDirty();
	LootMesh = Found;
	return Found;
}

void UDLLootDropLookComponent::ApplyLook(EDLRarity Rarity, FLinearColor Color, float Glow)
{
	if (GetNetMode() == NM_DedicatedServer || RarityLooks.Num() == 0) return;
	UStaticMeshComponent* M = ResolveMeshComponent();
	if (!M) return;

	const int32 Index = FMath::Clamp(static_cast<int32>(Rarity), 0, RarityLooks.Num() - 1);
	const FDLLootDropLook& L = RarityLooks[Index];

	if (Index != AppliedIndex)
	{
		AppliedIndex = Index;
		if (UStaticMesh* SM = L.Mesh.LoadSynchronous())
		{
			bLookMeshApplied = true;
			M->SetStaticMesh(SM);
			M->EmptyOverrideMaterials();
			UMaterialInterface* Mat = L.Material.LoadSynchronous();
			if (Mat)
			{
				for (int32 i = 0; i < M->GetNumMaterials(); ++i) M->SetMaterial(i, Mat);
			}
			// Fit: longest side = SizeCm, centred on the actor, bottom HoverCm above the ground.
			const FBox B = SM->GetBoundingBox();
			const float Longest = B.GetSize().GetMax();
			const float S = Longest > KINDA_SMALL_NUMBER ? L.SizeCm / Longest : 1.f;
			const FVector C = B.GetCenter();
			M->SetRelativeRotation(FRotator::ZeroRotator);
			M->SetRelativeScale3D(FVector(S));
			M->SetRelativeLocation(FVector(-C.X * S, -C.Y * S, -OriginAboveGroundCm + L.HoverCm - B.Min.Z * S));

			// Our loot materials draw the rim themselves; pack materials get the rim as an overlay.
			const UMaterialInterface* Shown = Mat ? Mat : SM->GetMaterial(0);
			const bool bOwnRim = Shown && !RimMaterialPrefix.IsEmpty() && Shown->GetName().StartsWith(RimMaterialPrefix);
			M->SetOverlayMaterial(bOwnRim ? nullptr : RimOverlayMaterial.LoadSynchronous());
		}
		else
		{
			bLookMeshApplied = false;
			UE_LOG(LogTemp, Warning, TEXT("DLLootDropLook: mesh %s for rarity %d not found; keeping the current mesh"),
				*L.Mesh.ToString(), Index);
		}
	}

	// Custom Primitive Data (no dynamic material instance, so drops stay auto-instanced):
	// 0-2 rarity colour, 3 glow (1 Common .. 6 Legendary), 4 bob cm, 5 spin turns/s.
	M->SetCustomPrimitiveDataVector3(0, FVector(Color.R, Color.G, Color.B));
	M->SetCustomPrimitiveDataFloat(3, Glow);
	M->SetCustomPrimitiveDataFloat(4, L.BobCm);
	M->SetCustomPrimitiveDataFloat(5, L.SpinTurnsPerSec);

	ApplySparkle(L, Color, L.SparkleScale);
}

void UDLLootDropLookComponent::ApplySparkle(const FDLLootDropLook& L, const FLinearColor& Color, float Scale)
{
	UNiagaraSystem* Sys = L.Sparkle.LoadSynchronous();
	if (!Sys)
	{
		if (SparkleComp) { SparkleComp->DestroyComponent(); SparkleComp = nullptr; }
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->GetRootComponent()) return;
	if (!SparkleComp || SparkleComp->GetAsset() != Sys)
	{
		if (SparkleComp) SparkleComp->DestroyComponent();
		SparkleComp = UNiagaraFunctionLibrary::SpawnSystemAttached(Sys, Owner->GetRootComponent(), NAME_None,
			FVector(0.f, 0.f, -OriginAboveGroundCm), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy*/ false, /*bAutoActivate*/ true, ENCPoolMethod::None, /*bPreCullCheck*/ true);
	}
	if (!SparkleComp) return; // pre-cull (too far / scalability) said no: fine, the light and mesh still show
	SparkleComp->SetRelativeScale3D(FVector(Scale));
	if (DrawDistance > 0.f) SparkleComp->SetCullDistance(DrawDistance);
	const FLinearColor Tint(Color.R * SparkleColorBoost, Color.G * SparkleColorBoost, Color.B * SparkleColorBoost, 1.f);
	for (const FName& P : SparkleColorParams)
	{
		if (!P.IsNone()) SparkleComp->SetVariableLinearColor(P, Tint);
	}
}

void UDLLootDropLookComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (SparkleComp) { SparkleComp->DestroyComponent(); SparkleComp = nullptr; }
	Super::EndPlay(Reason);
}
