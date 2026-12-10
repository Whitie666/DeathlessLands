#include "Breach/DLTownAutoSetup.h"
#include "Breach/DLTown.h"
#include "Inventory/DLVendorComponent.h"
#include "Crafting/DLCraftingStationComponent.h"   // crafting_ui: Blacksmith / Enchanter NPCs
#include "Breach/DLBreachSettings.h"
#include "WorldSpawn/DLTownNPC.h"   // g7 R5: runtime-spawned townsfolk vendors
#include "CharacterCreator/DLMirrorActor.h"
#include "CollisionQueryParams.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

namespace DLTownAutoSetupPrivate
{
	const TCHAR* TownAutoVendorPrefix = TEXT("DLVendor:");

	/** True when a townsfolk Services string ("Vendor;BuyBack") lists Vendor. */
	bool TownAutoHasVendorService(const FString& Services)
	{
		TArray<FString> Parts;
		Services.ParseIntoArray(Parts, TEXT(";"));
		for (const FString& P : Parts) { if (P.TrimStartAndEnd().Equals(TEXT("Vendor"), ESearchCase::IgnoreCase)) { return true; } }
		return false;
	}

	/**
	 * crafting_ui: crafting services in a townsfolk Services string ("Vendor;Craft;Enchant", "DefenceCraft", "Socket")
	 * or a hand-placed actor tag ("DLCraft:Blacksmith", "DLCraft:Enchanter", "DLCraft:Blacksmith|Enchanter").
	 * Craft / DefenceCraft = Blacksmith, Enchant = Enchanter. 0 = none. "Socket" (gem cutter) needs no station:
	 * gems are socketed anywhere (right-click a gem), so F at a gem cutter keeps opening the shop.
	 */
	int32 TownAutoCraftServices(const FString& Services)
	{
		int32 Out = 0;
		TArray<FString> Parts;
		Services.ParseIntoArray(Parts, TEXT(";"), true);
		for (FString P : Parts)
		{
			P.TrimStartAndEndInline();
			if (P.Equals(TEXT("Craft"), ESearchCase::IgnoreCase) || P.Equals(TEXT("DefenceCraft"), ESearchCase::IgnoreCase)
				|| P.Equals(TEXT("Blacksmith"), ESearchCase::IgnoreCase))
			{
				Out |= static_cast<int32>(EDLCraftStation::Blacksmith);
			}
			else if (P.Equals(TEXT("Enchant"), ESearchCase::IgnoreCase) || P.Equals(TEXT("Enchanter"), ESearchCase::IgnoreCase))
			{
				Out |= static_cast<int32>(EDLCraftStation::Enchanter);
			}
		}
		return Out;
	}

	/** crafting_ui: adds a replicated crafting station to a replicated NPC (server only, once). */
	void TownAutoAddStation(AActor* A, int32 Services, const ADLTown* Town)
	{
		if (!A || Services == 0 || !A->GetIsReplicated() || A->FindComponentByClass<UDLCraftingStationComponent>()) { return; }
		UDLCraftingStationComponent* C = NewObject<UDLCraftingStationComponent>(A, TEXT("DLCraftStation_Auto"));
		C->Services = Services;
		C->RegisterComponent();
		UE_LOG(LogTemp, Log, TEXT("DL Town %s: %s crafts (services %d)"), *Town->TownId.ToString(), *GetNameSafe(A), Services);
	}

	/** DT_Vendors row for a spawned NPC: by NPCId, else by town, else the Hearthmere / generic defaults. */
	FName TownAutoVendorIdFor(const ADLTownNPC* NPC, const ADLTown* Town)
	{
		const UDLBreachSettings* BS = GetDefault<UDLBreachSettings>();
		if (const FName* ById = BS->NPCVendorIds.Find(NPC->GetNPCId())) { return *ById; }
		if (const FName* ByTown = BS->TownVendorIds.Find(Town->TownId)) { return *ByTown; }
		if (Town->TownId == FName(TEXT("T_Hearthmere"))) { return FName(TEXT("V_Hearthmere_General")); }
		return BS->DefaultNPCVendorId.IsNone() ? FName(TEXT("V_Town_General")) : BS->DefaultNPCVendorId;
	}
}

namespace DLTownAutoSetupPrivate
{
	// Every town gets one mirror (hair, beard, brows and eyes of a living hero). A mirror placed in the map counts;
	// an actor tagged "DLMirror" says where one goes; otherwise it stands 4.5 m to the right of a vendor (outside the
	// vendor's 4 m reach), facing the same way. Retried on every rescan until there is a spot (townsfolk spawn after
	// the town). Mirrors up to 20 m outside the radius count, so a mirror at the edge is not placed twice.
	void TownAutoEnsureMirror(ADLTown* Town, float Radius)
	{
		UWorld* World = Town->GetWorld();
		const FVector Center = Town->GetActorLocation();
		const float R2 = FMath::Square(Radius);
		const float CountR2 = FMath::Square(Radius + 2000.f);
		for (TActorIterator<ADLMirrorActor> It(World); It; ++It)
		{
			if (FVector::DistSquared2D(It->GetActorLocation(), Center) <= CountR2) { return; }
		}
		bool bFound = false;
		FTransform Spot;
		for (TActorIterator<AActor> It(World); It && !bFound; ++It)
		{
			if (It->ActorHasTag(TEXT("DLMirror")) && FVector::DistSquared2D(It->GetActorLocation(), Center) <= R2)
			{
				Spot = FTransform(FRotator(0.f, It->GetActorRotation().Yaw, 0.f), It->GetActorLocation());
				bFound = true;
			}
		}
		for (TActorIterator<ADLTownNPC> It(World); It && !bFound; ++It)
		{
			if (FVector::DistSquared2D(It->GetActorLocation(), Center) <= R2 && It->FindComponentByClass<UDLVendorComponent>())
			{
				const FRotator Yaw(0.f, It->GetActorRotation().Yaw, 0.f);
				FVector At = It->GetActorLocation() + Yaw.RotateVector(FVector(0.f, 450.f, 0.f));
				// Stand it on the ground (static world only, not on a passing pawn).
				FHitResult Hit;
				FCollisionQueryParams Params(TEXT("DLMirrorGround"), false, *It);
				if (!World->LineTraceSingleByObjectType(Hit, At + FVector(0.f, 0.f, 300.f), At - FVector(0.f, 0.f, 1000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
				{
					continue;
				}
				Spot = FTransform(Yaw, Hit.ImpactPoint);
				bFound = true;
			}
		}
		if (!bFound) { return; }
		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (ADLMirrorActor* Mirror = World->SpawnActor<ADLMirrorActor>(ADLMirrorActor::StaticClass(), Spot, SP))
		{
			UE_LOG(LogTemp, Log, TEXT("DL Town %s: mirror placed at %s"), *Town->TownId.ToString(), *Mirror->GetActorLocation().ToCompactString());
		}
	}
}

void DLTownAutoSetup::ScanTown(ADLTown* Town)
{
	UWorld* World = Town ? Town->GetWorld() : nullptr;
	if (!World || !Town->HasAuthority()) { return; }
	const float Radius = Town->TownRadius_m * 100.f * 1.5f;   // stalls and stables sit just outside the wall too
	const float R2 = FMath::Square(Radius);
	const FVector Center = Town->GetActorLocation();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		if (!A || A == Town || A->Tags.Num() == 0 || A->IsActorBeingDestroyed()) { continue; }
		if (FVector::DistSquared2D(A->GetActorLocation(), Center) > R2) { continue; }
		// g7 R5: townsfolk spawned at runtime by DLWorldSpawnSubsystem cannot be tagged in the editor: their role is the
		// replicated Services string. Hand-tagged "DLVendor:" NPCs (below) keep their own VendorId.
		if (ADLTownNPC* NPC = Cast<ADLTownNPC>(A))
		{
			bool bTagged = false;
			for (const FName& Tag : A->Tags) { if (Tag.ToString().StartsWith(DLTownAutoSetupPrivate::TownAutoVendorPrefix)) { bTagged = true; break; } }
			if (!bTagged && !A->FindComponentByClass<UDLVendorComponent>() && A->GetIsReplicated()
				&& DLTownAutoSetupPrivate::TownAutoHasVendorService(NPC->GetServices()))
			{
				UDLVendorComponent* V = NewObject<UDLVendorComponent>(A, TEXT("DLVendor_Auto"));
				V->VendorId = DLTownAutoSetupPrivate::TownAutoVendorIdFor(NPC, Town);
				V->RegisterComponent();
				UE_LOG(LogTemp, Log, TEXT("DL Town %s: townsfolk %s sells as %s"), *Town->TownId.ToString(), *NPC->GetNPCId().ToString(), *V->VendorId.ToString());
			}
			DLTownAutoSetupPrivate::TownAutoAddStation(A, DLTownAutoSetupPrivate::TownAutoCraftServices(NPC->GetServices()), Town);   // crafting_ui
		}
		for (const FName& Tag : A->Tags)
		{
			const FString S = Tag.ToString();
			if (S.StartsWith(TEXT("SVC_")) && !A->FindComponentByClass<UDLRaidTargetComponent>())
			{
				UDLRaidTargetComponent* T = NewObject<UDLRaidTargetComponent>(A, TEXT("DLRaidTarget_Auto"));
				T->ServiceRow = Tag;
				T->TownId = Town->TownId;
				T->RegisterComponent();   // BeginPlay reads ServiceRow (HP, priority) and registers with the town
				UE_LOG(LogTemp, Log, TEXT("DL Town %s: %s is building %s"), *Town->TownId.ToString(), *GetNameSafe(A), *S);
			}
			else if (S.StartsWith(TEXT("DLCraft:")))   // crafting_ui: hand-placed crafting NPC
			{
				DLTownAutoSetupPrivate::TownAutoAddStation(A, DLTownAutoSetupPrivate::TownAutoCraftServices(S.Mid(8).Replace(TEXT("|"), TEXT(";"))), Town);
			}
			else if (S.StartsWith(DLTownAutoSetupPrivate::TownAutoVendorPrefix) && !A->FindComponentByClass<UDLVendorComponent>())
			{
				if (!A->GetIsReplicated())
				{
					UE_LOG(LogTemp, Warning, TEXT("DL Town: %s is tagged %s but does not replicate; clients could not open the shop"), *GetNameSafe(A), *S);
					continue;
				}
				UDLVendorComponent* V = NewObject<UDLVendorComponent>(A, TEXT("DLVendor_Auto"));
				V->VendorId = FName(*S.Mid(FCString::Strlen(DLTownAutoSetupPrivate::TownAutoVendorPrefix)));
				V->RegisterComponent();
				UE_LOG(LogTemp, Log, TEXT("DL Town %s: %s sells as %s"), *Town->TownId.ToString(), *GetNameSafe(A), *V->VendorId.ToString());
			}
		}
	}
	DLTownAutoSetupPrivate::TownAutoEnsureMirror(Town, Radius);
}

void DLTownAutoSetup::StartForTown(ADLTown* Town, float RescanSeconds)
{
	if (!Town || !Town->HasAuthority() || !Town->GetWorld()) { return; }
	ScanTown(Town);
	if (RescanSeconds > 0.f)
	{
		FTimerHandle Handle;   // bound to the town: stops when it goes away
		Town->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Town, [Town]() { DLTownAutoSetup::ScanTown(Town); }), RescanSeconds, true);
	}
}
