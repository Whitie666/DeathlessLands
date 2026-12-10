// Fix pack "bows_gallery": test scaffolding for screenshot checks of bows and crossbows in the hand.
// Python in UE 5.8 cannot equip a weapon or hold an attack, so these console commands do it in C++:
//   DL.Bow.Equip <Shortbow|Longbow|Crossbow|HandCrossbow|any EDLWeaponType name>   equip one, weapons stay out
//   DL.Bow.Hold <light|heavy> <1|0>                                                press / let go of left / right click
//   DL.Bow.Camera <yaw> [pitch] [dist]  |  DL.Bow.Camera reset                     look at the hero from a side
//   DL.Bow.HeldRot <bow|crossbow> <pitch> [yaw] [roll]                           try a held turn (session only)
//   DL.Bow.Wrist <bow|crossbow> <pitch> [yaw] [roll]                             turn the holding hand at the wrist (hand_pose)
//   DL.Bow.Thumb <x> <y> <z> [deg1 deg2 deg3]                                    thumb curl axis (and degrees) (hand_pose)
//   DL.Bow.Gallery                                                                 all of the above for the 4 types,
//        screenshots to Saved/DLBows/shots/<Type>_<view>.png, then quits.
// Run: UnrealEditor.exe DeathlessLands.uproject -game -windowed -ResX=1280 -ResY=720 -ExecCmds="sg.ResolutionQuality 100,scalability 0,DL.Bow.Gallery"
// (Tools/bows/Run_BowGallery.bat). Nothing here runs unless one of the commands is typed.
#include "Combat/DLRangedComponent.h"
#include "Combat/DLRangedSettings.h"
#include "Characters/DLHeroCharacter.h"
#include "Camera/CameraComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "GameFramework/Controller.h"
#include "UnrealClient.h"

// ===================== component hooks (friend of ADLHeroCharacter) =====================

void UDLRangedComponent::DebugAttackInput(bool bHeavy, bool bDown)
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || !Hero->IsLocallyControlled())
	{
		return;
	}
	if (bHeavy)
	{
		bDown ? Hero->Input_HeavyPressed() : Hero->Input_HeavyReleased();
	}
	else
	{
		bDown ? Hero->Input_LightPressed() : Hero->Input_LightReleased();
	}
}

void UDLRangedComponent::DebugKeepDrawn(bool bKeep)
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || !Hero->GetWorld())
	{
		return;
	}
	const float Now = Hero->GetWorld()->GetTimeSeconds();
	Hero->LastCombatVisualTime = bKeep ? Now + 1.0e6f : Now - 100.f;   // UpdateWeaponDrawn keeps them out while Now - Last < 5 s
	if (Hero->bWeaponsDrawn != bKeep)
	{
		Hero->bWeaponsDrawn = bKeep;
		Hero->UpdateWeaponVisuals();
	}
}

static void RestoreBoom(USpringArmComponent* Boom);   // weapon_grip, below

void UDLRangedComponent::DebugGalleryCamera(bool bReset, float YawDeg, float PitchDeg, float Distance)
{
	ADLHeroCharacter* Hero = GetHero();
	USpringArmComponent* Boom = Hero ? Hero->CameraBoom.Get() : nullptr;
	if (!Boom)
	{
		return;
	}
	if (bReset)
	{
		RestoreBoom(Boom);   // weapon_grip
		Boom->SetUsingAbsoluteRotation(false);
		Boom->bUsePawnControlRotation = true;
		Boom->TargetArmLength = 330.f;
		Boom->SocketOffset = FVector(0.f, 0.f, 20.f);
		return;
	}
	RestoreBoom(Boom);   // weapon_grip: back on the hero after a hand close-up
	// The boom stops following the control rotation, so the aim (control yaw) and the hero's facing stay as they are.
	// Absolute rotation: the view does not swing when the hero turns to the shot.
	Boom->bUsePawnControlRotation = false;
	Boom->bEnableCameraLag = false;
	Boom->bEnableCameraRotationLag = false;
	Boom->SetUsingAbsoluteRotation(true);
	Boom->TargetArmLength = Distance;
	Boom->SocketOffset = FVector(0.f, 0.f, 30.f);
	Boom->bDoCollisionTest = false;
	// The arm points from the camera to the hero: camera at YawDeg around the hero's facing means looking along Yaw + 0.
	const float FacingYaw = Hero->GetControlRotation().Yaw;
	Boom->SetWorldRotation(FRotator(PitchDeg, FacingYaw + YawDeg, 0.f));
}

void UDLRangedComponent::DebugSetHeldRotation(bool bCrossbow, const FRotator& Rotation)
{
	UDLRangedSettings* Set = GetMutableDefault<UDLRangedSettings>();
	(bCrossbow ? Set->CrossbowHeldRotation : Set->BowHeldRotation) = Rotation;
	if (ADLHeroCharacter* Hero = GetHero())
	{
		Hero->UpdateWeaponVisuals();   // places the models again; OnWeaponVisualsUpdated adds the new turn
	}
	UE_LOG(LogTemp, Display, TEXT("DL.Bow: %s held rotation = %s"), bCrossbow ? TEXT("crossbow") : TEXT("bow"), *Rotation.ToString());
}

void UDLRangedComponent::DebugSetHeldOffset(bool bCrossbow, const FVector& Offset)
{
	UDLRangedSettings* Set = GetMutableDefault<UDLRangedSettings>();
	(bCrossbow ? Set->CrossbowHeldOffset : Set->BowHeldOffset) = Offset;
	if (ADLHeroCharacter* Hero = GetHero())
	{
		Hero->UpdateWeaponVisuals();
	}
	UE_LOG(LogTemp, Display, TEXT("DL.Bow: %s held offset = %s"), bCrossbow ? TEXT("crossbow") : TEXT("bow"), *Offset.ToString());
}

void UDLRangedComponent::DebugSetWrist(bool bCrossbow, const FRotator& Rotation)
{
	UDLRangedSettings* Set = GetMutableDefault<UDLRangedSettings>();
	(bCrossbow ? Set->CrossbowWristRotation : Set->BowWristRotation) = Rotation;
	if (ADLHeroCharacter* Hero = GetHero())
	{
		Hero->UpdateWeaponVisuals();   // the held model is turned back by the new wrist turn
	}
	UE_LOG(LogTemp, Display, TEXT("DL.Bow: %s wrist rotation = %s"), bCrossbow ? TEXT("crossbow") : TEXT("bow"), *Rotation.ToString());
}

// weapon_grip: the boom is moved off the hero onto a hand bone for close-ups; DebugGalleryCamera(reset) puts it back.
static bool GBoomOnHand = false;
static FVector GBoomRelativeLocation = FVector::ZeroVector;

void UDLRangedComponent::DebugHandCamera(FName Bone, float YawDeg, float PitchDeg, float Distance)
{
	ADLHeroCharacter* Hero = GetHero();
	USpringArmComponent* Boom = Hero ? Hero->CameraBoom.Get() : nullptr;
	if (!Boom || !Hero->GetMesh())
	{
		return;
	}
	DebugGalleryCamera(false, YawDeg, PitchDeg, Distance);
	if (!GBoomOnHand)
	{
		GBoomRelativeLocation = Boom->GetRelativeLocation();
		GBoomOnHand = true;
	}
	Boom->SetUsingAbsoluteLocation(true);
	Boom->SocketOffset = FVector::ZeroVector;
	Boom->SetWorldLocation(Hero->GetMesh()->GetSocketLocation(Bone));
}

static void RestoreBoom(USpringArmComponent* Boom)
{
	if (Boom && GBoomOnHand)
	{
		Boom->SetUsingAbsoluteLocation(false);
		Boom->SetRelativeLocation(GBoomRelativeLocation);
		GBoomOnHand = false;
	}
}

// ===================== console commands =====================

namespace DLBowGallery
{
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

	static UDLRangedComponent* FindRanged(UWorld* World)
	{
		return UDLRangedComponent::Get(FindHero(World));
	}

	static bool ParseType(const FString& Name, EDLWeaponType& Out)
	{
		const UEnum* Enum = StaticEnum<EDLWeaponType>();
		const int64 Value = Enum ? Enum->GetValueByNameString(Name) : INDEX_NONE;
		if (Value == INDEX_NONE)
		{
			return false;
		}
		Out = (EDLWeaponType)Value;
		return true;
	}

	static bool Equip(UWorld* World, EDLWeaponType Type)
	{
		ADLHeroCharacter* Hero = FindHero(World);
		UDLRangedComponent* Ranged = UDLRangedComponent::Get(Hero);
		if (!Hero || !Ranged || !Hero->HasAuthority())
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Bow: no local hero with authority (run standalone -game)"));
			return false;
		}
		Hero->DebugShowWeapon(Type);
		// DebugShowWeapon turns the control rotation to face the hero; aim straight ahead again so the hero keeps
		// facing the same way while drawing (the gallery camera is moved separately).
		if (AController* C = Hero->GetController())
		{
			C->SetControlRotation(FRotator(0.f, Hero->GetActorRotation().Yaw, 0.f));
		}
		Ranged->DebugKeepDrawn(true);
		return true;
	}

	// ---------- gallery ----------
	struct FStep
	{
		float Delay;                 // seconds after the previous step
		TFunction<void(UWorld*)> Do;
	};

	static TArray<FStep> Steps;
	static int32 StepIndex = 0;
	static float Wait = 0.f;
	static FTSTicker::FDelegateHandle TickHandle;
	static TWeakObjectPtr<UWorld> GalleryWorld;

	static void Shot(UWorld* World, const FString& Name)
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("DLBows") / TEXT("shots") / (Name + TEXT(".png"));
		FScreenshotRequest::RequestScreenshot(Path, false, false);
		UE_LOG(LogTemp, Display, TEXT("DL.Bow.Gallery: shot %s"), *Path);
	}

	static void Add(float Delay, TFunction<void(UWorld*)> Do) { Steps.Add({ Delay, MoveTemp(Do) }); }

	static FRotator SavedBowRotation = FRotator::ZeroRotator;
	static FRotator SavedCrossbowRotation = FRotator::ZeroRotator;   // fix pack "crossbow_aim"
	static FVector SavedGripAxis = FVector::UpVector;                // fix pack "weapon_grip"
	static FVector SavedBowOffset = FVector::ZeroVector;
	static FVector SavedCrossbowOffset = FVector::ZeroVector;

	static void BuildSteps()
	{
		Steps.Reset();
		SavedBowRotation = UDLRangedSettings::Get()->BowHeldRotation;
		SavedCrossbowRotation = UDLRangedSettings::Get()->CrossbowHeldRotation;
		SavedGripAxis = UDLRangedSettings::Get()->GripAxis;
		SavedBowOffset = UDLRangedSettings::Get()->BowHeldOffset;
		SavedCrossbowOffset = UDLRangedSettings::Get()->CrossbowHeldOffset;
		GetMutableDefault<UDLRangedSettings>()->MaxHoldSeconds = 600.f;   // weapon_grip: the close-up tries hold the draw longer than 6 s
		struct FType { const TCHAR* Name; EDLWeaponType Type; bool bCrossbow; };
		const FType Types[] = {
			{ TEXT("Shortbow"), EDLWeaponType::Shortbow, false },
			{ TEXT("Longbow"), EDLWeaponType::Longbow, false },
			{ TEXT("Crossbow"), EDLWeaponType::Crossbow, true },
			{ TEXT("HandCrossbow"), EDLWeaponType::HandCrossbow, true },
		};
		auto Cam = [](float Yaw, float Pitch, float Dist) { return [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugGalleryCamera(false, Yaw, Pitch, Dist); }; };
		auto Snap = [](const FString& Name) { return [=](UWorld* W) { Shot(W, Name); }; };
		auto Hold = [](bool bHeavy, bool bDown) { return [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugAttackInput(bHeavy, bDown); }; };

		for (const FType& T : Types)
		{
			const FString N = T.Name;
			const EDLWeaponType Type = T.Type;
			Add(0.5f, [=](UWorld* W) { Equip(W, Type); });
			// Stowed (weapons back on the body) from behind, then in the hand.
			Add(0.2f, [](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugKeepDrawn(false); });
			Add(0.1f, Cam(20.f, -12.f, 240.f));
			Add(0.6f, Snap(N + TEXT("_stowed_back")));
			Add(0.4f, [](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugKeepDrawn(true); });
			Add(0.1f, Cam(160.f, -8.f, 260.f));
			Add(0.8f, Snap(N + TEXT("_idle_front")));
			Add(0.3f, Cam(270.f, -8.f, 240.f));
			Add(0.4f, Snap(N + TEXT("_idle_left")));
			// Bows: hold left click to full draw. Crossbows shoot at once on left click, so they aim with right click.
			const bool bHeavy = T.bCrossbow;
			Add(0.3f, Cam(0.f, -8.f, 260.f));
			Add(0.3f, Hold(bHeavy, true));
			Add(0.2f, Cam(270.f, -6.f, 240.f));
			Add(1.8f, Snap(N + TEXT("_draw_left")));
			Add(0.3f, Cam(140.f, -6.f, 260.f));
			Add(0.4f, Snap(N + TEXT("_draw_front")));
			Add(0.3f, Cam(300.f, -4.f, 200.f));
			Add(0.4f, Snap(N + TEXT("_draw_closeup")));
			// Fix pack "weapon_grip": close-ups of the hands while the draw / aim is held.
			// 1) as configured, 2) the finger curl about each local axis (GripAxis tries; pick the one that makes a fist),
			// 3) bows: turns about the stave (Yaw) on top of BowHeldRotation, 4) held offset tries (weapon into the fist).
			{
				const FName HandBone = T.bCrossbow ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
				const float HandYaw = T.bCrossbow ? 120.f : 240.f;   // front-right of the trigger hand / front-left of the bow hand
				// hand_pose: the crossbow body hid the trigger hand at 75 cm, so crossbows look from further out and above.
				const float HandPitch = T.bCrossbow ? -35.f : -5.f;
				const float HandDist = T.bCrossbow ? 140.f : 75.f;
				auto HandCam = [=](float YawOffset) { return [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugHandCamera(HandBone, HandYaw + YawOffset, HandPitch, HandDist); }; };
				auto SetAxis = [](const FVector& Axis) { return [=](UWorld*) { GetMutableDefault<UDLRangedSettings>()->GripAxis = Axis; }; };   // hand_pose: thumb keeps its own axis
				Add(0.2f, HandCam(0.f));
				Add(0.4f, Snap(N + TEXT("_hand_now")));
				Add(0.1f, HandCam(60.f));
				Add(0.4f, Snap(N + TEXT("_hand_now_b")));
				Add(0.1f, HandCam(0.f));
				struct FAxisTry { const TCHAR* Tag; FVector Axis; };
				const FAxisTry Axes[] = {
					{ TEXT("X+"), FVector(1, 0, 0) }, { TEXT("X-"), FVector(-1, 0, 0) },
					{ TEXT("Y+"), FVector(0, 1, 0) }, { TEXT("Y-"), FVector(0, -1, 0) },
					{ TEXT("Z+"), FVector(0, 0, 1) }, { TEXT("Z-"), FVector(0, 0, -1) },
				};
				for (const FAxisTry& A : Axes)
				{
					Add(0.1f, SetAxis(A.Axis));
					Add(0.4f, Snap(FString::Printf(TEXT("%s_grip_%s"), *N, A.Tag)));
				}
				Add(0.1f, SetAxis(SavedGripAxis));
				if (!T.bCrossbow)
				{
					for (const float Yaw : { 90.f, -90.f, 180.f })
					{
						const FRotator Rot = (FQuat(SavedBowRotation) * FQuat(FRotator(0.f, Yaw, 0.f))).Rotator();
						Add(0.1f, [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetHeldRotation(false, Rot); });
						Add(0.1f, HandCam(0.f));
						Add(0.4f, Snap(FString::Printf(TEXT("%s_rot_Y%+.0f"), *N, Yaw)));
						Add(0.1f, Cam(140.f, -6.f, 260.f));
						Add(0.4f, Snap(FString::Printf(TEXT("%s_rot_Y%+.0f_front"), *N, Yaw)));
					}
					Add(0.1f, [](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetHeldRotation(false, SavedBowRotation); });
				}
				struct FOffTry { const TCHAR* Tag; FVector Off; };
				const FOffTry Offs[] = {
					{ TEXT("X+8"), FVector(8, 0, 0) }, { TEXT("X-8"), FVector(-8, 0, 0) },
					{ TEXT("Y+8"), FVector(0, 8, 0) }, { TEXT("Y-8"), FVector(0, -8, 0) },
					{ TEXT("Z+8"), FVector(0, 0, 8) }, { TEXT("Z-8"), FVector(0, 0, -8) },
				};
				const bool bXb = T.bCrossbow;
				const FVector SavedOff = bXb ? SavedCrossbowOffset : SavedBowOffset;
				Add(0.1f, HandCam(0.f));
				for (const FOffTry& O : Offs)
				{
					const FVector Off = SavedOff + O.Off;
					Add(0.1f, [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetHeldOffset(bXb, Off); });
					Add(0.4f, Snap(FString::Printf(TEXT("%s_off_%s"), *N, O.Tag)));
				}
				Add(0.1f, [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetHeldOffset(bXb, SavedOff); });
				// hand_pose: wrist turn tries (the weapon keeps its angle, the hand turns around it).
				{
					const FRotator SavedWrist = bXb ? UDLRangedSettings::Get()->CrossbowWristRotation : UDLRangedSettings::Get()->BowWristRotation;
					struct FWristTry { const TCHAR* Tag; FRotator Rot; };
					const FWristTry Wrists[] = {
						{ TEXT("R+90"), FRotator(0.f, 0.f, 90.f) }, { TEXT("R-90"), FRotator(0.f, 0.f, -90.f) },
						{ TEXT("P+45"), FRotator(45.f, 0.f, 0.f) }, { TEXT("P-45"), FRotator(-45.f, 0.f, 0.f) },
						{ TEXT("Y+45"), FRotator(0.f, 45.f, 0.f) }, { TEXT("Y-45"), FRotator(0.f, -45.f, 0.f) },
					};
					for (const FWristTry& Wt : Wrists)
					{
						const FRotator Rot = (FQuat(SavedWrist) * FQuat(Wt.Rot)).Rotator();
						Add(0.1f, [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetWrist(bXb, Rot); });
						Add(0.4f, HandCam(0.f));
						Add(0.4f, Snap(FString::Printf(TEXT("%s_wrist_%s"), *N, Wt.Tag)));
					}
					Add(0.1f, [=](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugSetWrist(bXb, SavedWrist); });
				}
				Add(0.1f, Cam(250.f, -4.f, 300.f));
			}
			// Let go and catch the arrow just off the string (tip should point away from the hero).
			Add(0.2f, Cam(250.f, -4.f, 300.f));
			Add(0.3f, Hold(bHeavy, false));
			Add(0.05f, Snap(N + TEXT("_loose_left")));
			Add(0.12f, Snap(N + TEXT("_loose_left2")));
			Add(1.5f, [](UWorld* W) { if (UDLRangedComponent* R = FindRanged(W)) R->DebugGalleryCamera(true); });
		}
		Add(1.0f, [](UWorld* W) { UE_LOG(LogTemp, Display, TEXT("DL.Bow.Gallery: RESULT: OK")); });
		Add(1.0f, [](UWorld* W)
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("DLBowGalleryStay")) == false)
			{
				FPlatformMisc::RequestExit(false);
			}
		});
	}

	static bool TickGallery(float DeltaTime)
	{
		UWorld* World = GalleryWorld.Get();
		if (!World || !Steps.IsValidIndex(StepIndex))
		{
			Steps.Reset();
			return false;
		}
		Wait -= DeltaTime;
		while (Steps.IsValidIndex(StepIndex) && Wait <= 0.f)
		{
			Steps[StepIndex].Do(World);
			++StepIndex;
			if (Steps.IsValidIndex(StepIndex))
			{
				Wait += Steps[StepIndex].Delay;
				break;   // one step per frame, so camera moves land before the screenshot
			}
		}
		return Steps.IsValidIndex(StepIndex);
	}

	static float WaitForHero = 0.f;

	static bool TickStart(float DeltaTime);

	static void StartGallery(UWorld* World)
	{
		// -ExecCmds can run before the hero is spawned and possessed: wait for it (at most 90 s).
		if (TickHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		}
		GalleryWorld = World;
		WaitForHero = 90.f;
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickStart), 0.f);
	}

	static bool TickStart(float DeltaTime)
	{
		UWorld* World = GalleryWorld.Get();
		if (!World && GEngine)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.World() && Ctx.World()->IsGameWorld()) { World = Ctx.World(); GalleryWorld = World; break; }
			}
		}
		if (FindHero(World))
		{
			BuildSteps();
			StepIndex = 0;
			Wait = 3.0f;   // let the hero and the UI settle
			UE_LOG(LogTemp, Display, TEXT("DL.Bow.Gallery: %d steps"), Steps.Num());
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickGallery), 0.f);
			return false;
		}
		WaitForHero -= DeltaTime;
		if (WaitForHero <= 0.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("DL.Bow.Gallery: RESULT: FAILED (no local hero after 90 s)"));
			FPlatformMisc::RequestExit(false);
			return false;
		}
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs CmdEquip(
		TEXT("DL.Bow.Equip"), TEXT("DL.Bow.Equip <WeaponType>: equips a common weapon of that type and keeps it in the hands (test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			EDLWeaponType Type;
			if (Args.Num() < 1 || !ParseType(Args[0], Type))
			{
				UE_LOG(LogTemp, Warning, TEXT("DL.Bow.Equip: give a weapon type, e.g. Longbow"));
				return;
			}
			Equip(World, Type);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdHold(
		TEXT("DL.Bow.Hold"), TEXT("DL.Bow.Hold <light|heavy> <1|0>: presses / lets go of the left or right attack (test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const bool bHeavy = Args.Num() > 0 && Args[0].Equals(TEXT("heavy"), ESearchCase::IgnoreCase);
			const bool bDown = Args.Num() < 2 || Args[1] != TEXT("0");
			if (UDLRangedComponent* R = FindRanged(World))
			{
				R->DebugAttackInput(bHeavy, bDown);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdCamera(
		TEXT("DL.Bow.Camera"), TEXT("DL.Bow.Camera <yaw> [pitch] [dist] | reset: views the hero from a side without turning the aim (test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLRangedComponent* R = FindRanged(World);
			if (!R)
			{
				return;
			}
			if (Args.Num() == 0 || Args[0].Equals(TEXT("reset"), ESearchCase::IgnoreCase))
			{
				R->DebugGalleryCamera(true);
				return;
			}
			R->DebugGalleryCamera(false, FCString::Atof(*Args[0]), Args.Num() > 1 ? FCString::Atof(*Args[1]) : -8.f, Args.Num() > 2 ? FCString::Atof(*Args[2]) : 260.f);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdHeldRot(
		TEXT("DL.Bow.HeldRot"), TEXT("DL.Bow.HeldRot <bow|crossbow> <pitch> <yaw> <roll>: held turn for this session only (test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLRangedComponent* R = FindRanged(World);
			if (!R || Args.Num() < 2)
			{
				return;
			}
			const bool bCrossbow = Args[0].Equals(TEXT("crossbow"), ESearchCase::IgnoreCase);
			const FRotator Rot(FCString::Atof(*Args[1]), Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.f, Args.Num() > 3 ? FCString::Atof(*Args[3]) : 0.f);
			R->DebugSetHeldRotation(bCrossbow, Rot);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdGrip(
		TEXT("DL.Bow.Grip"), TEXT("DL.Bow.Grip <x> <y> <z> [deg1 deg2 deg3]: finger curl axis (and degrees) for this session (weapon_grip test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 3)
			{
				return;
			}
			UDLRangedSettings* Set = GetMutableDefault<UDLRangedSettings>();
			Set->GripAxis = FVector(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
			if (Args.Num() >= 6)
			{
				Set->GripDegrees = FVector(FCString::Atof(*Args[3]), FCString::Atof(*Args[4]), FCString::Atof(*Args[5]));
			}
			UE_LOG(LogTemp, Display, TEXT("DL.Bow: grip axis %s degrees %s"), *Set->GripAxis.ToString(), *Set->GripDegrees.ToString());
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWrist(
		TEXT("DL.Bow.Wrist"), TEXT("DL.Bow.Wrist <bow|crossbow> <pitch> <yaw> <roll>: turn the holding hand at the wrist for this session; the weapon keeps its angle (hand_pose test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLRangedComponent* R = FindRanged(World);
			if (!R || Args.Num() < 2)
			{
				return;
			}
			const bool bCrossbow = Args[0].Equals(TEXT("crossbow"), ESearchCase::IgnoreCase);
			R->DebugSetWrist(bCrossbow, FRotator(FCString::Atof(*Args[1]), Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.f, Args.Num() > 3 ? FCString::Atof(*Args[3]) : 0.f));
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdThumb(
		TEXT("DL.Bow.Thumb"), TEXT("DL.Bow.Thumb <x> <y> <z> [deg1 deg2 deg3]: thumb curl axis (and degrees) for this session (hand_pose test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 3)
			{
				return;
			}
			UDLRangedSettings* Set = GetMutableDefault<UDLRangedSettings>();
			Set->ThumbAxis = FVector(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
			if (Args.Num() >= 6)
			{
				Set->ThumbDegrees = FVector(FCString::Atof(*Args[3]), FCString::Atof(*Args[4]), FCString::Atof(*Args[5]));
			}
			UE_LOG(LogTemp, Display, TEXT("DL.Bow: thumb axis %s degrees %s"), *Set->ThumbAxis.ToString(), *Set->ThumbDegrees.ToString());
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdHeldOff(
		TEXT("DL.Bow.HeldOff"), TEXT("DL.Bow.HeldOff <bow|crossbow> <x> <y> <z>: held offset in hand bone space for this session (weapon_grip test)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLRangedComponent* R = FindRanged(World);
			if (!R || Args.Num() < 4)
			{
				return;
			}
			R->DebugSetHeldOffset(Args[0].Equals(TEXT("crossbow"), ESearchCase::IgnoreCase),
				FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), FCString::Atof(*Args[3])));
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdGallery(
		TEXT("DL.Bow.Gallery"), TEXT("DL.Bow.Gallery: screenshots of the 4 bow / crossbow types stowed, in hand, drawn and loosed, to Saved/DLBows/shots, then quits (add -DLBowGalleryStay to stay)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			StartGallery(World);
		}));
}
