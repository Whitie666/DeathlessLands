// Fix pack "mounts_pets": test commands (nothing runs unless typed or passed with -ExecCmds).
//   DL.Stable.SelfTest                 data check without visuals (-nullrhi ok): every enabled DT_Mounts row loads its mesh,
//                                      clips, extras and looks; name cleaning; prints "DL.Stable.SelfTest: RESULT: OK|FAILED (n)".
//   DL.Stable.Measure                  log per enabled mount: mesh bounds x MeshScale, current rider offset / half height and a
//                                      suggested rider offset (top of bounds), to Saved/DLStable/measure.csv.
//   DL.Stable.Grant [MountId|all] [Rarity]   test: puts mounts into the local hero's Stable bag (standalone / listen host only).
//   DL.Stable.Gallery                  every enabled mount: pet beside the hero, ridden (side + front), stable window, walking;
//                                      screenshots to Saved/Screenshots/DLStable/<Id>_<view>.png, then quits (-DLStableGalleryStay stays).
//   DL.Stable.RiderShots               8 sign variants of the straddle legs on the first enabled Saddle mount, to
//                                      Saved/Screenshots/DLStable/rider_<n>.png, with the CVar values in rider_variants.txt.
// Run: Tools/stable/Run_StableGallery.bat (1280x720, scalability 0). Needs a quiet PC (no other Unreal process on live).
#include "Stable/DLStableSettings.h"
#include "Stable/DLStableSubsystem.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalTypes.h"
#include "Characters/DLHeroCharacter.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "Animation/AnimSequenceBase.h"
#include "Containers/Ticker.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace DLStableTestsPrivate
{
	static UWorld* GameWorld(UWorld* Given)
	{
		if (Given && Given->IsGameWorld())
		{
			return Given;
		}
		if (GEngine)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.World() && Ctx.World()->IsGameWorld())
				{
					return Ctx.World();
				}
			}
		}
		return Given;
	}

	static ADLHeroCharacter* FindHero(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
		{
			if (It->IsLocallyControlled())
			{
				return *It;
			}
		}
		return nullptr;
	}

	static const UDataTable* MountTable()
	{
		const UDLTraversalSettings* S = UDLTraversalSettings::Get();
		return S ? S->MountTable.LoadSynchronous() : nullptr;
	}

	static TArray<FName> EnabledMounts()
	{
		TArray<FName> Out;
		if (const UDataTable* T = MountTable())
		{
			T->ForeachRow<FDLMountDefRow>(TEXT("DLStableTests"), [&Out](const FName& Name, const FDLMountDefRow& R) { if (R.Enabled) Out.Add(Name); });
		}
		return Out;
	}

	static bool ParseRarity(const FString& S, EDLRarity& Out)
	{
		const UEnum* E = StaticEnum<EDLRarity>();
		const int64 V = E ? E->GetValueByNameString(S) : INDEX_NONE;
		if (V == INDEX_NONE)
		{
			return false;
		}
		Out = (EDLRarity)V;
		return true;
	}

	static bool Grant(UWorld* World, FName MountId, EDLRarity Rarity, int32 Seed)
	{
		ADLHeroCharacter* Hero = FindHero(World);
		UDLInventoryComponent* Inv = Hero ? UDLInventoryComponent::FindFor(Hero->GetPlayerState()) : nullptr;
		if (!Hero || !Inv || !Hero->HasAuthority())
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Stable: no local hero with authority and inventory (run standalone -game)"));
			return false;
		}
		const FDLMountInstance M = UDLMountLibrary::MakeMount(MountId, Rarity, TArray<FName>(), Seed);
		if (!M.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Stable: unknown mount %s"), *MountId.ToString());
			return false;
		}
		return Inv->AddEntry(FDLInventoryEntry::MakeMount(M), false);
	}

	static void SetCamera(ADLHeroCharacter* Hero, bool bReset, float Yaw = 0.f, float Pitch = -8.f, float Dist = 600.f)
	{
		USpringArmComponent* Boom = Hero ? Hero->FindComponentByClass<USpringArmComponent>() : nullptr;
		if (!Boom)
		{
			return;
		}
		if (bReset)
		{
			Boom->SetUsingAbsoluteRotation(false);
			Boom->bUsePawnControlRotation = true;
			Boom->TargetArmLength = 330.f;
			return;
		}
		Boom->bUsePawnControlRotation = false;
		Boom->bEnableCameraLag = false;
		Boom->bEnableCameraRotationLag = false;
		Boom->bDoCollisionTest = false;
		Boom->SetUsingAbsoluteRotation(true);
		Boom->TargetArmLength = Dist;
		Boom->SetWorldRotation(FRotator(Pitch, Hero->GetActorRotation().Yaw + Yaw, 0.f));
	}

	static FString ShotDir() { return FPaths::ProjectSavedDir() / TEXT("Screenshots") / TEXT("DLStable"); }

	static void Shot(const FString& Name)
	{
		const FString Path = ShotDir() / (Name + TEXT(".png"));
		FScreenshotRequest::RequestScreenshot(Path, true, false);   // with UI: the stable window shots need it
		UE_LOG(LogTemp, Display, TEXT("DL.Stable: shot %s"), *Path);
	}

	static UDLStableSubsystem* Stable(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		return LP ? LP->GetSubsystem<UDLStableSubsystem>() : nullptr;
	}

	// ---------------- small step runner (one step per frame, like the bow gallery) ----------------
	struct FStep { float Delay; TFunction<void(UWorld*)> Do; };
	static TArray<FStep> Steps;
	static int32 StepIndex = 0;
	static float Wait = 0.f;
	static float WaitForHero = 0.f;
	static FTSTicker::FDelegateHandle Handle;
	static TWeakObjectPtr<UWorld> RunWorld;
	static TFunction<void()> Builder;
	static FString RunName;
	static int32 Failures = 0;

	static void Add(float Delay, TFunction<void(UWorld*)> Do) { Steps.Add({ Delay, MoveTemp(Do) }); }

	static bool TickSteps(float Dt)
	{
		UWorld* World = RunWorld.Get();
		if (!World || !Steps.IsValidIndex(StepIndex))
		{
			Steps.Reset();
			return false;
		}
		Wait -= Dt;
		if (Wait <= 0.f)
		{
			Steps[StepIndex].Do(World);
			++StepIndex;
			if (Steps.IsValidIndex(StepIndex))
			{
				Wait = Steps[StepIndex].Delay;
			}
		}
		return Steps.IsValidIndex(StepIndex);
	}

	static bool TickStart(float Dt)
	{
		UWorld* World = GameWorld(RunWorld.Get());
		RunWorld = World;
		if (FindHero(World))
		{
			Steps.Reset();
			Failures = 0;
			Builder();
			StepIndex = 0;
			Wait = 3.f;
			UE_LOG(LogTemp, Display, TEXT("%s: %d steps"), *RunName, Steps.Num());
			Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickSteps), 0.f);
			return false;
		}
		WaitForHero -= Dt;
		if (WaitForHero <= 0.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("%s: RESULT: FAILED (no local hero after 90 s)"), *RunName);
			FPlatformMisc::RequestExit(false);
			return false;
		}
		return true;
	}

	static void Start(UWorld* World, const FString& Name, TFunction<void()> InBuilder)
	{
		if (Handle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Handle);
		}
		IFileManager::Get().MakeDirectory(*ShotDir(), true);
		RunWorld = World;
		RunName = Name;
		Builder = MoveTemp(InBuilder);
		WaitForHero = 90.f;
		Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickStart), 0.f);
	}

	static void Finish(const FString& Extra = FString())
	{
		Add(1.0f, [](UWorld*)
		{
			UE_LOG(LogTemp, Display, TEXT("%s: RESULT: %s"), *RunName, Failures == 0 ? TEXT("OK") : *FString::Printf(TEXT("FAILED (%d)"), Failures));
			if (!FParse::Param(FCommandLine::Get(), TEXT("DLStableGalleryStay")))
			{
				FPlatformMisc::RequestExit(false);
			}
		});
	}

	static UDLMountComponent* Mount(UWorld* W) { return UDLMountComponent::FindFor(FindHero(W)); }

	static void EquipOnly(UWorld* W, FName Id)
	{
		if (UDLMountComponent* M = Mount(W))
		{
			M->ServerUnequipMount();
			M->ServerEquipMount(UDLMountLibrary::MakeMount(Id, EDLRarity::Legendary, TArray<FName>(), 7));
		}
		else
		{
			++Failures;
		}
	}

	static void Ride(UWorld* W, bool bOn)
	{
		UDLMountComponent* M = Mount(W);
		if (!M)
		{
			++Failures;
			return;
		}
		FText Why;
		if (bOn && !M->IsMounted())
		{
			if (!M->ServerMount(Why))
			{
				++Failures;
				UE_LOG(LogTemp, Warning, TEXT("%s: cannot mount: %s"), *RunName, *Why.ToString());
			}
		}
		else if (!bOn && M->IsMounted())
		{
			M->ServerDismount(false);
		}
	}

	static void SetCVar(const TCHAR* Name, const FString& Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(*Value, ECVF_SetByConsole);
		}
	}


// ---------------------------------------------------------------------------------------------------- SelfTest
static FAutoConsoleCommandWithWorldAndArgs GDLStableSelfTest(
	TEXT("DL.Stable.SelfTest"), TEXT("DL.Stable.SelfTest - loads every enabled mount's mesh, clips and looks; checks name cleaning. Prints RESULT."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld*)
	{
		int32 Bad = 0, Rows = 0;
		auto Fail = [&Bad](const FString& Msg) { ++Bad; UE_LOG(LogTemp, Warning, TEXT("DL.Stable.SelfTest: %s"), *Msg); };
		const UDataTable* T = MountTable();
		if (!T)
		{
			Fail(TEXT("DT_Mounts not set or not found (Project Settings > DeathlessLands Traversal > MountTable)"));
		}
		else
		{
			T->ForeachRow<FDLMountDefRow>(TEXT("DLStableSelfTest"), [&](const FName& Id, const FDLMountDefRow& R)
			{
				if (!R.Enabled)
				{
					return;
				}
				++Rows;
				const FString N = Id.ToString();
				USkeletalMesh* Mesh = R.Mesh.LoadSynchronous();
				if (!Mesh)
				{
					Fail(N + TEXT(": mesh missing ") + R.Mesh.ToString());
					return;
				}
				const TSoftObjectPtr<UAnimSequenceBase>* Clips[] = { &R.IdleAnim, &R.WalkAnim, &R.RunAnim, &R.SwimAnim, &R.JumpAnim, &R.AttackAnim };
				for (const TSoftObjectPtr<UAnimSequenceBase>* C : Clips)
				{
					if (C->IsNull())
					{
						continue;
					}
					UAnimSequenceBase* A = C->LoadSynchronous();
					if (!A)
					{
						Fail(N + TEXT(": clip missing ") + C->ToString());
					}
					else if (A->GetSkeleton() != Mesh->GetSkeleton())
					{
						Fail(N + TEXT(": clip on another skeleton ") + C->ToString());
					}
				}
				if (R.IdleAnim.IsNull() && R.AnimClass.IsNull() && R.RiderPose != EDLRiderPose::Seat)
				{
					Fail(N + TEXT(": no IdleAnim and no AnimClass (it would stand in T-pose)"));
				}
				for (const TSoftObjectPtr<UMaterialInterface>& M : R.LookMaterials)
				{
					if (!M.IsNull() && !M.LoadSynchronous())
					{
						Fail(N + TEXT(": look material missing ") + M.ToString());
					}
				}
				if (R.LookMaterials.Num() > 0 && R.LookSlots > 0 && R.LookMaterials.Num() % R.LookSlots != 0)
				{
					Fail(N + FString::Printf(TEXT(": %d look materials is not a multiple of LookSlots %d"), R.LookMaterials.Num(), R.LookSlots));
				}
				for (const TSoftObjectPtr<USkeletalMesh>& X : R.ExtraMeshes)
				{
					if (!X.IsNull() && !X.LoadSynchronous())
					{
						Fail(N + TEXT(": extra mesh missing ") + X.ToString());
					}
				}
				if (R.MeshScale <= 0.f || R.RiderMeshOffsetZ_cm <= 0.f || R.MountedHalfHeight_cm <= 0.f)
				{
					Fail(N + TEXT(": scale / offsets must be > 0"));
				}
			});
		}
		struct FCase { const TCHAR* In; const TCHAR* Out; };
		const FCase Cases[] = { { TEXT("  Old   Moss  "), TEXT("Old Moss") }, { TEXT("<b>Sir</b>"), TEXT("bSirb") }, { TEXT("Tam-o'Shanter"), TEXT("Tam-o'Shanter") } };
		for (const FCase& C : Cases)
		{
			const FString Got = DLStableNames::CleanName(C.In);
			if (Got != C.Out)
			{
				Fail(FString::Printf(TEXT("CleanName('%s') = '%s', expected '%s'"), C.In, *Got, C.Out));
			}
		}
		if (Rows == 0 && T)
		{
			Fail(TEXT("no enabled mount rows"));
		}
		UE_LOG(LogTemp, Display, TEXT("DL.Stable.SelfTest: %d enabled mounts checked"), Rows);
		UE_LOG(LogTemp, Display, TEXT("DL.Stable.SelfTest: RESULT: %s"), Bad == 0 ? TEXT("OK") : *FString::Printf(TEXT("FAILED (%d)"), Bad));
	}));

// ---------------------------------------------------------------------------------------------------- Measure
static FAutoConsoleCommandWithWorldAndArgs GDLStableMeasure(
	TEXT("DL.Stable.Measure"), TEXT("DL.Stable.Measure - mesh size of every enabled mount and suggested rider offsets, to Saved/DLStable/measure.csv."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld*)
	{
		const UDataTable* T = MountTable();
		if (!T)
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Stable.Measure: no DT_Mounts"));
			return;
		}
		TArray<FString> Lines;
		Lines.Add(TEXT("Id,MeshScale,Height_cm,Length_cm,Width_cm,RiderMeshOffsetZ_cm,SuggestedOffsetZ_cm,MountedHalfHeight_cm,SuggestedHalfHeight_cm"));
		T->ForeachRow<FDLMountDefRow>(TEXT("DLStableMeasure"), [&Lines](const FName& Id, const FDLMountDefRow& R)
		{
			if (!R.Enabled)
			{
				return;
			}
			USkeletalMesh* Mesh = R.Mesh.LoadSynchronous();
			if (!Mesh)
			{
				Lines.Add(Id.ToString() + TEXT(",missing mesh"));
				return;
			}
			const FBox Box = Mesh->GetBounds().GetBox();
			const float S = FMath::Max(0.01f, R.MeshScale);
			const FVector Size = Box.GetSize() * S;
			const float Top = Box.Max.Z * S;
			// Back height = about 82% of the top of the bounds for four-legged animals (head / ears stick up higher).
			const float Back = R.RiderPose == EDLRiderPose::Seat ? Top * 0.55f : Top * 0.82f;
			const float SuggestOffset = Back - 95.f + 8.f;       // hero mesh pivot sits 95 cm under the capsule centre in DLHeroCharacter
			const float SuggestHalf = (Back + 95.f) * 0.5f;
			const float Len = R.MeshYaw_deg == 0.f ? Size.X : Size.Y;
			const float Wid = R.MeshYaw_deg == 0.f ? Size.Y : Size.X;
			Lines.Add(FString::Printf(TEXT("%s,%.2f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f"), *Id.ToString(), S, Size.Z, Len, Wid,
				R.RiderMeshOffsetZ_cm, SuggestOffset, R.MountedHalfHeight_cm, SuggestHalf));
		});
		const FString Path = FPaths::ProjectSavedDir() / TEXT("DLStable") / TEXT("measure.csv");
		FFileHelper::SaveStringArrayToFile(Lines, *Path);
		for (const FString& L : Lines)
		{
			UE_LOG(LogTemp, Display, TEXT("DL.Stable.Measure: %s"), *L);
		}
		UE_LOG(LogTemp, Display, TEXT("DL.Stable.Measure: RESULT: OK (%d rows) %s"), Lines.Num() - 1, *Path);
	}));

// ---------------------------------------------------------------------------------------------------- Grant
static FAutoConsoleCommandWithWorldAndArgs GDLStableGrant(
	TEXT("DL.Stable.Grant"), TEXT("DL.Stable.Grant [MountId|all] [Rarity] - test: adds mounts to the local hero's Stable bag (standalone only)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		World = GameWorld(World);
		EDLRarity Rarity = EDLRarity::Rare;
		if (Args.Num() > 1 && !ParseRarity(Args[1], Rarity))
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Stable.Grant: unknown rarity %s"), *Args[1]);
			return;
		}
		TArray<FName> Ids;
		if (Args.Num() == 0 || Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase))
		{
			Ids = EnabledMounts();
		}
		else
		{
			Ids.Add(FName(*Args[0]));
		}
		int32 Added = 0;
		for (int32 i = 0; i < Ids.Num(); ++i)
		{
			Added += Grant(World, Ids[i], Rarity, 1000 + i) ? 1 : 0;
		}
		UE_LOG(LogTemp, Display, TEXT("DL.Stable.Grant: %d of %d added (bag full stops it)"), Added, Ids.Num());
	}));

// ---------------------------------------------------------------------------------------------------- Gallery
static FAutoConsoleCommandWithWorldAndArgs GDLStableGallery(
	TEXT("DL.Stable.Gallery"), TEXT("DL.Stable.Gallery - pet / ridden / window screenshots of every enabled mount to Saved/Screenshots/DLStable, then quits."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		Start(GameWorld(World), TEXT("DL.Stable.Gallery"), []()
		{
			const TArray<FName> Ids = EnabledMounts();
			if (Ids.Num() == 0)
			{
				++Failures;
			}
			// The window shot: a few mounts in the bag first.
			Add(0.2f, [Ids](UWorld* W) { for (int32 i = 0; i < FMath::Min(6, Ids.Num()); ++i) { Grant(W, Ids[i], (EDLRarity)FMath::Min(i, 5), 2000 + i); } });
			for (const FName& Id : Ids)
			{
				const FString N = Id.ToString();
				Add(0.3f, [Id](UWorld* W) { EquipOnly(W, Id); });
				Add(0.2f, [](UWorld* W) { if (UDLMountComponent* M = Mount(W)) M->ServerSummonPet(); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 135.f, -12.f, 700.f); });
				Add(2.0f, [N](UWorld*) { Shot(N + TEXT("_pet")); });
				Add(0.3f, [](UWorld* W) { Ride(W, true); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 90.f, -6.f, 650.f); });
				Add(1.5f, [N](UWorld*) { Shot(N + TEXT("_ride_side")); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 160.f, -10.f, 650.f); });
				Add(0.6f, [N](UWorld*) { Shot(N + TEXT("_ride_front")); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 90.f, -2.f, 260.f); });
				Add(0.6f, [N](UWorld*) { Shot(N + TEXT("_ride_legs")); });
				Add(0.2f, [](UWorld* W) { Ride(W, false); });
			}
			Add(0.3f, [](UWorld* W) { SetCamera(FindHero(W), true); if (UDLStableSubsystem* S = Stable(W)) S->SetStableOpen(true); });
			Add(2.5f, [](UWorld*) { Shot(TEXT("_window")); });
			Add(0.2f, [](UWorld* W) { if (UDLStableSubsystem* S = Stable(W)) S->SetStableOpen(false); });
			Add(1.0f, [](UWorld*) { Shot(TEXT("_hud_petframe")); });
			Finish();
		});
	}));

// ---------------------------------------------------------------------------------------------------- RiderShots
static FAutoConsoleCommandWithWorldAndArgs GDLStableRiderShots(
	TEXT("DL.Stable.RiderShots"), TEXT("DL.Stable.RiderShots - 8 sign variants of the saddle leg pose (dl.Stable.Rider.*) as screenshots, then quits."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		Start(GameWorld(World), TEXT("DL.Stable.RiderShots"), []()
		{
			FName Pick;
			if (const UDataTable* T = MountTable())
			{
				T->ForeachRow<FDLMountDefRow>(TEXT("DLStableRider"), [&Pick](const FName& Id, const FDLMountDefRow& R) { if (Pick.IsNone() && R.Enabled && R.RiderPose == EDLRiderPose::Saddle) Pick = Id; });
			}
			if (Pick.IsNone())
			{
				++Failures;
				Finish();
				return;
			}
			const UDLStableSettings* S = GetDefault<UDLStableSettings>();
			const FRotator Th = S->SaddleThighL, Ca = S->SaddleCalfL;
			TArray<FString> Notes;
			Add(0.3f, [Pick](UWorld* W) { EquipOnly(W, Pick); });
			Add(0.3f, [](UWorld* W) { if (UDLMountComponent* M = Mount(W)) M->ServerSummonPet(); });
			Add(0.6f, [](UWorld* W) { Ride(W, true); });
			int32 n = 0;
			for (int32 a = 0; a < 2; ++a) for (int32 b = 0; b < 2; ++b) for (int32 c = 0; c < 2; ++c)
			{
				const float P = a ? -Th.Pitch : Th.Pitch;
				const float Y = b ? -Th.Yaw : Th.Yaw;
				const float CY = c ? -Ca.Yaw : Ca.Yaw;
				const FString Thigh = FString::Printf(TEXT("%.0f %.0f %.0f"), P, Y, Th.Roll);
				const FString Calf = FString::Printf(TEXT("%.0f %.0f %.0f"), Ca.Pitch, CY, Ca.Roll);
				const FString Name = FString::Printf(TEXT("rider_%d"), n++);
				Notes.Add(FString::Printf(TEXT("%s  dl.Stable.Rider.Thigh \"%s\"  dl.Stable.Rider.Calf \"%s\""), *Name, *Thigh, *Calf));
				Add(0.2f, [Thigh, Calf](UWorld*) { SetCVar(TEXT("dl.Stable.Rider.Thigh"), Thigh); SetCVar(TEXT("dl.Stable.Rider.Calf"), Calf); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 90.f, -2.f, 300.f); });
				Add(0.6f, [Name](UWorld*) { Shot(Name + TEXT("_side")); });
				Add(0.2f, [](UWorld* W) { SetCamera(FindHero(W), false, 180.f, -4.f, 300.f); });
				Add(0.6f, [Name](UWorld*) { Shot(Name + TEXT("_front")); });
			}
			FFileHelper::SaveStringArrayToFile(Notes, *(ShotDir() / TEXT("rider_variants.txt")));
			Add(0.2f, [](UWorld*) { SetCVar(TEXT("dl.Stable.Rider.Thigh"), FString()); SetCVar(TEXT("dl.Stable.Rider.Calf"), FString()); });
			Finish();
		});
	}));
}   // namespace DLStableTestsPrivate
