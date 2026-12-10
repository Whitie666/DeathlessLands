#include "Stable/DLMountPortraitSubsystem.h"

#include "Stable/DLMountAnimInstance.h"
#include "Stable/DLStableSettings.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLPetCharacter.h"
#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalTypes.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "HAL/PlatformMisc.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "ShowFlags.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLStablePortrait, Log, All);

UDLMountPortraitSubsystem* UDLMountPortraitSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLMountPortraitSubsystem>() : nullptr;
}

bool UDLMountPortraitSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	// Game and PIE worlds that draw: never on a dedicated server, never in editor preview worlds.
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && !IsRunningDedicatedServer();
}

void UDLMountPortraitSubsystem::Deinitialize()
{
	if (Stage) Stage->Destroy();
	Stage = nullptr;
	StageMesh = nullptr;
	StageCamera = nullptr;
	StageLights.Reset();
	StageLightBase.Reset();
	Cache.Reset();
	CacheOrder.Reset();
	PendingCaptures.Reset();
	PreviewTarget = nullptr;
	Super::Deinitialize();
}

TStatId UDLMountPortraitSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLMountPortraitSubsystem, STATGROUP_Tickables); }

uint64 UDLMountPortraitSubsystem::Key(FName MountId, int32 LookSeed)
{
	return (uint64(GetTypeHash(MountId)) << 32) | uint32(LookVariant(MountId, LookSeed));
}

int32 UDLMountPortraitSubsystem::LookVariant(FName MountId, int32 LookSeed)
{
	// Portraits differ by material variant only (the random tint is too subtle for a 64 px icon): fewer captures.
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(MountId);
	const int32 Variants = Def ? Def->LookMaterials.Num() / FMath::Max(1, Def->LookSlots) : 0;
	return Variants > 0 ? FMath::Abs(LookSeed) % Variants : 0;
}

UTextureRenderTarget2D* UDLMountPortraitSubsystem::MakeTarget(int32 Size) const
{
	UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(const_cast<UDLMountPortraitSubsystem*>(this));
	RT->RenderTargetFormat = RTF_RGBA8_SRGB;
	RT->ClearColor = FLinearColor(0.012f, 0.006f, 0.02f, 1.f);   // deep plum, like the slot base
	RT->InitAutoFormat(Size, Size);
	RT->UpdateResourceImmediate(true);
	return RT;
}

bool UDLMountPortraitSubsystem::EnsureStage()
{
	if (Stage && StageMesh && StageCamera) return true;
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown) return false;
	const UDLStableSettings* S = UDLStableSettings::Get();

	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Stage = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(S->StageLocation), P);
	if (!Stage) return false;
	USceneComponent* Root = NewObject<USceneComponent>(Stage, TEXT("StageRoot"));
	Stage->SetRootComponent(Root);
	Root->RegisterComponent();
	Stage->SetActorLocation(S->StageLocation);

	StageMesh = NewObject<USkeletalMeshComponent>(Stage, TEXT("StageMesh"));
	StageMesh->SetupAttachment(Root);
	StageMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StageMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;   // never "rendered" by the main view
	StageMesh->bCastDynamicShadow = false;
	StageMesh->RegisterComponent();

	StageCamera = NewObject<USceneCaptureComponent2D>(Stage, TEXT("StageCamera"));
	StageCamera->SetupAttachment(Root);
	StageCamera->bCaptureEveryFrame = false;
	StageCamera->bCaptureOnMovement = false;
	StageCamera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	StageCamera->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	StageCamera->FOVAngle = 30.f;
	// Cheap and clean: no fog, sky, GI, motion blur or eye adaptation flicker on a lone creature.
	for (const TCHAR* Flag : { TEXT("Fog"), TEXT("VolumetricFog"), TEXT("Atmosphere"), TEXT("Cloud"), TEXT("MotionBlur"), TEXT("EyeAdaptation"),
		TEXT("LumenGlobalIllumination"), TEXT("LumenReflections"), TEXT("Bloom"), TEXT("AmbientOcclusion"), TEXT("ScreenSpaceReflections"), TEXT("TemporalAA") })
	{
		const int32 Index = FEngineShowFlags::FindIndexByName(Flag);
		if (Index != INDEX_NONE) StageCamera->ShowFlags.SetSingleFlag(Index, false);
	}
	StageCamera->ShowOnlyComponents.Add(StageMesh);
	StageCamera->RegisterComponent();

	// Key (warm, front-left), fill (cool, front-right), rim (plum, behind): reads well on the dark slot.
	struct FLightDef { FVector Offset; FLinearColor Color; float Scale; };
	const FLightDef Lights[] = {
		{ FVector(350.f, -300.f, 300.f), FLinearColor(1.f, 0.92f, 0.8f), 1.f },     // the camera sits on +X
		{ FVector(300.f, 350.f, 120.f), FLinearColor(0.7f, 0.78f, 1.f), 0.45f },
		{ FVector(-380.f, 0.f, 260.f), S->RimColor, 0.9f },
	};
	for (const FLightDef& L : Lights)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(Stage);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(L.Offset);
		Light->SetLightColor(L.Color);
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetIntensity(S->KeyLightIntensity * L.Scale);
		Light->SetAttenuationRadius(2000.f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
		StageLights.Add(Light);
		StageLightBase.Add(S->KeyLightIntensity * L.Scale);
	}
	return true;
}

void UDLMountPortraitSubsystem::ShowOnStage(FName MountId, int32 LookSeed, float Yaw)
{
	if (!EnsureStage()) return;
	if (ShownMountId != MountId || ShownLook != LookVariant(MountId, LookSeed))
	{
		ADLPetCharacter::ApplyMountLook(StageMesh, MountId, LookSeed, TEXT("DL_Tint"));
		const FDLMountDefRow* Def = UDLMountLibrary::FindMount(MountId);
		StageMesh->SetRelativeScale3D(FVector(Def && Def->MeshScale > 0.f ? Def->MeshScale : 1.f));
		if (UDLMountAnimInstance* Anim = Cast<UDLMountAnimInstance>(StageMesh->GetAnimInstance()))
		{
			Anim->ForcedSpeed = (bPreviewActive && MountId == PreviewMountId) ? Anim->ForcedSpeed : 0.f;
		}
		// the extra parts (mane, tail) must be on the show-only list too
		StageCamera->ShowOnlyComponents.Reset();
		StageCamera->ShowOnlyComponents.Add(StageMesh);
		TArray<USceneComponent*> Children;
		StageMesh->GetChildrenComponents(false, Children);
		for (USceneComponent* Child : Children)
		{
			if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Child)) StageCamera->ShowOnlyComponents.Add(Prim);
		}
		ShownMountId = MountId;
		ShownLook = LookVariant(MountId, LookSeed);
	}
	Frame(Yaw);
}

void UDLMountPortraitSubsystem::Frame(float Yaw)
{
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(ShownMountId);
	StageMesh->SetRelativeRotation(FRotator(0.f, Yaw + (Def ? Def->MeshYaw_deg : -90.f), 0.f));
	StageMesh->UpdateBounds();
	const FBoxSphereBounds B = StageMesh->CalcBounds(StageMesh->GetComponentTransform());
	const float Radius = FMath::Max(30.f, (float)B.SphereRadius);
	const float Zoom = Def && Def->PortraitZoom > 0.f ? Def->PortraitZoom : 1.f;
	// Three-quarter view from the front and a little above, the whole creature in frame.
	const float Distance = Radius / FMath::Tan(FMath::DegreesToRadians(StageCamera->FOVAngle * 0.5f)) * 0.95f / Zoom;
	const FVector Center = B.Origin;
	const FVector Dir = FRotator(-12.f, 180.f, 0.f).Vector();   // looking along +X towards the creature
	StageCamera->SetWorldLocationAndRotation(Center - Dir * Distance, Dir.Rotation());
	// Lights keep their place around the creature whatever its size (a fox and a dragon both fill the frame).
	static const FVector LightOffsets[] = { FVector(350.f, -300.f, 300.f), FVector(300.f, 350.f, 120.f), FVector(-380.f, 0.f, 260.f) };
	const float LightScale = FMath::Max(1.f, Radius / 150.f);
	for (int32 i = 0; i < StageLights.Num() && i < UE_ARRAY_COUNT(LightOffsets); ++i)
	{
		if (UPointLightComponent* Light = StageLights[i])
		{
			Light->SetWorldLocation(Center + LightOffsets[i] * LightScale);
			Light->SetAttenuationRadius(2000.f * LightScale);
			if (StageLightBase.IsValidIndex(i)) Light->SetIntensity(StageLightBase[i] * LightScale * LightScale);   // same light on the creature at any distance
		}
	}
}

void UDLMountPortraitSubsystem::Capture(UTextureRenderTarget2D* Target)
{
	if (!StageCamera || !Target) return;
	StageCamera->TextureTarget = Target;
	StageCamera->CaptureScene();
}

UTextureRenderTarget2D* UDLMountPortraitSubsystem::GetPortrait(FName MountId, int32 LookSeed)
{
	if (MountId.IsNone() || !UDLStableSettings::Get()->bLivePortraits || !UDLMountLibrary::FindMount(MountId)) return nullptr;
	const uint64 K = Key(MountId, LookSeed);
	if (TObjectPtr<UTextureRenderTarget2D>* Found = Cache.Find(K))
	{
		CacheOrder.Remove(K);
		CacheOrder.Add(K);
		return Found->Get();
	}
	const UDLStableSettings* S = UDLStableSettings::Get();
	while (CacheOrder.Num() >= FMath::Max(4, S->MaxCachedPortraits))
	{
		Cache.Remove(CacheOrder[0]);   // GC frees the render target (it is only held by this map and slot brushes)
		CacheOrder.RemoveAt(0);
	}
	UTextureRenderTarget2D* RT = MakeTarget(FMath::Clamp(S->PortraitSize, 64, 1024));
	Cache.Add(K, RT);
	CacheOrder.Add(K);
	PendingCaptures.Add({ MountId, LookSeed, RT, 2, FString() });
	return RT;
}

UTextureRenderTarget2D* UDLMountPortraitSubsystem::StartPreview(FName MountId, int32 LookSeed)
{
	if (MountId.IsNone() || !UDLMountLibrary::FindMount(MountId)) { StopPreview(); return nullptr; }
	if (!PreviewTarget) PreviewTarget = MakeTarget(FMath::Clamp(UDLStableSettings::Get()->PreviewSize, 128, 2048));
	PreviewMountId = MountId;
	PreviewLook = LookSeed;
	bPreviewActive = true;
	ShownMountId = NAME_None;   // re-apply (the cache captures may have shown another one)
	return PreviewTarget;
}

void UDLMountPortraitSubsystem::SetPreviewSpeed(float Speed)
{
	if (StageMesh)
	{
		if (UDLMountAnimInstance* Anim = Cast<UDLMountAnimInstance>(StageMesh->GetAnimInstance())) Anim->ForcedSpeed = FMath::Max(0.f, Speed);
	}
}

void UDLMountPortraitSubsystem::StopPreview()
{
	bPreviewActive = false;
	PreviewMountId = NAME_None;
	SetPreviewSpeed(0.f);
}

void UDLMountPortraitSubsystem::Tick(float DeltaTime)
{
	// One cached portrait per frame at most (each is a full scene capture of one mesh: cheap, but no bursts).
	if (PendingCaptures.Num() > 0)
	{
		FPending& P = PendingCaptures[0];
		if (!P.Target.IsValid()) { PendingCaptures.RemoveAt(0); return; }
		ShowOnStage(P.MountId, P.LookSeed, 200.f);
		if (P.FramesLeft-- <= 0)
		{
			Capture(P.Target.Get());
			if (!P.ExportPath.IsEmpty())
			{
				FImage Image;
				if (FImageUtils::GetRenderTargetImage(P.Target.Get(), Image) && FImageUtils::SaveImageByExtension(*P.ExportPath, Image))
				{
					++BakeWritten;
					UE_LOG(LogDLStablePortrait, Display, TEXT("[DLStable] icon %s"), *P.ExportPath);
				}
				else
				{
					++BakeFailed;
					UE_LOG(LogDLStablePortrait, Warning, TEXT("[DLStable] icon FAILED %s"), *P.ExportPath);
				}
				PendingCaptures.RemoveAt(0);
				if (!PendingCaptures.ContainsByPredicate([](const FPending& X) { return !X.ExportPath.IsEmpty(); }))
				{
					UE_LOG(LogDLStablePortrait, Display, TEXT("DL.Stable.BakeIcons: RESULT: %s (%d written, %d failed)"),
						BakeFailed == 0 ? TEXT("OK") : TEXT("FAILED"), BakeWritten, BakeFailed);
					BakeWritten = BakeFailed = 0;
					if (FParse::Param(FCommandLine::Get(), TEXT("DLStableQuitAfterBake")))
					{
						FPlatformMisc::RequestExit(false);
					}
				}
				return;
			}
			PendingCaptures.RemoveAt(0);
		}
		return;   // the preview waits one frame while the stage shows another mount
	}
	if (bPreviewActive && PreviewTarget)
	{
		ShowOnStage(PreviewMountId, PreviewLook, PreviewYaw);
		Capture(PreviewTarget);
	}
}

int32 UDLMountPortraitSubsystem::BakeIcons(bool bIncludeDisabled)
{
	const UDataTable* Table = UDLTraversalSettings::Get()->MountTable.LoadSynchronous();
	if (!Table) return 0;
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("DLStable/Icons");
	IFileManager::Get().MakeDirectory(*Dir, true);
	int32 Count = 0;
	for (const TPair<FName, uint8*>& Row : Table->GetRowMap())
	{
		const FDLMountDefRow* Def = reinterpret_cast<const FDLMountDefRow*>(Row.Value);
		if (!Def || (!Def->Enabled && !bIncludeDisabled) || Def->Mesh.IsNull()) continue;
		UTextureRenderTarget2D* RT = MakeTarget(256);
		Cache.Add(Key(Row.Key, 0) ^ 0xB4CEull, RT);   // keep it alive until written
		PendingCaptures.Add({ Row.Key, 0, RT, 3, Dir / FString::Printf(TEXT("T_Icon_%s.png"), *Row.Key.ToString()) });
		++Count;
	}
	return Count;
}

static FAutoConsoleCommandWithWorldAndArgs GDLStableBakeIconsCmd(
	TEXT("DL.Stable.BakeIcons"),
	TEXT("DL.Stable.BakeIcons [all] - saves a 256 px portrait of every enabled mount to Saved/DLStable/Icons (then run Tools/stable/import_mount_icons.py)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(World))
		{
			const int32 N = P->BakeIcons(Args.Num() > 0 && Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase));
			UE_LOG(LogDLStablePortrait, Display, TEXT("[DLStable] BakeIcons queued %d mounts (one per frame)."), N);
		}
	}));
