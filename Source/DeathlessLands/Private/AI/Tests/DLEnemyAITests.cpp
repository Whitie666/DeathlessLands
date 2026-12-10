// DeathlessLands (enemy_ai_fix) - enemy AI rule tests. Run: Session Frontend > Automation > "DeathlessLands.EnemyAI", or
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.EnemyAI;Quit" -unattended -nullrhi

#include "AI/DLEnemyBehaviour.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyNativeAbility.h"
#include "Misc/AutomationTest.h"
#include "StateTree.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLEnemyAIConeTest, "DeathlessLands.EnemyAI.Cone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLEnemyAIConeTest::RunTest(const FString&)
{
	const FVector Fwd(1, 0, 0);
	TestTrue(TEXT("straight ahead"), DLEnemyBehaviour::InCone(Fwd, FVector(500, 0, 0), 55.f));
	TestTrue(TEXT("50 deg off, cone 55"), DLEnemyBehaviour::InCone(Fwd, FRotator(0, 50, 0).Vector() * 500.f, 55.f));
	TestFalse(TEXT("60 deg off, cone 55"), DLEnemyBehaviour::InCone(Fwd, FRotator(0, 60, 0).Vector() * 500.f, 55.f));
	TestFalse(TEXT("behind"), DLEnemyBehaviour::InCone(Fwd, FVector(-500, 0, 0), 55.f));
	TestTrue(TEXT("behind with 360 vision"), DLEnemyBehaviour::InCone(Fwd, FVector(-500, 0, 0), 180.f));
	TestTrue(TEXT("height does not matter"), DLEnemyBehaviour::InCone(Fwd, FVector(500, 0, 3000), 55.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLEnemyAIAssistTest, "DeathlessLands.EnemyAI.AssistSees",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLEnemyAIAssistTest::RunTest(const FString&)
{
	FDLEnemyAggroProfileRow P;   // defaults: AssistRadius 20 m, cone 55, CloseSense 2.5 m
	const FVector Helper(0, 0, 0);
	const FVector Fwd(1, 0, 0);

	TestTrue(TEXT("ally fighting 10 m in front: joins"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(1000, 0, 0), false, true));
	TestFalse(TEXT("ally fighting 10 m behind: does not see it"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(-1000, 0, 0), false, true));
	TestTrue(TEXT("behind but same pack (spawner)"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(-1000, 0, 0), true, true));
	TestTrue(TEXT("behind but within close sense"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(-200, 0, 0), false, true));
	TestFalse(TEXT("in front but out of assist radius"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(2500, 0, 0), false, true));
	TestTrue(TEXT("behind, cone rule off (old behaviour)"), DLEnemyBehaviour::AssistCanSee(P, Helper, Fwd, FVector(-1000, 0, 0), false, false));

	FDLEnemyAggroProfileRow Omni = P;
	Omni.Omni = true;
	TestTrue(TEXT("360 vision sees behind"), DLEnemyBehaviour::AssistCanSee(Omni, Helper, Fwd, FVector(-1000, 0, 0), false, true));

	FDLEnemyAggroProfileRow Never = P;
	Never.AssistRadius_m = 0.f;
	TestFalse(TEXT("AssistRadius 0 never assists"), DLEnemyBehaviour::AssistCanSee(Never, Helper, Fwd, FVector(300, 0, 0), true, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLEnemyAIProfileDefaultsTest, "DeathlessLands.EnemyAI.ProfileDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLEnemyAIProfileDefaultsTest::RunTest(const FString&)
{
	// Whitie's rules as the defaults every profile starts from.
	const FDLEnemyAggroProfileRow P;
	TestEqual(TEXT("leash 20 s without a hit"), P.LeashNoHit_s, 20.f);
	TestFalse(TEXT("forward cone, not 360"), P.Omni);
	TestTrue(TEXT("cone narrower than 180"), P.ConeHalfAngle_deg < 180.f);
	TestTrue(TEXT("Hostile by default"), P.Disposition == EDLEnemyDisposition::Hostile);
	TestTrue(TEXT("evade watchdog on"), UDLEnemyAISettings::Get()->EvadeWatchdog_s > 0.f);
	TestTrue(TEXT("assist needs the cone"), UDLEnemyAISettings::Get()->bAssistNeedsCone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLEnemyAIMissingTreeTest, "DeathlessLands.EnemyAI.MissingTreeFallsBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLEnemyAIMissingTreeTest::RunTest(const FString&)
{
	const TSoftObjectPtr<UStateTree> Missing(FSoftObjectPath(TEXT("/Game/AI/StateTrees/ST_DL_DoesNotExist.ST_DL_DoesNotExist")));
	TestNull(TEXT("missing tree -> nullptr (native driver)"), DLEnemyBehaviour::LoadTreeIfExists(Missing));
	TestNull(TEXT("asked twice, still nullptr (cached, no second load)"), DLEnemyBehaviour::LoadTreeIfExists(Missing));
	TestNull(TEXT("null path -> nullptr"), DLEnemyBehaviour::LoadTreeIfExists(TSoftObjectPtr<UStateTree>()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLEnemyAINativeAbilityTest, "DeathlessLands.EnemyAI.NativeAbilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLEnemyAINativeAbilityTest::RunTest(const FString&)
{
	namespace NA = DLEnemyNativeAbility;
	// Control rows: the row name picks the status.
	TestEqual(TEXT("HookPull pulls"), NA::ClassifyControl(TEXT("HookPull")).Status1, FName(TEXT("Pull")));
	TestEqual(TEXT("AnchorChain pulls"), NA::ClassifyControl(TEXT("AnchorChain")).Status1, FName(TEXT("Pull")));
	TestEqual(TEXT("ChainLightning shocks (not a pull)"), NA::ClassifyControl(TEXT("ChainLightning")).Status1, FName(TEXT("Shock")));
	TestTrue(TEXT("ChainLightning is an area"), NA::ClassifyControl(TEXT("ChainLightning")).bArea);
	TestEqual(TEXT("RootSnare roots"), NA::ClassifyControl(TEXT("RootSnare")).Status1, FName(TEXT("Root")));
	TestFalse(TEXT("RootSnare is single target"), NA::ClassifyControl(TEXT("RootSnare")).bArea);
	TestTrue(TEXT("RootEruption is an area"), NA::ClassifyControl(TEXT("RootEruption")).bArea);
	TestTrue(TEXT("TrapRing is an area"), NA::ClassifyControl(TEXT("TrapRing")).bArea);
	TestEqual(TEXT("AshChoke silences"), NA::ClassifyControl(TEXT("AshChoke")).Status1, FName(TEXT("Silence")));
	TestEqual(TEXT("Wail fears"), NA::ClassifyControl(TEXT("Wail")).Status1, FName(TEXT("Fear")));
	TestEqual(TEXT("Charm charms"), NA::ClassifyControl(TEXT("Charm")).Status1, FName(TEXT("Charm")));
	TestEqual(TEXT("ShieldBash staggers"), NA::ClassifyControl(TEXT("ShieldBash")).Status1, FName(TEXT("Stagger")));
	TestEqual(TEXT("unknown control slows"), NA::ClassifyControl(TEXT("Mystery")).Status1, FName(TEXT("Slow")));
	// Buff rows
	TestTrue(TEXT("SapHeal heals"), NA::ClassifyBuff(TEXT("SapHeal")) == NA::EBuff::Heal);
	TestTrue(TEXT("FrostWard shields"), NA::ClassifyBuff(TEXT("FrostWard")) == NA::EBuff::Ward);
	TestTrue(TEXT("AlarmBell raises the alarm"), NA::ClassifyBuff(TEXT("AlarmBell")) == NA::EBuff::Alarm);
	TestTrue(TEXT("Howl raises the alarm"), NA::ClassifyBuff(TEXT("Howl")) == NA::EBuff::Alarm);
	TestTrue(TEXT("WarCry is a damage buff"), NA::ClassifyBuff(TEXT("WarCry")) == NA::EBuff::Damage);
	TestTrue(TEXT("WarDrum is a damage buff, not a ward"), NA::ClassifyBuff(TEXT("WarDrum")) == NA::EBuff::Damage);
	TestTrue(TEXT("BellySlam is not an alarm bell"), NA::ClassifyBuff(TEXT("BellySlam")) == NA::EBuff::Damage);
	// Movement rows
	TestTrue(TEXT("Blink teleports"), NA::ClassifyMove(TEXT("Blink")) == NA::EMove::Blink);
	TestTrue(TEXT("MirrorStep teleports"), NA::ClassifyMove(TEXT("MirrorStep")) == NA::EMove::Blink);
	TestTrue(TEXT("Flee jumps back"), NA::ClassifyMove(TEXT("Flee")) == NA::EMove::Back);
	TestTrue(TEXT("AdvanceInStep dashes in"), NA::ClassifyMove(TEXT("AdvanceInStep")) == NA::EMove::Forward);
	TestTrue(TEXT("Dart side-steps"), NA::ClassifyMove(TEXT("Dart")) == NA::EMove::Side);
	return true;
}

#endif
