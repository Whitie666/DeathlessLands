// Rebuild M1: console commands for the gray-box arena (/Game/Maps/L_Arena).
//   DL.Arena.Weapon <Main> [Off]   equip weapon types on every hero (server). Names: Sword Axe Mace Dagger Shield
//                                  Greatsword GreatHammer Polearm BattleStaff Bow (Longbow) MagicStaff
//   DL.Arena.Dummies [Count=5] [Rank=Normal|Elite|Boss] [Level=1]   spawn enemies in a ring around the first hero
#include "GameFramework/Character.h"
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Characters/DLHeroCharacter.h"
#include "Characters/DLEnemyCharacter.h"
#include "Core/DLTypes.h"

static TAutoConsoleVariable<bool> CVarDLForceDrawn(TEXT("dl.Debug.ForceDrawn"), false, TEXT("Test aid: heroes keep their weapons drawn (for grip screenshots)."));

namespace DLArena
{
	static EDLWeaponType ParseWeapon(const FString& In)
	{
		if (In.Equals(TEXT("Bow"), ESearchCase::IgnoreCase)) { return EDLWeaponType::Longbow; }
		const UEnum* Enum = StaticEnum<EDLWeaponType>();
		const int64 V = Enum ? Enum->GetValueByNameString(In, EGetByNameFlags::None) : INDEX_NONE;
		return V == INDEX_NONE ? EDLWeaponType::None : (EDLWeaponType)V;
	}

	static UWorld* ServerWorld(UWorld* InWorld)
	{
		// Prefer a running game world with authority (PIE server, standalone game); the editor world never counts.
		for (const FWorldContext& C : GEngine->GetWorldContexts())
		{
			UWorld* W = C.World();
			if (W && W->IsGameWorld() && W->GetNetMode() != NM_Client) { return W; }
		}
		return (InWorld && InWorld->IsGameWorld() && InWorld->GetNetMode() != NM_Client) ? InWorld : nullptr;
	}

	static FAutoConsoleCommandWithWorldAndArgs WeaponCmd(TEXT("DL.Arena.Weapon"),
		TEXT("DL.Arena.Weapon <Main> [Off]: equip these weapon types on every hero (arena testing)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ServerWorld(InWorld);
			if (!World || Args.Num() < 1) { return; }
			const EDLWeaponType Main = ParseWeapon(Args[0]);
			const EDLWeaponType Off = Args.Num() > 1 ? ParseWeapon(Args[1]) : EDLWeaponType::None;
			for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
			{
				It->DebugEquipWeapons(Main, Off);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs ArmorCmd(TEXT("DL.Arena.Armor"),
		TEXT("DL.Arena.Armor [Seed=0] [Rarity=Rare|Common|Magic|Epic|Legendary|Clear]: roll and equip all 7 armour slots on every hero."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ServerWorld(InWorld);
			if (!World) { return; }
			const int32 Seed = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			EDLRarity Rarity = EDLRarity::Rare;
			bool bClear = false;
			if (Args.Num() > 1)
			{
				const FString& R = Args[1];
				if (R.Equals(TEXT("Clear"), ESearchCase::IgnoreCase)) { bClear = true; }
				else if (R.Equals(TEXT("Common"), ESearchCase::IgnoreCase)) { Rarity = EDLRarity::Common; }
				else if (R.Equals(TEXT("Magic"), ESearchCase::IgnoreCase)) { Rarity = EDLRarity::Magic; }
				else if (R.Equals(TEXT("Epic"), ESearchCase::IgnoreCase)) { Rarity = EDLRarity::Epic; }
				else if (R.Equals(TEXT("Legendary"), ESearchCase::IgnoreCase)) { Rarity = EDLRarity::Legendary; }
			}
			for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
			{
				It->DebugEquipArmor(Seed, Rarity, bClear);
			}
		}));

	// rebuild armour (10 Dec): try a library pack's skinned piece on the hero (leader pose), to check skeleton fit.
	static FAutoConsoleCommandWithWorldAndArgs TryShellCmd(TEXT("DL.Arena.TryShell"),
		TEXT("DL.Arena.TryShell <SkeletalMeshPath>|Clear: wear a skinned mesh on every hero via leader pose; logs bones it lacks."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			if (Args.Num() < 1 || !InWorld) { return; }
			for (TActorIterator<ACharacter> It(InWorld); It; ++It)
			{
				USkeletalMeshComponent* Body = It->GetMesh();
				if (!Body || !It->IsA(ADLHeroCharacter::StaticClass())) { continue; }
				TArray<USceneComponent*> Kids;
				Body->GetChildrenComponents(false, Kids);
				for (USceneComponent* K : Kids)
				{
					if (K && K->GetName().StartsWith(TEXT("DLTryShell"))) { K->DestroyComponent(); }
				}
				if (Args[0].Equals(TEXT("Clear"), ESearchCase::IgnoreCase)) { continue; }
				for (const FString& Path : Args)
				{
				USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
				if (!Mesh) { UE_LOG(LogTemp, Warning, TEXT("DLTEST TryShell: cannot load %s"), *Path); continue; }
				USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(*It, MakeUniqueObjectName(*It, USkeletalMeshComponent::StaticClass(), TEXT("DLTryShell")));
				C->SetupAttachment(Body);
				C->RegisterComponent();
				C->SetSkeletalMeshAsset(Mesh);
				C->SetLeaderPoseComponent(Body);
				C->bUseBoundsFromLeaderPoseComponent = true;
				int32 Missing = 0;
				const FReferenceSkeleton& R = Mesh->GetRefSkeleton();
				for (int32 i = 0; i < R.GetNum(); ++i)
				{
					if (Body->GetBoneIndex(R.GetBoneName(i)) == INDEX_NONE) { ++Missing; }
				}
				UE_LOG(LogTemp, Log, TEXT("DLTEST TryShell %s bones=%d missingOnBody=%d"), *Mesh->GetName(), R.GetNum(), Missing);
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs DummiesCmd(TEXT("DL.Arena.Dummies"),
		TEXT("DL.Arena.Dummies [Count=5] [Rank=Normal] [Level=1]: spawn enemies in a ring 8 m around the first hero."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ServerWorld(InWorld);
			if (!World) { return; }
			const int32 Count = Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 30) : 5;
			EDLEnemyRank Rank = EDLEnemyRank::Normal;
			if (Args.Num() > 1)
			{
				if (Args[1].Equals(TEXT("Elite"), ESearchCase::IgnoreCase)) { Rank = EDLEnemyRank::Elite; }
				else if (Args[1].Equals(TEXT("Boss"), ESearchCase::IgnoreCase)) { Rank = EDLEnemyRank::Boss; }
			}
			const int32 Level = Args.Num() > 2 ? FMath::Max(1, FCString::Atoi(*Args[2])) : 1;
			TActorIterator<ADLHeroCharacter> It(World);
			if (!It) { return; }
			const FVector Center = It->GetActorLocation();
			for (int32 i = 0; i < Count; ++i)
			{
				const float Angle = 2.f * PI * i / Count;
				const FVector At = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 800.f + FVector(0.f, 0.f, 50.f);
				const FTransform T(((Center - At).GetSafeNormal2D()).Rotation(), At);
				if (ADLEnemyCharacter* E = World->SpawnActorDeferred<ADLEnemyCharacter>(ADLEnemyCharacter::StaticClass(), T, nullptr, nullptr,
					ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
				{
					E->InitEnemy(Rank, Level);
					E->FinishSpawning(T);
				}
			}
		}));
}

// ---------------------------------------------------------------------------------------------------------------------
// Combat test hooks (10 Dec, "test everything"). Every result line starts with "DLTEST" so a driver can grep the log.
//   DL.Arena.Freeze [0|1]               freeze (1, default) or unfreeze every enemy (AI and animation stop)
//   DL.Arena.Heal                       every hero back to full health
//   DL.Arena.TestHit <Hero> <Amount>    nearest enemy steps in front of hero N and hits it once for Amount
//   DL.Arena.Place <Hero> <Meters>      move the nearest enemy Meters in front of hero N, facing it
//   DL.Arena.Press <Light|Heavy> <Down|Up> [PieInstance]   local player of that instance: press/release the mouse action like the real binding
//   DL.Arena.Report                     log every hero (weapons, health, blocking, aim zoom) and the nearest enemy health
// ---------------------------------------------------------------------------------------------------------------------
#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraComponent.h"

namespace DLArenaTest
{
	static TArray<ADLHeroCharacter*> Heroes(UWorld* World)
	{
		TArray<ADLHeroCharacter*> Out;
		for (TActorIterator<ADLHeroCharacter> It(World); It; ++It) { Out.Add(*It); }
		Out.Sort([](const ADLHeroCharacter& A, const ADLHeroCharacter& B) { return A.GetName() < B.GetName(); });
		return Out;
	}

	// The game world of PIE instance N (0 = listen server, 1+ = clients); a packaged game uses its only game world.
	static UWorld* PieWorld(int32 Instance)
	{
		UWorld* Any = nullptr;
		for (const FWorldContext& C : GEngine->GetWorldContexts())
		{
			UWorld* W = C.World();
			if (!W || !W->IsGameWorld()) { continue; }
			if (C.WorldType == EWorldType::PIE && C.PIEInstance == Instance) { return W; }
			if (C.WorldType == EWorldType::Game) { Any = W; }
		}
		return Any;
	}

	static ADLEnemyCharacter* Nearest(UWorld* World, const FVector& At)
	{
		ADLEnemyCharacter* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (TActorIterator<ADLEnemyCharacter> It(World); It; ++It)
		{
			if (It->IsDead()) { continue; }
			const float D = FVector::DistSquared(It->GetActorLocation(), At);
			if (D < BestD) { BestD = D; Best = *It; }
		}
		return Best;
	}

	static void PlaceInFront(ADLHeroCharacter* Hero, ADLEnemyCharacter* E, float Cm)
	{
		const FVector Fwd = Hero->GetActorForwardVector().GetSafeNormal2D();
		const FVector At = Hero->GetActorLocation() + Fwd * Cm;
		E->SetActorLocationAndRotation(At, (-Fwd).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
	}

	static FAutoConsoleCommandWithWorldAndArgs FreezeCmd(TEXT("DL.Arena.Freeze"), TEXT("DL.Arena.Freeze [0|1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			if (!World) { return; }
			const bool bFreeze = Args.Num() == 0 || FCString::Atoi(*Args[0]) != 0;
			int32 N = 0;
			for (TActorIterator<ADLEnemyCharacter> It(World); It; ++It)
			{
				It->CustomTimeDilation = bFreeze ? 0.f : 1.f;
				if (AController* C = It->GetController()) { C->SetActorTickEnabled(!bFreeze); }
				++N;
			}
			UE_LOG(LogTemp, Log, TEXT("DLTEST Freeze=%d enemies=%d"), bFreeze ? 1 : 0, N);
		}));

	static FAutoConsoleCommandWithWorld HealCmd(TEXT("DL.Arena.Heal"), TEXT("DL.Arena.Heal"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			if (!World) { return; }
			for (ADLHeroCharacter* H : Heroes(World))
			{
				if (UAbilitySystemComponent* ASC = H->GetAbilitySystemComponent())
				{
					ASC->SetNumericAttributeBase(UDLAttributeSet::GetHealthAttribute(), H->GetMaxHealth());
				}
				UE_LOG(LogTemp, Log, TEXT("DLTEST Heal %s health=%.0f/%.0f"), *H->GetName(), H->GetHealth(), H->GetMaxHealth());
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs PlaceCmd(TEXT("DL.Arena.Place"), TEXT("DL.Arena.Place <Hero> <Meters>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			TArray<ADLHeroCharacter*> Hs = World ? Heroes(World) : TArray<ADLHeroCharacter*>();
			const int32 I = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Hs.IsValidIndex(I)) { return; }
			ADLEnemyCharacter* E = Nearest(World, Hs[I]->GetActorLocation());
			if (!E) { UE_LOG(LogTemp, Warning, TEXT("DLTEST Place: no enemy")); return; }
			PlaceInFront(Hs[I], E, (Args.Num() > 1 ? FCString::Atof(*Args[1]) : 3.f) * 100.f);
			UE_LOG(LogTemp, Log, TEXT("DLTEST Place %s in front of %s"), *E->GetName(), *Hs[I]->GetName());
		}));

	static FAutoConsoleCommandWithWorldAndArgs TestHitCmd(TEXT("DL.Arena.TestHit"), TEXT("DL.Arena.TestHit <Hero> <Amount>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			TArray<ADLHeroCharacter*> Hs = World ? Heroes(World) : TArray<ADLHeroCharacter*>();
			const int32 I = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			const float Amount = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 30.f;
			if (!Hs.IsValidIndex(I)) { return; }
			ADLHeroCharacter* H = Hs[I];
			ADLEnemyCharacter* E = Nearest(World, H->GetActorLocation());
			if (!E) { UE_LOG(LogTemp, Warning, TEXT("DLTEST TestHit: no enemy")); return; }
			PlaceInFront(H, E, 150.f);
			const float Before = H->GetHealth();
			const float SinceBlock = World->GetTimeSeconds() - H->BlockStartTime;
			E->DealDamageTo(H, Amount, false);
			UE_LOG(LogTemp, Log, TEXT("DLTEST TestHit hero=%d blocking=%d sinceBlock=%.2f amount=%.0f before=%.1f after=%.1f lost=%.1f"),
				I, H->IsBlocking() ? 1 : 0, SinceBlock, Amount, Before, H->GetHealth(), Before - H->GetHealth());
		}));

	static FAutoConsoleCommandWithWorldAndArgs PressCmd(TEXT("DL.Arena.Press"), TEXT("DL.Arena.Press <Light|Heavy> <Down|Up>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			// Presses for the local player of PIE instance N (third argument, default 0), like a real key press.
			if (Args.Num() < 2) { return; }
			World = PieWorld(Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 0);
			if (!World) { UE_LOG(LogTemp, Warning, TEXT("DLTEST Press: no game world")); return; }
			APlayerController* PC = World->GetFirstPlayerController();
			ADLHeroCharacter* H = PC ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr;
			if (!H) { UE_LOG(LogTemp, Warning, TEXT("DLTEST Press: no local hero")); return; }
			const bool bHeavy = Args[0].Equals(TEXT("Heavy"), ESearchCase::IgnoreCase);
			const bool bDown = Args[1].Equals(TEXT("Down"), ESearchCase::IgnoreCase);
			H->DebugPress(bHeavy, bDown);
			UE_LOG(LogTemp, Log, TEXT("DLTEST Press %s %s by %s netmode=%d"), bHeavy ? TEXT("Heavy") : TEXT("Light"), bDown ? TEXT("Down") : TEXT("Up"), *H->GetName(), (int32)World->GetNetMode());
		}));

	static FAutoConsoleCommandWithWorld ReportCmd(TEXT("DL.Arena.Report"), TEXT("DL.Arena.Report"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld*)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
			UWorld* World = Ctx.World();
			if (!World || !World->IsGameWorld()) { continue; }
			const UEnum* WEnum = StaticEnum<EDLWeaponType>();
			for (ADLHeroCharacter* H : Heroes(World))
			{
				const UCameraComponent* Cam = H->FindComponentByClass<UCameraComponent>();
				ADLEnemyCharacter* E = Nearest(World, H->GetActorLocation());
				UE_LOG(LogTemp, Log, TEXT("DLTEST Report netmode=%d %s local=%d main=%s off=%s health=%.1f/%.0f blocking=%d aim=%.2f fov=%.1f nearestEnemy=%s enemyHealth=%.1f/%.0f dist=%.0f"),
					(int32)World->GetNetMode(), *H->GetName(), H->IsLocallyControlled() ? 1 : 0,
					*WEnum->GetNameStringByValue((int64)H->GetSlotWeaponType(EDLEquipSlot::MainHand)),
					*WEnum->GetNameStringByValue((int64)H->GetSlotWeaponType(EDLEquipSlot::OffHand)),
					H->GetHealth(), H->GetMaxHealth(), H->IsBlocking() ? 1 : 0, H->GetAimBlend(), Cam ? Cam->FieldOfView : -1.f,
					E ? *E->GetName() : TEXT("none"), E ? E->GetHealth() : 0.f, E ? E->GetMaxHealth() : 0.f,
					E ? FVector::Dist(E->GetActorLocation(), H->GetActorLocation()) : 0.f);
			}
			}
		}));
}

// DL.Arena.Seq "<cmd>; <cmd>; wait 0.2; <cmd>"   run console commands one per tick, "wait N" pauses N seconds.
// Lets a test put two actions a few frames apart (a parry, a staff charge held for an exact time).
namespace DLArenaSeq
{
	static void RunNext(TWeakObjectPtr<UWorld> WeakWorld, TArray<FString> Steps)
	{
		UWorld* World = WeakWorld.Get();
		if (!World || Steps.Num() == 0) { return; }
		const FString Step = Steps[0].TrimStartAndEnd();
		Steps.RemoveAt(0);
		float Delay = 0.f;
		if (Step.StartsWith(TEXT("wait ")))
		{
			Delay = FMath::Max(0.f, FCString::Atof(*Step.Mid(5)));
		}
		else if (!Step.IsEmpty())
		{
			UE_LOG(LogTemp, Log, TEXT("DLTEST Seq t=%.3f %s"), World->GetTimeSeconds(), *Step);
			GEngine->Exec(World, *Step);
		}
		if (Steps.Num() == 0) { return; }
		FTimerDelegate Next = FTimerDelegate::CreateLambda([WeakWorld, Steps]() { RunNext(WeakWorld, Steps); });
		if (Delay > 0.f) { FTimerHandle H; World->GetTimerManager().SetTimer(H, Next, Delay, false); }
		else { World->GetTimerManager().SetTimerForNextTick(Next); }
	}

	static FAutoConsoleCommandWithWorldAndArgs SeqCmd(TEXT("DL.Arena.Seq"), TEXT("DL.Arena.Seq \"cmd; cmd; wait 0.2; cmd\""),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			UWorld* World = DLArenaTest::PieWorld(0);
			if (!World) { return; }
			TArray<FString> Steps;
			FString::Join(Args, TEXT(" ")).TrimQuotes().ParseIntoArray(Steps, TEXT(";"), true);
			RunNext(World, Steps);
		}));
}

// ---- DL.Arena.GripShots <Type> [Off] : render every DT_WeaponModels row of a type in the first hero's hand ----
// Writes Saved/GripShots/<Type>/<Row>_side.png and _front.png (512 px) plus index.csv, one row per few frames.
// Set dl.Debug.ForceDrawn 1 and DL.Arena.Weapon <Type> first so the hand pose is the drawn one.
#include "Loot/DLWeaponModels.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/PointLightComponent.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Containers/Ticker.h"
#include "Serialization/MemoryWriter.h"

namespace DLGripShots
{
	struct FJob
	{
		TWeakObjectPtr<ADLHeroCharacter> Hero;
		TWeakObjectPtr<USceneCaptureComponent2D> Cap;
		TStrongObjectPtr<UTextureRenderTarget2D> RT;
		TArray<FName> Rows;
		FString Dir;
		FString Csv;
		bool bOff = false;
		int32 Index = 0;
		int32 Wait = 0;
	};

	static bool Shoot(FJob& J, const FString& File, const FVector& From, const FVector& At)
	{
		USceneCaptureComponent2D* Cap = J.Cap.Get();
		if (!Cap) { return false; }
		Cap->SetWorldLocationAndRotation(From, (At - From).Rotation());
		Cap->CaptureScene();
		TArray<uint8> Png;
		FMemoryWriter Writer(Png);
		if (!FImageUtils::ExportRenderTarget2DAsPNG(J.RT.Get(), Writer)) { return false; }
		return FFileHelper::SaveArrayToFile(Png, *File);
	}

	static bool Tick(TSharedRef<FJob> J)
	{
		ADLHeroCharacter* H = J->Hero.Get();
		if (!H || !J->Cap.IsValid())
		{
			DLWeaponModels::SetDebugRow(NAME_None);
			return false;
		}
		if (J->Wait > 0) { --J->Wait; return true; }
		// Shoot the row applied a few frames ago, then apply the next.
		if (J->Index > 0)
		{
			const FName Row = J->Rows[J->Index - 1];
			UStaticMeshComponent* W = H->DebugHandMesh(J->bOff);
			const FName Bone = J->bOff ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
			const FVector Hand = H->GetMesh()->GetSocketLocation(Bone);
			const FBoxSphereBounds B = W ? W->Bounds : FBoxSphereBounds(Hand, FVector(30.f), 30.f);
			const FVector Focus = FMath::Lerp(Hand, B.Origin, 0.5f);
			const float Dist = FMath::Clamp(B.SphereRadius * 2.4f, 70.f, 260.f);
			const FVector Fwd = H->GetActorForwardVector();
			const FVector Right = H->GetActorRightVector() * (J->bOff ? -1.f : 1.f);
			const FString Base = J->Dir / Row.ToString();
			const bool bOk = Shoot(*J, Base + TEXT("_side.png"), Focus + Right * Dist + Fwd * (Dist * 0.25f) + FVector(0, 0, 15), Focus)
				&& Shoot(*J, Base + TEXT("_front.png"), Focus + (Fwd * 0.75f + Right * 0.75f).GetSafeNormal() * Dist + FVector(0, 0, 25), Focus)
				&& Shoot(*J, Base + TEXT("_back.png"), Focus + (-Fwd * 0.75f + Right * 0.75f).GetSafeNormal() * Dist + FVector(0, 0, 25), Focus);
			J->Csv += FString::Printf(TEXT("%s,%s,%d\n"), *Row.ToString(), W && W->GetStaticMesh() ? *W->GetStaticMesh()->GetPathName() : TEXT("none"), bOk ? 1 : 0);
		}
		if (J->Index >= J->Rows.Num())
		{
			FFileHelper::SaveStringToFile(J->Csv, *(J->Dir / TEXT("index.csv")));
			DLWeaponModels::SetDebugRow(NAME_None);
			H->DebugRefreshWeaponVisuals();
			UE_LOG(LogTemp, Log, TEXT("DLTEST GripShots done %d rows -> %s"), J->Rows.Num(), *J->Dir);
			if (J->Cap.IsValid()) { J->Cap->DestroyComponent(); }
			return false;
		}
		DLWeaponModels::SetDebugRow(J->Rows[J->Index]);
		H->DebugRefreshWeaponVisuals();
		++J->Index;
		J->Wait = 4;
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("DL.Arena.GripShots"),
		TEXT("DL.Arena.GripShots <Type> [Off]: screenshot every model row of a weapon type in the first hero's hand."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			const EDLWeaponType Type = Args.Num() > 0 ? DLArena::ParseWeapon(Args[0]) : EDLWeaponType::None;
			ADLHeroCharacter* Hero = nullptr;
			if (World) { for (TActorIterator<ADLHeroCharacter> It(World); It; ++It) { Hero = *It; break; } }
			if (!Hero || Type == EDLWeaponType::None)
			{
				UE_LOG(LogTemp, Warning, TEXT("DLTEST GripShots: need a game world with a hero and a weapon type"));
				return;
			}
			TSharedRef<FJob> J = MakeShared<FJob>();
			J->Hero = Hero;
			J->bOff = Args.Num() > 1 && Args[1].Equals(TEXT("Off"), ESearchCase::IgnoreCase);
			J->Rows = DLWeaponModels::RowNamesFor(Type);
			J->Dir = FPaths::ProjectSavedDir() / TEXT("GripShots") / Args[0];
			J->Csv = TEXT("row,mesh,ok\n");
			UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>();
			RT->RenderTargetFormat = RTF_RGBA8;
			RT->InitAutoFormat(512, 512);
			J->RT.Reset(RT);
			USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(Hero);
			Cap->TextureTarget = RT;
			Cap->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
			Cap->bCaptureEveryFrame = false;
			Cap->bCaptureOnMovement = false;
			Cap->FOVAngle = 45.f;
			Cap->RegisterComponent();
			J->Cap = Cap;
			UE_LOG(LogTemp, Log, TEXT("DLTEST GripShots start %s rows=%d"), *Args[0], J->Rows.Num());
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([J](float) { return Tick(J); }));
		}));
}

// rebuild armour checks: DL.Arena.GearShots [Seeds=4] dresses the first hero in each armour class (seed 0..N-1 picks
// Cloth/Leather/Mail/Plate) and writes body front/side/back, head front/side and feet shots to Saved/GearShots.
namespace DLGearShots
{
	struct FJob
	{
		TWeakObjectPtr<ADLHeroCharacter> Hero;
		TWeakObjectPtr<USceneCaptureComponent2D> Cap;
		TWeakObjectPtr<UPointLightComponent> Light;
		TStrongObjectPtr<UTextureRenderTarget2D> RT;
		FString Dir;
		int32 Count = 4;
		int32 Index = 0;
		int32 Wait = 0;
	};

	static bool Shoot(FJob& J, const FString& File, const FVector& From, const FVector& At, float Fov)
	{
		USceneCaptureComponent2D* Cap = J.Cap.Get();
		if (!Cap) { return false; }
		Cap->FOVAngle = Fov;
		Cap->SetWorldLocationAndRotation(From, (At - From).Rotation());
		if (UPointLightComponent* L = J.Light.Get()) { L->SetWorldLocation(From + FVector(0, 0, 40)); }
		Cap->CaptureScene();
		TArray<uint8> Png;
		FMemoryWriter Writer(Png);
		if (!FImageUtils::ExportRenderTarget2DAsPNG(J.RT.Get(), Writer)) { return false; }
		return FFileHelper::SaveArrayToFile(Png, *File);
	}

	static bool Tick(TSharedRef<FJob> J)
	{
		ADLHeroCharacter* H = J->Hero.Get();
		if (!H || !J->Cap.IsValid()) { return false; }
		if (J->Wait > 0) { --J->Wait; return true; }
		if (J->Index > 0)
		{
			USkeletalMeshComponent* Body = H->GetMesh();
			const FVector Fwd = H->GetActorForwardVector();
			const FVector Right = H->GetActorRightVector();
			const FVector Pelvis = Body->GetSocketLocation(TEXT("pelvis"));
			const FVector Chest = Pelvis + FVector(0, 0, 10);
			const FVector Head = Body->GetSocketLocation(TEXT("head")) + FVector(0, 0, 6);
			const FVector Feet = (Body->GetSocketLocation(TEXT("foot_l")) + Body->GetSocketLocation(TEXT("foot_r"))) * 0.5f;
			const FString B = J->Dir / FString::Printf(TEXT("seed%d"), J->Index - 1);
			Shoot(*J, B + TEXT("_a_front.png"), Chest + Fwd * 260.f + FVector(0, 0, 10), Chest, 45.f);
			Shoot(*J, B + TEXT("_b_side.png"), Chest + Right * 260.f + FVector(0, 0, 10), Chest, 45.f);
			Shoot(*J, B + TEXT("_c_back.png"), Chest - Fwd * 260.f + FVector(0, 0, 10), Chest, 45.f);
			Shoot(*J, B + TEXT("_d_head.png"), Head + Fwd * 70.f + Right * 20.f, Head, 40.f);
			Shoot(*J, B + TEXT("_e_headside.png"), Head + Right * 70.f, Head, 40.f);
			Shoot(*J, B + TEXT("_f_feet.png"), Feet + Fwd * 70.f + Right * 40.f + FVector(0, 0, 30), Feet + FVector(0, 0, 10), 45.f);
		}
		if (J->Index >= J->Count)
		{
			UE_LOG(LogTemp, Log, TEXT("DLTEST GearShots done %d -> %s"), J->Count, *J->Dir);
			if (J->Cap.IsValid()) { J->Cap->DestroyComponent(); }
			if (J->Light.IsValid()) { J->Light->DestroyComponent(); }
			return false;
		}
		H->DebugEquipArmor(J->Index, EDLRarity::Rare, false);
		++J->Index;
		J->Wait = 30;
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("DL.Arena.GearShots"),
		TEXT("DL.Arena.GearShots [Count=4]: dress the first hero in each armour class and screenshot body, head and feet."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = DLArena::ServerWorld(InWorld);
			ADLHeroCharacter* Hero = nullptr;
			if (World) { for (TActorIterator<ADLHeroCharacter> It(World); It; ++It) { Hero = *It; break; } }
			if (!Hero) { return; }
			if (IConsoleVariable* Sync = IConsoleManager::Get().FindConsoleVariable(TEXT("dl.Gear.SyncLoad"))) { Sync->Set(1); }
			TSharedRef<FJob> J = MakeShared<FJob>();
			J->Hero = Hero;
			J->Count = Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 32) : 4;
			J->Dir = FPaths::ProjectSavedDir() / TEXT("GearShots");
			UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>();
			RT->RenderTargetFormat = RTF_RGBA8;
			RT->InitAutoFormat(512, 512);
			J->RT.Reset(RT);
			USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(Hero);
			Cap->TextureTarget = RT;
			Cap->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
			Cap->bCaptureEveryFrame = false;
			Cap->bCaptureOnMovement = false;
			Cap->RegisterComponent();
			J->Cap = Cap;
			// A fill light at the camera: the arena sun is low and the body was mostly in its own shadow.
			UPointLightComponent* Light = NewObject<UPointLightComponent>(Hero);
			Light->SetIntensityUnits(ELightUnits::Candelas);
			Light->SetIntensity(60.f);
			Light->SetAttenuationRadius(1200.f);
			Light->SetCastShadows(false);
			Light->RegisterComponent();
			J->Light = Light;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([J](float) { return Tick(J); }));
		}));
}
