// DeathlessLands - R5 group 5: server rules that report the quest objectives nothing else reported, and the
// dungeon / raid lockout gate (so the Dungeon Reset Scroll has something to reset).
//
//   Dungeon / raid clear  A Boss-rank kill inside a dungeon area (or a kill of its DungeonFinalBosses entry) ->
//                         ReportGroupEvent(Killer, "ClearDungeon" / "ClearRaid", DungeonId) and StartLockout for the
//                         heroes in the area. Areas = every ClearDungeon / ClearRaid quest step with a Location (+ ini).
//   Lockout gate          A locked-out hero inside a dungeon area is put back where they stood outside it.
//   Camp Break            Chief dead + BreakKillFraction (80%) of DT_EnemySettlements.Population killed inside the camp
//                         -> ReportGroupEvent(Killer, "Break", SettlementId). The POI interact stays as a fallback.
//   Escort / Chase / Avoid / Catch / Herd   checked once a second per hero while such a step is current.
//   Emote                 key T (UDLQuestControlsComponent) -> HandleEmote.
//   LandingRoll           UDLFallDamageComponent::OnLandingRoll on the server.
// Server only; the subsystem exists on clients but does nothing there.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Traversal/DLFallDamageComponent.h"
#include "DLQuestRulesSubsystem.generated.h"

class APlayerState;
class APawn;

/** One per hero pawn: forwards the fall component's landing roll to the quests (dynamic delegates need a UObject). */
UCLASS()
class DEATHLESSLANDS_API UDLQuestRollListener : public UObject
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<APlayerState> Hero;
	UFUNCTION() void HandleLandingRoll(const FDLFallResult& Result);
};

UCLASS()
class DEATHLESSLANDS_API UDLQuestRulesSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLQuestRulesSubsystem* Get(const UObject* WorldContext);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Server: every hero kill (UDLQuestEvents::ReportKill). Camps, Chase/Avoid and (unless already done) dungeon clears. */
	void NotifyKill(APlayerState* Killer, const FDLQuestKillInfo& Kill, bool bDungeonAlreadyNotified = false);
	/** Server: dungeon / raid clear part of NotifyKill. ReportKill calls it before the kill fan-out (campaign_place). */
	void NotifyDungeonKill(APlayerState* Killer, const FDLQuestKillInfo& Kill);
	/** Server: the hero pressed the emote key. Credits the current Emote steps whose place is near. Returns true if any. */
	bool HandleEmote(APlayerState* Hero);

	/** The dungeon / raid area at a location (server + client once built), or None. */
	UFUNCTION(BlueprintPure, Category = "Quest Rules") FName FindDungeonAt(FVector Location) const;
	UFUNCTION(BlueprintPure, Category = "Quest Rules") bool IsRaidId(FName DungeonId) const;
	/** Server: report the clear and start the lockouts (also the console command DL.Quest.ClearDungeon). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest Rules") void ClearDungeon(FName DungeonId, APlayerState* Killer);

private:
	struct FDungeonArea
	{
		FName Id;
		FVector Center = FVector::ZeroVector;
		float RadiusCm = 0.f;
		bool bRaid = false;
		bool bNoLockout = false;
	};
	struct FCampState
	{
		FName Id;
		FVector2D Centre = FVector2D::ZeroVector;
		float RadiusCm = 0.f;
		int32 Population = 1;
		int32 Elites = 0;
		FString Chief;
		float MemorySeconds = 600.f;
		int32 Kills = 0;
		bool bChiefDead = false;
		double LastKill = -1.0e9;
		double BrokenUntil = -1.0;
	};
	struct FStepTrack
	{
		FName StepKey;          // QuestId#Step
		float Seconds = 0.f;
		float FallbackSeconds = 0.f;
		bool bFailed = false;   // Avoid: the hero harmed the target
		TSet<TWeakObjectPtr<AActor>> Touched;
	};
	struct FHeroTrack
	{
		TMap<FName, FStepTrack> Steps;   // by QuestId
		FVector LastOutside = FVector::ZeroVector;
		bool bHasOutside = false;
		FName InsideDungeon;
		double NextGateMessage = 0.0;
		double LastEmote = -100.0;
		TWeakObjectPtr<APawn> RollPawn;
	};

	void BuildDungeons();
	void BuildCamps();
	void ServerTick();
	void TickHero(APlayerState* PS, FHeroTrack& Track, double Now);
	bool IsInsideArea(const FDungeonArea& A, const FVector& Loc) const;
	const FDungeonArea* FindArea(const FVector& Loc) const;
	const FDungeonArea* FindAreaById(FName Id) const;
	bool ResolvePlace(FName Id, FVector& OutAt, float& OutRadiusCm) const;
	FStepTrack& StepFor(FHeroTrack& Track, const FDLQuestProgress& P);
	static void TellHero(APlayerState* PS, const FString& Text, const FLinearColor& Colour);

	TArray<FDungeonArea> Dungeons;
	bool bDungeonsBuilt = false;
	TArray<FCampState> Camps;
	bool bCampsBuilt = false;
	TMap<TWeakObjectPtr<APlayerState>, FHeroTrack> Heroes;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLQuestRollListener>> RollListeners;
	FTimerHandle TickHandle;
};
