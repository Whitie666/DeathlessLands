// DeathlessLands - enemy_ai_fix v2: how a prototype enemy (ADLEnemyCharacter, brain-driven) plays the DT_EnemyAbilities
// rows that have no GA: Summon, Buff, Control, Movement (and the Charge lunge). The row name (ability id) picks what
// the row does, so the 102 utility rows need no assets. Anything not matched gets its kind's default.
// Used by Characters/DLEnemyCharacter.cpp; tested in Private/AI/Tests/DLEnemyAITests.cpp.
#pragma once

#include "CoreMinimal.h"

namespace DLEnemyNativeAbility
{
	struct FControlSpec
	{
		FName Status1;
		FName Status2;
		bool bArea = false;      // 450 cm circle on the ground, else a 220 cm circle on the target (one victim)
		float DamageFrac = 0.f;  // of a basic hit (x the row's DamageMult)
	};

	inline bool Has(const FString& Name, const TCHAR* Key)
	{
		return Name.Contains(Key, ESearchCase::IgnoreCase);
	}

	inline FControlSpec ClassifyControl(FName Id)
	{
		const FString N = Id.ToString();
		FControlSpec S;
		if (Has(N, TEXT("Lightning")))      { S.Status1 = TEXT("Shock"); S.bArea = true; S.DamageFrac = 0.6f; }
		else if (Has(N, TEXT("Gust")))      { S.Status1 = TEXT("Knockback"); S.bArea = true; S.DamageFrac = 0.3f; }
		else if (Has(N, TEXT("Bash")))      { S.Status1 = TEXT("Stagger"); S.Status2 = TEXT("Knockback"); S.DamageFrac = 0.6f; }
		else if (Has(N, TEXT("Wail")))      { S.Status1 = TEXT("Fear"); S.bArea = true; }
		else if (Has(N, TEXT("Charm")))     { S.Status1 = TEXT("Charm"); }
		else if (Has(N, TEXT("Blind")))     { S.Status1 = TEXT("Blind"); S.DamageFrac = 0.3f; }
		else if (Has(N, TEXT("Choke")))     { S.Status1 = TEXT("Silence"); S.Status2 = TEXT("Root"); S.DamageFrac = 0.4f; }
		else if (Has(N, TEXT("Caltrops")))  { S.Status1 = TEXT("Slow"); S.bArea = true; S.DamageFrac = 0.2f; }
		else if (Has(N, TEXT("Pull")) || Has(N, TEXT("Hook")) || Has(N, TEXT("Drag")) || Has(N, TEXT("Chain"))
			|| Has(N, TEXT("Tongue")) || Has(N, TEXT("Whip")))
		{
			S.Status1 = TEXT("Pull"); S.DamageFrac = 0.4f;
		}
		else if (Has(N, TEXT("Grab")) || Has(N, TEXT("Latch")) || Has(N, TEXT("Coil")))
		{
			S.Status1 = TEXT("Root"); S.DamageFrac = 0.4f;
		}
		else if (Has(N, TEXT("Root")) || Has(N, TEXT("Snare")) || Has(N, TEXT("Net")) || Has(N, TEXT("Trap"))
			|| Has(N, TEXT("Cage")) || Has(N, TEXT("Web")))
		{
			S.Status1 = TEXT("Root"); S.DamageFrac = 0.3f;
			S.bArea = Has(N, TEXT("Ring")) || Has(N, TEXT("Eruption")) || Has(N, TEXT("Cage"));
		}
		else                                { S.Status1 = TEXT("Slow"); S.DamageFrac = 0.3f; }
		return S;
	}

	enum class EBuff : uint8 { Damage, Alarm, Heal, Ward };

	inline EBuff ClassifyBuff(FName Id)
	{
		const FString N = Id.ToString();
		if (Has(N, TEXT("Heal")))  { return EBuff::Heal; }
		if (N.Contains(TEXT("Ward"), ESearchCase::CaseSensitive))  { return EBuff::Ward; }   // FrostWard, Ward (not WarDrum)
		if (Has(N, TEXT("Alarm")) || Has(N, TEXT("Horn")) || Has(N, TEXT("Bay")) || Has(N, TEXT("Howl")))   // not Bellows / BellySlam
		{
			return EBuff::Alarm;
		}
		return EBuff::Damage;   // war cry, banner, drum, chant, command, sermon, cackle ...
	}

	enum class EMove : uint8 { Blink, Back, Forward, Side };

	inline EMove ClassifyMove(FName Id)
	{
		const FString N = Id.ToString();
		if (Has(N, TEXT("Blink")) || Has(N, TEXT("Mirror")) || Has(N, TEXT("Screen")) || Has(N, TEXT("Phase")) || Has(N, TEXT("Vanish")))
		{
			return EMove::Blink;
		}
		if (Has(N, TEXT("Flee")) || Has(N, TEXT("Retreat")) || Has(N, TEXT("WarmUp")))  { return EMove::Back; }
		if (Has(N, TEXT("Advance")) || Has(N, TEXT("Climb")))                           { return EMove::Forward; }
		return EMove::Side;     // dart, hop, burrow, tranq dart
	}

	// Damage buff numbers (Buff rows): +25 % for 10 s, alarms +15 %; heal / ward 15 % of Life; radius 15 m.
	constexpr float BuffRadius_cm = 1500.f;
	constexpr float BuffMult = 1.25f;
	constexpr float AlarmBuffMult = 1.15f;
	constexpr float BuffDuration_s = 10.f;
	constexpr float HealFrac = 0.15f;
	constexpr float AlarmRadius_m = 30.f;
	constexpr float SummonLifespan_s = 60.f;
}

