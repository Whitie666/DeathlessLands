#include "Quests/DLSparringSubsystem.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/QuestTypes.h"
#include "Characters/DLEnemyCharacter.h"
#include "Characters/DLHeroCharacter.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

namespace
{
	const FName NAME_Duel(TEXT("Duel"));
	const FName NAME_APDuel(TEXT("AP_Duel"));
}

UDLSparringSubsystem* UDLSparringSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLSparringSubsystem>() : nullptr;
}

bool UDLSparringSubsystem::HasDuelObjective(APawn* HeroPawn, FName Target) const
{
	const UDLQuestComponent* Quests = UDLQuestComponent::FindFor(HeroPawn);
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!Quests || !DB) { return false; }
	for (const FDLQuestProgress& P : Quests->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) { continue; }
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (O && O->Type == NAME_Duel && O->Target == Target) { return true; }
	}
	return false;
}

bool UDLSparringSubsystem::IsSparringPartner(const AActor* Actor) const
{
	return Actor && Matches.ContainsByPredicate([Actor](const FMatch& M) { return M.Partner.Get() == Actor; });
}

void UDLSparringSubsystem::TryStartFromTalk(APawn* HeroPawn, FName NPCId, AActor* NPCActor, const FText& NPCName)
{
	UWorld* World = GetWorld();
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(HeroPawn);
	if (!World || World->GetNetMode() == NM_Client || !Hero || !NPCActor || NPCId.IsNone()) { return; }
	if (Hero->IsDead() || Hero->IsDowned()) { return; }
	if (Matches.ContainsByPredicate([Hero](const FMatch& M) { return M.Hero.Get() == Hero; })) { return; }
	if (!HasDuelObjective(Hero, NPCId)) { return; }

	// The partner steps out between the NPC and the hero, facing the hero.
	const FVector NPCLoc = NPCActor->GetActorLocation();
	const FVector ToHero = (Hero->GetActorLocation() - NPCLoc).GetSafeNormal2D();
	const FVector Loc = NPCLoc + ToHero * 250.f + FVector(0.f, 0.f, 20.f);
	const FTransform Xf(ToHero.Rotation(), Loc);
	ADLEnemyCharacter* Partner = World->SpawnActorDeferred<ADLEnemyCharacter>(ADLEnemyCharacter::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Partner) { return; }
	Partner->InitEnemy(EDLEnemyRank::Elite, FMath::Max(1, Hero->GetCharacterLevel()));
	Partner->ForceLookByName(PartnerLook);
	Partner->SetEnemyName(FString::Printf(TEXT("%s (sparring)"), *(NPCName.IsEmpty() ? NPCId.ToString() : NPCName.ToString())));
	FDLEnemySetup Setup;
	Setup.bAggressive = false;   // fights only the hero it was called for
	Setup.FacingYaw = ToHero.Rotation().Yaw;
	Partner->InitBehavior(Setup);
	Partner->Tags.Add(TEXT("Sparring"));
	Partner->FinishSpawning(Xf);
	Partner->EngageTarget(Hero, false);

	FMatch& M = Matches.AddDefaulted_GetRef();
	M.Hero = Hero;
	M.HeroPS = Hero->GetPlayerState();
	M.Partner = Partner;
	M.NPCId = NPCId;
	M.Origin = NPCLoc;
	M.EndsAt = World->GetTimeSeconds() + MaxMatchSeconds;
	if (!World->GetTimerManager().IsTimerActive(CheckTimer))
	{
		World->GetTimerManager().SetTimer(CheckTimer, FTimerDelegate::CreateUObject(this, &ThisClass::CheckMatches), 1.f, true);
	}
	UE_LOG(LogTemp, Log, TEXT("DLSparring: %s vs %s's partner (level %d)"), *GetNameSafe(Hero), *NPCId.ToString(), Partner->GetCharacterLevel());
}

bool UDLSparringSubsystem::HandleSparringDamage(AActor* Victim, AActor* Instigator, float NewHealth)
{
	UDLSparringSubsystem* S = Victim ? Get(Victim) : nullptr;
	return S && S->HandleDamage(Victim, Instigator, NewHealth);
}

bool UDLSparringSubsystem::HandleDamage(AActor* Victim, AActor* Instigator, float NewHealth)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || NewHealth > 1.f) { return false; }
	APlayerState* IPS = UDLQuestEvents::ResolveHero(Instigator);

	for (int32 i = 0; i < Matches.Num(); ++i)
	{
		FMatch& M = Matches[i];
		if (M.Partner.Get() == Victim)
		{
			// The partner never dies; the hero who called it wins, anyone else's hit just stops at 1 HP.
			if (IPS && IPS == M.HeroPS.Get()) { EndMatch(i, true); }
			return true;
		}
		if (M.Hero.Get() == Victim && Instigator == M.Partner.Get())
		{
			EndMatch(i, false);
			return true;
		}
	}

	// Duel-profile enemies (Mob_KappaSumo): bringing one to 1 HP is the duel; the hit then counts normally.
	if (IPS)
	{
		if (const UDLEnemyBrainComponent* Brain = Victim->FindComponentByClass<UDLEnemyBrainComponent>())
		{
			if (Brain->GetSpawnInit().AggroProfile == NAME_APDuel)
			{
				UDLQuestEvents::ReportEvent(IPS, NAME_Duel, Brain->GetSpawnInit().EnemyId, 1);
			}
		}
	}
	return false;
}

void UDLSparringSubsystem::EndMatch(int32 Index, bool bHeroWon)
{
	if (!Matches.IsValidIndex(Index)) { return; }
	const FMatch M = Matches[Index];
	Matches.RemoveAt(Index);
	if (APlayerState* PS = M.HeroPS.Get())
	{
		if (bHeroWon || LossCountsNPCs.Contains(M.NPCId))
		{
			UDLQuestEvents::ReportEvent(PS, NAME_Duel, M.NPCId, 1);
		}
	}
	if (ADLEnemyCharacter* Partner = M.Partner.Get())
	{
		Partner->SetActorEnableCollision(false);
		Partner->SetActorHiddenInGame(true);
		Partner->SetLifeSpan(0.2f);
	}
	UE_LOG(LogTemp, Log, TEXT("DLSparring: %s %s against %s"), *GetNameSafe(M.Hero.Get()), bHeroWon ? TEXT("won") : TEXT("lost"), *M.NPCId.ToString());
}

void UDLSparringSubsystem::CheckMatches()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	const double Now = World->GetTimeSeconds();
	const float MaxDistSq = FMath::Square(MaxDistance_m * 100.f);
	for (int32 i = Matches.Num() - 1; i >= 0; --i)
	{
		const FMatch& M = Matches[i];
		const APawn* Hero = M.Hero.Get();
		const ADLHeroCharacter* DLHero = Cast<ADLHeroCharacter>(Hero);
		const bool bGone = !Hero || !M.Partner.IsValid() || (DLHero && (DLHero->IsDead() || DLHero->IsDowned()));
		if (bGone || Now > M.EndsAt || FVector::DistSquared(Hero->GetActorLocation(), M.Origin) > MaxDistSq)
		{
			if (ADLEnemyCharacter* Partner = M.Partner.Get()) { Partner->SetLifeSpan(0.2f); }
			Matches.RemoveAt(i);   // no result: walked away, timed out or something else downed the hero
		}
	}
	if (Matches.Num() == 0) { World->GetTimerManager().ClearTimer(CheckTimer); }
}
