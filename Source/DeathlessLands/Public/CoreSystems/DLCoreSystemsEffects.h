// DeathlessLands - core-systems pack: native weather hazard Gameplay Effects (R5 fix pack, group 4).
// Defaults of UDLCoreSystemsSettings FreezingStackEffect / OverheatingStackEffect / ExposureDamageEffect, so the
// GE_Freezing / GE_Overheating / GE_WeatherExposure assets (core-systems README) are not needed. A BP GE set in
// Project Settings > DeathlessLands Core Systems still wins.
//   UDLGE_CoreFreezingStack     Infinite, AggregateByTarget, limit 10: MoveSpeed -3, AttackSpeedPct -3 per stack
//   UDLGE_CoreOverheatingStack  Infinite, AggregateByTarget, limit 10: ManaRegen x0.97 per stack (no stamina attribute)
//   UDLGE_CoreWeatherExposure   Infinite, period 5 s: Health -= 2% of Life per tick (no armor)
// GE_ReviveHeal and GE_PostRevive stay optional: UDLDeathComponent heals in code and adds State.ReviveProtection.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "Traversal/DLTraversalEffects.h"
#include "DLCoreSystemsEffects.generated.h"

/** -0.02 x target Life (exposure tick). */
UCLASS() class DEATHLESSLANDS_API UDLMMC_CoreExposureTick : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_CoreExposureTick(); };

UCLASS() class DEATHLESSLANDS_API UDLGE_CoreFreezingStack : public UGameplayEffect { GENERATED_BODY() public: UDLGE_CoreFreezingStack(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_CoreOverheatingStack : public UGameplayEffect { GENERATED_BODY() public: UDLGE_CoreOverheatingStack(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_CoreWeatherExposure : public UGameplayEffect { GENERATED_BODY() public: UDLGE_CoreWeatherExposure(); };
