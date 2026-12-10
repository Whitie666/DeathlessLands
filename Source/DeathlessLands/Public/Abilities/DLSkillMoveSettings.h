// DeathlessLands - fix pack "dash_direction" (8 Dec 2026): forward-push skills (Dash / Leap kinds, prototype Dash shape).
// Whitie: "using skill that pushes you forward doesnt animate properly and doesnt push you towards where you are looking".
//  - The push goes where the camera looks. A tab target only steers it when it is roughly in front of the camera and in
//    reach (gap-closer assist); a target behind you or far away no longer drags every dash towards it.
//  - The hero turns to the push direction at once and keeps facing it until the push ends (no sideways sliding).
//  - The dash clip is timed to the push: wind-up, push, short recovery, then a blend out (no hard cut when the push ends).
// Tunable without a compile in DefaultGame.ini, section [/Script/DeathlessLands.DLSkillMoveSettings].
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "DLSkillMoveSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Skill Movement"))
class DEATHLESSLANDS_API UDLSkillMoveSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLSkillMoveSettings();
	static const UDLSkillMoveSettings* Get() { return GetDefault<UDLSkillMoveSettings>(); }

	/** A locked tab target steers the push only when it is within this angle of the camera direction (0 = never). */
	UPROPERTY(Config, EditAnywhere, Category = "Direction", meta = (ClampMin = "0", ClampMax = "180"))
	float TargetAssistAngleDeg = 30.f;
	/** ... and no further away than the skill's range plus this. */
	UPROPERTY(Config, EditAnywhere, Category = "Direction")
	float TargetAssistExtraCm = 300.f;
	/** Turn the hero to the push direction and hold that facing until the push ends. */
	UPROPERTY(Config, EditAnywhere, Category = "Direction")
	bool bFaceMoveDirection = true;

	/** Dash speed: the push lasts Range / speed, clamped to the min / max time below. */
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float DashSpeedCmPerSec = 2600.f;
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float DashMinTime = 0.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float DashMaxTime = 0.45f;
	/** Leap flight time. */
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float LeapTime = 0.6f;
	/** Longest wind-up before the push starts (seconds): keeps the skill snappy whatever the clip. */
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float MaxWindupSec = 0.2f;
	/** After the push the clip plays this long (recovery), then blends out and the skill ends. */
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float RecoverSec = 0.3f;
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float MinPlayRate = 0.8f;
	UPROPERTY(Config, EditAnywhere, Category = "Timing")
	float MaxPlayRate = 2.5f;

	/** Fraction of a clip where its forward lunge starts (clip path -> 0..1). Clips not listed use DefaultMoveStartFrac. */
	UPROPERTY(Config, EditAnywhere, Category = "Clips")
	TMap<FString, float> ClipMoveStartFrac;
	UPROPERTY(Config, EditAnywhere, Category = "Clips")
	float DefaultMoveStartFrac = 0.15f;
	/** Dash clip per equipped weapon type (wins over the DT_SkillMontages Dash.* row). Empty = use the table. */
	UPROPERTY(Config, EditAnywhere, Category = "Clips")
	TMap<FName, FSoftObjectPath> DashClipsByWeapon;

	float GetMoveStartFrac(const UObject* Clip) const;
};
