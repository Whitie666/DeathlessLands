#include "Core/DLBalance.h"
#include "Characters/DLHeroCharacter.h"
#include "Online/DLPartyComponent.h"
#include "GameFramework/PlayerState.h"
#include "CoreSystems/DLCoreTypes.h"
#include "AbilitySystemComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"

namespace DLBalance
{
	// Extreme weather reward: the hazard component tags a hero that is outdoors and protected during the event.
	static double KillXPEventMult(const ADLHeroCharacter* Hero)
	{
		const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
		return (ASC && ASC->HasMatchingGameplayTag(DLTags::State_Weather_Protected)) ? WeatherProtectedXPMult : 1.0;
	}

	void GrantKillXP(const AActor* Enemy, ADLHeroCharacter* KillerHero, float XPFracAtLevel, int32 EnemyLevel)
	{
		UWorld* World = Enemy ? Enemy->GetWorld() : nullptr;
		if (!World || !Enemy->HasAuthority() || XPFracAtLevel <= 0.f) return;
		const FVector Where = Enemy->GetActorLocation();

		TArray<ADLHeroCharacter*> Takers;
		if (KillerHero && !KillerHero->IsDead())
		{
			Takers.Add(KillerHero);
			const UDLPartyComponent* Parties = UDLPartyComponent::Get(World);
			APlayerState* KillerPS = KillerHero->GetPlayerState();
			if (Parties && KillerPS)
			{
				const float RangeCm = PartyCreditRange_m * 100.f;
				for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
				{
					ADLHeroCharacter* H = *It;
					if (H == KillerHero || H->IsDead() || !H->GetPlayerState()) continue;
					if (FVector::DistSquared(H->GetActorLocation(), Where) > FMath::Square(RangeCm)) continue;
					if (Parties->AreInSameParty(KillerPS, H->GetPlayerState())) Takers.Add(H);   // party only; alliance members beyond the party do not count
				}
			}
		}
		else
		{
			// No hero landed the kill (environment, pet without owner...): living heroes close by get a solo share each.
			for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
			{
				if (!It->IsDead() && FVector::Dist(It->GetActorLocation(), Where) < 4000.f) It->AddXP((int32)FMath::Min<int64>(MAX_int32, (int64)FMath::RoundToDouble(FlatXP(XPFracAtLevel, EnemyLevel, It->GetCharacterLevel()) * KillXPEventMult(*It))));
			}
			return;
		}

		const double Share = PartyShare(Takers.Num());
		for (ADLHeroCharacter* H : Takers)
		{
			const int64 XP = (int64)FMath::RoundToDouble(FlatXP(XPFracAtLevel, EnemyLevel, H->GetCharacterLevel()) * Share * KillXPEventMult(H));
			if (XP > 0) H->AddXP((int32)FMath::Min<int64>(MAX_int32, XP));
		}
	}

	void GrantFlatXPToPawns(const TArray<APawn*>& Players, int32 Level, float Units)
	{
		for (APawn* P : Players)
		{
			ADLHeroCharacter* H = Cast<ADLHeroCharacter>(P);
			if (!H || !H->HasAuthority() || H->IsDead()) continue;
			const int64 XP = FlatXP(Units, Level, H->GetCharacterLevel());
			if (XP > 0) H->AddXP((int32)FMath::Min<int64>(MAX_int32, XP));
		}
	}
}
