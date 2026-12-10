#include "Animation/DLHeroAnimSettings.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimInstance.h"
#include "Characters/DLHeroCharacter.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/DataTable.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLHeroAnims, Log, All);

UDLHeroAnimSettings::UDLHeroAnimSettings()
{
	// Defaults written by fix pack "anims" (make_manifest.py). Mixamo clips first, owned clips as fallback,
	// the old prototype clips last.
	SwimSurfaceIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Treading_Water.Treading_Water")));
	SwimSurfaceIdle.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_FlyingUp.AS_FlyingUp")));
	SwimSurfaceMove.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Swimming_To_Edge.Swimming_To_Edge")));
	SwimSurfaceMove.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Swimming.Swimming")));
	SwimSurfaceMove.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_GoForward.AS_GoForward")));
	SwimUnderIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Treading_Water.Treading_Water")));
	SwimUnderIdle.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_FlyingUp.AS_FlyingUp")));
	SwimUnderMove.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Swimming.Swimming")));
	SwimUnderMove.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_GoForward.AS_GoForward")));
	Glide.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Hanging_Idle.Hanging_Idle")));
	Glide.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/RMB_Hover_Loop.RMB_Hover_Loop")));
	Glide.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/TravelMode_Hover_Fwd.TravelMode_Hover_Fwd")));
	GlideDive.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/RMB_Dive.RMB_Dive")));
	GlideDive.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/E_Ability_Tucked_Pose.E_Ability_Tucked_Pose")));
	FallHigh.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Falling.Falling")));
	FallHigh.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/Travel_Mode_Jump_Fall_Loop.Travel_Mode_Jump_Fall_Loop")));
	FallHigh.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Jump_Fall_Loop.Jump_Fall_Loop")));
	Climb.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Climbing_Up_Wall.Climbing_Up_Wall")));
	Climb.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Animations/AS_FlyingUp.AS_FlyingUp")));
	Slide.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Running_Slide.Running_Slide")));
	Slide.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Fall_Loop.MM_Fall_Loop")));
	LandSoft.Add(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Land.MM_Land")));
	LandMedium.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Falling_To_Roll.Falling_To_Roll")));
	LandMedium.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/Jump_Land.Jump_Land")));
	LandMedium.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Jump_Landing.Jump_Landing")));
	LandHard.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Hard_Landing.Hard_Landing")));
	LandHard.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Q_Ability_Land.Q_Ability_Land")));
	// crouch_climb (8 Dec): free Mixamo clips, retargeted by Tools/anims (manifest names Crouch_*, Climb_PullUp).
	CrouchIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Idle.Crouch_Idle")));
	CrouchWalk.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Walk.Crouch_Walk")));
	CrouchIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Idle_Alt.Crouch_Idle_Alt")));      // Action Adventure Pack idle (4), a crouched idle
	CrouchIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Idle_Axe.Crouch_Idle_Axe")));        // Pro Melee Axe Pack crouch idle
	CrouchEnter.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Enter.Crouch_Enter")));
	CrouchEnter.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Enter_2H.Crouch_Enter_2H")));        // Whitie's "Great Sword Crouching2" (stand -> crouch)
	CrouchExit.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Exit.Crouch_Exit")));
	CrouchExit.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Exit_Alt.Crouch_Exit_Alt")));         // axe pack "crouch to standing idle"
	CrouchExit.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Exit_2H.Crouch_Exit_2H")));          // Whitie's "Great Sword Crouching" (crouch -> stand)
	Mantle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Climb_Hang_PullUp.Climb_Hang_PullUp")));     // Whitie's "Climbing": hang, pull up, stand
	Mantle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Climb_PullUp.Climb_PullUp")));   // "Climbing finish"
	// crouch_climb (Whitie 8 Dec "use all this"): Mixamo locomotion. Missing = the Manny clips as before.
	LocoIdle.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Idle_Relaxed.Idle_Relaxed")));
	LocoWalk.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Walk_Relaxed.Walk_Relaxed")));
	LocoRun.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Running.Running")));
	LocoSprint.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sprint_Run.Sprint_Run")));
	JumpRun.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Jump_Run_A.Jump_Run_A")));
	JumpRun.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Jump_Run_B.Jump_Run_B")));
	StairsWalk.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Stairs_Walk.Stairs_Walk")));
	StairsRun.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Stairs_Run.Stairs_Run")));
	RunStop.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Run_To_Stop.Run_To_Stop")));
	for (const TCHAR* Fidget : { TEXT("Idle_Fidget_2"), TEXT("Idle_Fidget_3"), TEXT("Idle_Fidget_5"), TEXT("Idle_Look_1"), TEXT("Idle_Look_2") })
	{
		IdleFidgets.Add(FSoftObjectPath(FString::Printf(TEXT("/Game/Hero/Animations/Mixamo/%s.%s"), Fidget, Fidget)));
	}
	ClimbStand.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Crouch_Exit.Crouch_Exit")));

	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Sword");
		F.Weapons.Add(TEXT("Sword"));
		F.Weapons.Add(TEXT("Rapier"));
		F.Weapons.Add(TEXT("Scimitar"));
		F.Weapons.Add(TEXT("Katana"));
		F.Weapons.Add(TEXT("Chainblade"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/PrimaryAttack_A_Slow.PrimaryAttack_A_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/PrimaryAttack_B_Slow.PrimaryAttack_B_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/PrimaryAttack_C_Slow.PrimaryAttack_C_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/PrimaryAttack_D_Slow.PrimaryAttack_D_Slow")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/Ability_RMB.Ability_RMB"));
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sword/PrimaryAttack_Air.PrimaryAttack_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Dagger");
		F.Weapons.Add(TEXT("Dagger"));
		F.Weapons.Add(TEXT("Sickle"));
		F.Weapons.Add(TEXT("Chakram"));
		F.Weapons.Add(TEXT("Whip"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Shinbi/PrimaryMelee_B_Slow.PrimaryMelee_B_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Shinbi/PrimaryMelee_C_Slow.PrimaryMelee_C_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Shinbi/PrimaryMelee_D_Slow.PrimaryMelee_D_Slow")));
		// heavy_charge: Shinbi's dash strike (a lunge with the blades) instead of the wolf summon cast.
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Shinbi/Ability_Dash.Ability_Dash"));
		F.HeavyHoldFrac = 0.25f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Shinbi/PrimaryMelee_Air.PrimaryMelee_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
	}
	{
		// crouch_climb (Whitie 8 Dec): Mixamo Pro Melee Axe Pack for one-handed axes; listed before AxeShield so it wins
		// for Axe / Hatchet. Until Tools/anims made the clips, the AxeShield (Terra) family plays.
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Axe");
		F.Weapons.Add(TEXT("Axe"));
		F.Weapons.Add(TEXT("Hatchet"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Light_1.Axe_Light_1")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Light_2.Axe_Light_2")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Light_3.Axe_Light_3")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Light_4.Axe_Light_4")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Heavy.Axe_Heavy"));
		F.HeavyHoldFrac = 0.3f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Air.Axe_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Draw.Axe_Draw"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Axe_Sheathe.Axe_Sheathe"));
		F.Fallback = TEXT("AxeShield");
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("AxeShield");
		F.Weapons.Add(TEXT("Axe"));
		F.Weapons.Add(TEXT("Mace"));
		F.Weapons.Add(TEXT("Hatchet"));
		F.Weapons.Add(TEXT("WarPick"));
		F.Weapons.Add(TEXT("Flail"));
		F.Weapons.Add(TEXT("Torch"));
		F.Weapons.Add(TEXT("Shield"));
		F.Weapons.Add(TEXT("Buckler"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/Primary_Melee_A_slow.Primary_Melee_A_slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/Primary_Melee_B_slow.Primary_Melee_B_slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/Primary_Melee_C_slow.Primary_Melee_C_slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/Primary_Melee_D_slow.Primary_Melee_D_slow")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/RMB_melee.RMB_melee"));
		F.Charge = FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/RMB_intro.RMB_intro"));   // heavy_charge: Terra's own wind-up
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/Primary_Melee_Air.Primary_Melee_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Greatsword");
		F.Weapons.Add(TEXT("Greatsword"));
		F.Weapons.Add(TEXT("Scythe"));
		F.Weapons.Add(TEXT("Twinblade"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Primary_Attack_A_Slow.Primary_Attack_A_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Primary_Attack_B_Slow.Primary_Attack_B_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Primary_Attack_C_Slow.Primary_Attack_C_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Primary_Attack_D_Slow.Primary_Attack_D_Slow")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/Q_Ability_Attack_A.Q_Ability_Attack_A"));
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/In_Air_Melee.In_Air_Melee"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
	}
	{
		// anims_v2 (8 Dec): Mega Spear Animation Pack (Infectedfury), retargeted by Tools/anims (source "Spear").
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Spear");
		F.Weapons.Add(TEXT("Polearm"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Jab_Mid.A_2H_01_Jab_Mid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Swing_HorizontalMid.A_2H_01_Swing_HorizontalMid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Thrust_High.A_2H_01_Thrust_High")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Swing_VerticalDown.A_2H_01_Swing_VerticalDown")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Thrust_Mid.A_2H_01_Thrust_Mid"));
		F.HeavyHoldFrac = 0.35f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/In_Air_Melee.In_Air_Melee"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
		F.Fallback = TEXT("Greatsword");
	}
	{
		// anims_v2 (8 Dec): Mega Spear Animation Pack (Infectedfury), retargeted by Tools/anims (source "Spear").
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Halberd");
		F.Weapons.Add(TEXT("Halberd"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_05_Swing_HorizontalMid.A_2H_05_Swing_HorizontalMid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_05_Swing_Up.A_2H_05_Swing_Up")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_05_Swing_HorizontalHigh.A_2H_05_Swing_HorizontalHigh")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_03_Swing_VerticalDown.A_2H_03_Swing_VerticalDown")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_01_Swing_VerticalDown.A_2H_01_Swing_VerticalDown"));
		F.HeavyHoldFrac = 0.40f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/In_Air_Melee.In_Air_Melee"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
		F.Fallback = TEXT("Greatsword");
	}
	{
		// anims_v2 (8 Dec): Mega Spear Animation Pack (Infectedfury), retargeted by Tools/anims (source "Spear").
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Lance");
		F.Weapons.Add(TEXT("Lance"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Jab_Mid.A_2H_04_Jab_Mid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Jab_High.A_2H_04_Jab_High")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Thrust_Mid.A_2H_04_Thrust_Mid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Thrust_High.A_2H_04_Thrust_High")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Thrust_Low.A_2H_04_Thrust_Low"));
		F.HeavyHoldFrac = 0.35f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/In_Air_Melee.In_Air_Melee"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
		F.Fallback = TEXT("Greatsword");
	}
	{
		// anims_v2 (8 Dec): Mega Spear Animation Pack (Infectedfury), retargeted by Tools/anims (source "Spear").
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("ShortSpear");
		F.Weapons.Add(TEXT("ShortSpear"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Jab_Mid.A_1H_02_Jab_Mid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Swing_Mid_Left.A_1H_02_Swing_Mid_Left")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Thrust_Mid.A_1H_02_Thrust_Mid")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Jab_High.A_1H_02_Jab_High")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Thrust_High.A_1H_02_Thrust_High"));
		F.HeavyHoldFrac = 0.35f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Serath/In_Air_Melee.In_Air_Melee"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
		F.Fallback = TEXT("Sword");
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Heavy");
		F.Weapons.Add(TEXT("GreatHammer"));
		F.Weapons.Add(TEXT("Greataxe"));
		F.Weapons.Add(TEXT("Greatclub"));
		F.Weapons.Add(TEXT("Anchor"));
		F.Weapons.Add(TEXT("WarScepter"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Swing1_Slow.Swing1_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Swing2_Slow.Swing2_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Swing3_Slow.Swing3_Slow")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Ultimate_Swing_120fps.Ultimate_Swing_120fps"));
		F.HeavyHoldFrac = 0.4f;   // heavy_charge: the big overhead lift
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sevarog/Swing_In_Air.Swing_In_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Dual");
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Countess/Primary_Attack_A_Normal.Primary_Attack_A_Normal")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Countess/Primary_Attack_B_Normal.Primary_Attack_B_Normal")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Countess/Primary_Attack_Normal.Primary_Attack_Normal")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Countess/Ability_RMB.Ability_RMB"));
		F.HeavyHoldFrac = 0.3f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Countess/Attack_Melee_Air.Attack_Melee_Air"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Fist");
		F.Weapons.Add(TEXT("Claws"));
		F.Weapons.Add(TEXT("Gauntlets"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Khaimera/Melee_A_Slow.Melee_A_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Khaimera/Melee_B_Slow.Melee_B_Slow")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Khaimera/Melee_C_Slow.Melee_C_Slow")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Khaimera/RMB_60fps.RMB_60fps"));
		F.HeavyHoldFrac = 0.3f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Khaimera/Melee_Air_Attack.Melee_Air_Attack"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Unarmed");
		F.Weapons.Add(TEXT("None"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Ramster/H2H_PunchCombo01.H2H_PunchCombo01")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Ramster/H2H_PunchCombo02.H2H_PunchCombo02")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Ramster/H2H_PunchCombo03.H2H_PunchCombo03")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Ramster/H2H_Kick02.H2H_Kick02"));
		F.HeavyHoldFrac = 0.3f;
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Ramster/H2H_Kick01.H2H_Kick01"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Caster");
		F.Weapons.Add(TEXT("Wand"));
		F.Weapons.Add(TEXT("BattleStaff"));
		F.Weapons.Add(TEXT("MagicStaff"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/Primary_Attack_A_Medium.Primary_Attack_A_Medium")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/Primary_Attack_B_Medium.Primary_Attack_B_Medium")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/Primary_Attack_C_Medium.Primary_Attack_C_Medium")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/RMB_Cast.RMB_Cast"));
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Gideon/Primary_Attack_B_Medium.Primary_Attack_B_Medium"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("ShieldOff");
		F.Weapons.Add(TEXT("ShieldOff"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sword_And_Shield_Attack.Sword_And_Shield_Attack")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sword_And_Shield_Attack.Sword_And_Shield_Attack"));
		F.Charge = FSoftObjectPath(TEXT("/Game/Hero/Animations/Terra/RMB_Shield_pose.RMB_Shield_pose"));   // heavy_charge: shield up, then the strike
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_Sword_1.Draw_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_Sword_1.Sheath_Sword_1"));
	}
	{
		FDLWeaponAnimFamily& F = Families.AddDefaulted_GetRef();
		F.Family = TEXT("Bow");
		F.Weapons.Add(TEXT("Shortbow"));
		F.Weapons.Add(TEXT("Longbow"));
		F.Weapons.Add(TEXT("Crossbow"));
		F.Weapons.Add(TEXT("HandCrossbow"));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/Primary_Fire_Med.Primary_Fire_Med")));
		F.Light.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/Primary_Fire_Fast.Primary_Fire_Fast")));
		F.Heavy = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/RMB_Fire.RMB_Fire"));
		F.Air = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/Primary_Fire_Fast.Primary_Fire_Fast"));
		F.Draw = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Draw_A_Great_Sword_1.Draw_A_Great_Sword_1"));
		F.Sheathe = FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Sheath_A_Great_Sword_1.Sheath_A_Great_Sword_1"));
	}
}

const TArray<FSoftObjectPath>& UDLHeroAnimSettings::GetLoco(EDLHeroLoco Clip) const
{
	switch (Clip)
	{
	case EDLHeroLoco::SwimSurfaceIdle: return SwimSurfaceIdle;
	case EDLHeroLoco::SwimSurfaceMove: return SwimSurfaceMove;
	case EDLHeroLoco::SwimUnderIdle:   return SwimUnderIdle;
	case EDLHeroLoco::SwimUnderMove:   return SwimUnderMove;
	case EDLHeroLoco::Glide:           return Glide;
	case EDLHeroLoco::GlideDive:       return GlideDive;
	case EDLHeroLoco::FallHigh:        return FallHigh;
	case EDLHeroLoco::Climb:           return Climb;
	case EDLHeroLoco::Slide:           return Slide;
	case EDLHeroLoco::LandSoft:        return LandSoft;
	case EDLHeroLoco::LandMedium:      return LandMedium;
	case EDLHeroLoco::LandHard:        return LandHard;
	case EDLHeroLoco::CrouchIdle:      return CrouchIdle;
	case EDLHeroLoco::CrouchWalk:      return CrouchWalk;
	case EDLHeroLoco::CrouchEnter:     return CrouchEnter;
	case EDLHeroLoco::CrouchExit:      return CrouchExit;
	case EDLHeroLoco::Mantle:          return Mantle;
	case EDLHeroLoco::LocoIdle:        return LocoIdle;
	case EDLHeroLoco::LocoWalk:        return LocoWalk;
	case EDLHeroLoco::LocoRun:         return LocoRun;
	case EDLHeroLoco::LocoSprint:      return LocoSprint;
	case EDLHeroLoco::JumpRun:         return JumpRun;
	case EDLHeroLoco::StairsWalk:      return StairsWalk;
	case EDLHeroLoco::StairsRun:       return StairsRun;
	case EDLHeroLoco::RunStop:         return RunStop;
	default: break;
	}
	static const TArray<FSoftObjectPath> Empty;
	return Empty;
}

const FDLWeaponAnimFamily* UDLHeroAnimSettings::FindFamily(FName Family) const
{
	return Families.FindByPredicate([Family](const FDLWeaponAnimFamily& F) { return F.Family == Family; });
}

const FDLWeaponAnimFamily* UDLHeroAnimSettings::FindFamilyForWeapon(FName Weapon) const
{
	if (Weapon == TEXT("Dual"))
	{
		return FindFamily(TEXT("Dual"));
	}
	for (const FDLWeaponAnimFamily& F : Families)
	{
		if (F.Weapons.Contains(Weapon))
		{
			// anims_v2: a family whose clips are not made yet hands over to its fallback (LoadClip caches hits and misses).
			if (!F.Fallback.IsNone() && F.Fallback != F.Family && (F.Light.Num() == 0 || !LoadClip(F.Light[0])))
			{
				if (const FDLWeaponAnimFamily* Alt = FindFamily(F.Fallback))
				{
					return Alt;
				}
			}
			return &F;
		}
	}
	return nullptr;
}

namespace DLHeroAnimsPrivate
{
	// Loaded clips stay referenced for the session: hero clips are small and reused all the time, and a GC'd clip
	// would be loaded again from disk on the next swing (the hitch PerfP1 found for enemy looks).
	struct FClipCache : public FGCObject
	{
		TMap<FSoftObjectPath, TObjectPtr<UAnimSequenceBase>> Clips;
		TSet<FSoftObjectPath> Missing;
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override { Collector.AddReferencedObjects(Clips); }   // 5.8: no AddReferences; the TMap<K, TObjectPtr<V>> overload keeps the values alive
		virtual FString GetReferencerName() const override { return TEXT("DLHeroAnimClipCache"); }
	};
	FClipCache& Cache()
	{
		static FClipCache C;
		return C;
	}
}

UAnimSequenceBase* UDLHeroAnimSettings::ToSequence(UObject* Asset)
{
	if (UAnimMontage* Montage = Cast<UAnimMontage>(Asset))
	{
		if (Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
		{
			return Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference().Get();
		}
		return nullptr;
	}
	return Cast<UAnimSequenceBase>(Asset);
}

UAnimSequenceBase* UDLHeroAnimSettings::LoadClip(const FSoftObjectPath& Path)
{
	if (Path.IsNull())
	{
		return nullptr;
	}
	DLHeroAnimsPrivate::FClipCache& C = DLHeroAnimsPrivate::Cache();
	if (TObjectPtr<UAnimSequenceBase>* Found = C.Clips.Find(Path))
	{
		return Found->Get();
	}
	if (C.Missing.Contains(Path))
	{
		return nullptr;
	}
	UAnimSequenceBase* Clip = ToSequence(Path.TryLoad());
	if (Clip)
	{
		C.Clips.Add(Path, Clip);
	}
	else
	{
		C.Missing.Add(Path);
		UE_LOG(LogDLHeroAnims, Verbose, TEXT("clip not found: %s"), *Path.ToString());
	}
	return Clip;
}

UAnimSequenceBase* UDLHeroAnimSettings::LoadFirst(const TArray<FSoftObjectPath>& Paths)
{
	for (const FSoftObjectPath& P : Paths)
	{
		if (UAnimSequenceBase* Clip = LoadClip(P))
		{
			return Clip;
		}
	}
	return nullptr;
}

// ------------------------------------------------------------------------------------------------
// Visual check: DL.Anim.Gallery [skills] plays every hero clip on the local hero, one screenshot each
// (Saved/Screenshots/DLAnims/NNN_<label>.png), and the command line flag -DLAnimGallery runs it after spawn
// and quits. DL.Anim.Play <path> plays one clip. DL.Anim.Report lists which configured clips load.
// ------------------------------------------------------------------------------------------------
namespace DLHeroAnimsPrivate
{
	struct FGalleryItem
	{
		FString Label;
		FSoftObjectPath Path;
		FName Weapon;   // weapon type to hold while it plays (NAME_None = keep)
	};

	static TArray<FGalleryItem> BuildGallery(bool bSkills)
	{
		const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
		TArray<FGalleryItem> Items;
		for (int32 i = 0; i < (int32)EDLHeroLoco::Count; ++i)
		{
			const EDLHeroLoco L = (EDLHeroLoco)i;
			for (const FSoftObjectPath& P : S->GetLoco(L))
			{
				if (UDLHeroAnimSettings::LoadClip(P))
				{
					Items.Add({ FString::Printf(TEXT("Loco_%s"), *StaticEnum<EDLHeroLoco>()->GetNameStringByValue(i)), P, NAME_None });
					break;
				}
			}
		}
		for (const FDLWeaponAnimFamily& F : S->Families)
		{
			const FName Hold = F.Weapons.Num() > 0 ? F.Weapons[0] : (F.Family == TEXT("Dual") ? FName(TEXT("Sword")) : FName(TEXT("None")));
			int32 n = 0;
			for (const FSoftObjectPath& P : F.Light)
			{
				Items.Add({ FString::Printf(TEXT("%s_Light%d"), *F.Family.ToString(), ++n), P, Hold });
			}
			Items.Add({ F.Family.ToString() + TEXT("_Heavy"), F.Heavy, Hold });
			Items.Add({ F.Family.ToString() + TEXT("_Air"), F.Air, Hold });
			Items.Add({ F.Family.ToString() + TEXT("_Draw"), F.Draw, Hold });
			Items.Add({ F.Family.ToString() + TEXT("_Sheathe"), F.Sheathe, Hold });
		}
		if (bSkills)
		{
			if (UDataTable* Table = UDLAbilitySettings::Get()->SkillMontagesTable.LoadSynchronous())
			{
				TSet<FSoftObjectPath> Seen;
				Table->ForeachRow<FDLSkillMontageRow>(TEXT("Gallery"), [&](const FName& RowName, const FDLSkillMontageRow& Row)
				{
					const FSoftObjectPath P = Row.Montage.ToSoftObjectPath();
					if (!P.IsNull() && !Seen.Contains(P))
					{
						Seen.Add(P);
						Items.Add({ TEXT("Skill_") + RowName.ToString(), P, Row.Weapon.IsNone() ? FName(TEXT("Wand")) : Row.Weapon });
					}
				});
			}
		}
		Items.RemoveAll([](const FGalleryItem& I) { return I.Path.IsNull(); });
		return Items;
	}

	static ADLHeroCharacter* LocalHero(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr;
	}

	static UAnimMontage* PlayOnHero(ADLHeroCharacter* Hero, UAnimSequenceBase* Clip, float Rate = 1.f)
	{
		UAnimInstance* Anim = Hero && Hero->GetMesh() ? Hero->GetMesh()->GetAnimInstance() : nullptr;
		return (Anim && Clip) ? Anim->PlaySlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.1f, 0.1f, Rate) : nullptr;
	}

	static void StartGallery(UWorld* World, bool bSkills, bool bQuitWhenDone)
	{
		TArray<FGalleryItem> Items = BuildGallery(bSkills);
		UE_LOG(LogDLHeroAnims, Display, TEXT("[DLAnimGallery] %d clips"), Items.Num());
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 Index = 0;
		double Phase = 0.0;      // time in the current item
		double ShotAt = 0.0;
		double Waited = 0.0;
		bool bShot = false;
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots") / TEXT("DLAnims");
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[=](float Dt) mutable -> bool
			{
				UWorld* W = WeakWorld.Get();
				if (!W)
				{
					return false;
				}
				ADLHeroCharacter* Hero = LocalHero(W);
				if (!Hero)
				{
					Waited += Dt;
					if (Waited > 120.0)
					{
						UE_LOG(LogDLHeroAnims, Warning, TEXT("[DLAnimGallery] no local hero after 120 s, giving up"));
						if (bQuitWhenDone) { FPlatformMisc::RequestExit(false); }
						return false;
					}
					return true;
				}
				if (Index >= Items.Num())
				{
					UE_LOG(LogDLHeroAnims, Display, TEXT("[DLAnimGallery] done, screenshots in %s"), *Dir);
					if (bQuitWhenDone) { FPlatformMisc::RequestExit(false); }
					return false;
				}
				const FGalleryItem& It = Items[Index];
				if (Phase == 0.0)
				{
					// Face the camera from the front-left so arms and legs read in the shot.
					if (APlayerController* PC = Cast<APlayerController>(Hero->GetController()))
					{
						FRotator R = Hero->GetActorRotation();
						R.Yaw += 145.f;
						R.Pitch = -12.f;
						PC->SetControlRotation(R);
					}
					if (!It.Weapon.IsNone())
					{
						const int64 Value = StaticEnum<EDLWeaponType>()->GetValueByNameString(It.Weapon.ToString());
						if (Value != INDEX_NONE)
						{
							Hero->DebugShowWeapon((EDLWeaponType)Value);
						}
					}
					UAnimSequenceBase* Clip = UDLHeroAnimSettings::LoadClip(It.Path);
					const float Len = Clip ? Clip->GetPlayLength() : 0.f;
					if (!Clip || !PlayOnHero(Hero, Clip))
					{
						UE_LOG(LogDLHeroAnims, Warning, TEXT("[DLAnimGallery] %03d %s MISSING %s"), Index, *It.Label, *It.Path.ToString());
						++Index;
						return true;
					}
					ShotAt = FMath::Clamp(Len * 0.45, 0.25, 3.0);
					bShot = false;
					UE_LOG(LogDLHeroAnims, Display, TEXT("[DLAnimGallery] %03d %s %.2fs %s"), Index, *It.Label, Len, *It.Path.ToString());
				}
				Phase += Dt;
				if (!bShot && Phase >= ShotAt)
				{
					FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%03d_%s.png"), Index, *It.Label), false, false);
					bShot = true;
				}
				if (bShot && Phase >= ShotAt + 0.4)
				{
					++Index;
					Phase = 0.0;
				}
				return true;
			}), 0.f);
	}

	static FAutoConsoleCommandWithWorldAndArgs GalleryCmd(
		TEXT("DL.Anim.Gallery"),
		TEXT("Plays every hero animation clip on the local hero and saves one screenshot each to Saved/Screenshots/DLAnims. Arg 'skills' adds the DT_SkillMontages clips."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			StartGallery(World, Args.Contains(TEXT("skills")), Args.Contains(TEXT("quit")));
		}));

	static FAutoConsoleCommandWithWorldAndArgs PlayCmd(
		TEXT("DL.Anim.Play"),
		TEXT("DL.Anim.Play <object path> [rate]: plays one animation on the local hero."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 1) { return; }
			UAnimSequenceBase* Clip = UDLHeroAnimSettings::LoadClip(FSoftObjectPath(Args[0]));
			const float Rate = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
			if (!PlayOnHero(LocalHero(World), Clip, Rate > 0.f ? Rate : 1.f))
			{
				UE_LOG(LogDLHeroAnims, Warning, TEXT("DL.Anim.Play: could not play %s"), *Args[0]);
			}
		}));

	static FAutoConsoleCommand ReportCmd(
		TEXT("DL.Anim.Report"),
		TEXT("Lists which configured hero clips load and which are missing."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			int32 Ok = 0, Miss = 0;
			for (const FGalleryItem& I : BuildGallery(true))
			{
				const bool bOk = UDLHeroAnimSettings::LoadClip(I.Path) != nullptr;
				(bOk ? Ok : Miss)++;
				UE_LOG(LogDLHeroAnims, Display, TEXT("[DLAnimReport] %s %s %s"), bOk ? TEXT("ok     ") : TEXT("MISSING"), *I.Label, *I.Path.ToString());
			}
			UE_LOG(LogDLHeroAnims, Display, TEXT("[DLAnimReport] %d ok, %d missing"), Ok, Miss);
		}));
}

void DLHeroAnimsStartGalleryFromCommandLine(UWorld* World)
{
	static bool bStarted = false;
	if (!bStarted && World && FParse::Param(FCommandLine::Get(), TEXT("DLAnimGallery")))
	{
		bStarted = true;
		DLHeroAnimsPrivate::StartGallery(World, FParse::Param(FCommandLine::Get(), TEXT("DLAnimGallerySkills")), true);
	}
}
