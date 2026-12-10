// DeathlessLands - fix pack "dash_direction" (8 Dec 2026). See DLSkillMoveSettings.h.
#include "Abilities/DLSkillMoveSettings.h"

UDLSkillMoveSettings::UDLSkillMoveSettings()
{
	// Shinbi's dash (DT_SkillMontages Dash.* "Any" row, 1.57 s): short crouch, then the lunge.
	ClipMoveStartFrac.Add(TEXT("/Game/Hero/Animations/Shinbi/Ability_Dash.Ability_Dash"), 0.12f);
	// Spear weapons lunge with their own low thrust (anims_v2 Mega Spear clips, already used as their heavy attack).
	const FSoftObjectPath Thrust2H(TEXT("/Game/Hero/Animations/Spear/A_2H_04_Thrust_Low.A_2H_04_Thrust_Low"));
	const FSoftObjectPath Thrust1H(TEXT("/Game/Hero/Animations/Spear/A_1H_02_Thrust_Mid.A_1H_02_Thrust_Mid"));
	DashClipsByWeapon.Add(TEXT("Lance"), Thrust2H);
	DashClipsByWeapon.Add(TEXT("Polearm"), Thrust2H);
	DashClipsByWeapon.Add(TEXT("Halberd"), Thrust2H);
	DashClipsByWeapon.Add(TEXT("ShortSpear"), Thrust1H);
	ClipMoveStartFrac.Add(Thrust2H.ToString(), 0.25f);
	ClipMoveStartFrac.Add(Thrust1H.ToString(), 0.25f);
}

float UDLSkillMoveSettings::GetMoveStartFrac(const UObject* Clip) const
{
	if (Clip)
	{
		if (const float* F = ClipMoveStartFrac.Find(FSoftObjectPath(Clip).ToString())) { return FMath::Clamp(*F, 0.f, 0.9f); }
	}
	return FMath::Clamp(DefaultMoveStartFrac, 0.f, 0.9f);
}
