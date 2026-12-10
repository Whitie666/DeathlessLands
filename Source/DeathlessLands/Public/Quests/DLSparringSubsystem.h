// Sparring NPCs (Whitie 5 Dec, "fix all": NPC duel objectives become sparring NPCs).
// A Duel objective whose target is a quest NPC (NPC_MasterYun, NPC_PitFighter) starts a sparring match when the hero
// talks to that NPC: a sparring partner (prototype enemy, the hero's level, the NPC's name) steps out next to the NPC and
// fights only that hero. Nobody dies: the partner and the hero both stop at 1 HP. Partner at 1 HP = win (the Duel
// objective counts), hero at 1 HP = loss (counts only for NPCs in LossCountsNPCs, e.g. Master Yun "win or lose completes").
// Enemies with the AP_Duel aggro profile (Mob_KappaSumo) credit Duel <EnemyId> when a hero brings them to 1 HP.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/TimerHandle.h"
#include "DLSparringSubsystem.generated.h"

class ADLEnemyCharacter;
class APlayerState;

UCLASS()
class DEATHLESSLANDS_API UDLSparringSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLSparringSubsystem* Get(const UObject* WorldContext);

	/** Server, from Server_BeginTalk: starts a match if the hero's current objective is Duel <NPCId>. */
	void TryStartFromTalk(APawn* HeroPawn, FName NPCId, AActor* NPCActor, const FText& NPCName);

	/** Server, from UDLAttributeSet before the duel hook. True = keep the victim at 1 HP and skip the death component. */
	static bool HandleSparringDamage(AActor* Victim, AActor* Instigator, float NewHealth);

	bool IsSparringPartner(const AActor* Actor) const;

	/** Model for the partner (ADLEnemyCharacter look name). */
	FString PartnerLook = TEXT("Dawn minion");
	/** A match ends without result after this long, or when the hero walks this far from the NPC. */
	float MaxMatchSeconds = 150.f;
	float MaxDistance_m = 40.f;
	/** Duel objectives these NPCs give count on a loss too. */
	TSet<FName> LossCountsNPCs = { TEXT("NPC_MasterYun") };

private:
	struct FMatch
	{
		TWeakObjectPtr<APawn> Hero;
		TWeakObjectPtr<APlayerState> HeroPS;
		TWeakObjectPtr<ADLEnemyCharacter> Partner;
		FName NPCId;
		FVector Origin = FVector::ZeroVector;
		double EndsAt = 0.0;
	};
	TArray<FMatch> Matches;
	FTimerHandle CheckTimer;

	bool HasDuelObjective(APawn* HeroPawn, FName Target) const;
	void EndMatch(int32 Index, bool bHeroWon);
	void CheckMatches();
	bool HandleDamage(AActor* Victim, AActor* Instigator, float NewHealth);
};
