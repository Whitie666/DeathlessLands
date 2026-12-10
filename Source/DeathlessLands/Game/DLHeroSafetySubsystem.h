// Keeps heroes in the world (5 Dec 2026). Server / single player only.
//  - remembers each hero's last safe ground (walking on a walkable floor, area streamed in, not under the terrain)
//  - a hero that ends up under the terrain or below the kill line goes back to that spot (no fall damage)
//  - a hero falling over terrain that is not streamed in yet hangs in place until it loads
// Hero start and respawn grounding stays in ADLGameMode::HoldUntilGround (it now waits for streamed-in terrain).
// Console: dl.HeroSafety.Stats, dl.HeroSafety.Rescue (rescues every hero now, for tests).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLHeroSafetySubsystem.generated.h"

class ADLHeroCharacter;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Deathless Hero Safety"))
class DEATHLESSLANDS_API UDLHeroSafetySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLHeroSafetySettings* Get() { return GetDefault<UDLHeroSafetySettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Safety") bool bEnabled = true;
	/** Seconds between checks. */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (ClampMin = "0.1", Units = "s")) float CheckInterval_s = 0.5f;
	/** Below this height a hero is out of the world (the sea floor is about -55 m). The World Settings KillZ + 10 m wins if higher. */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (Units = "cm")) float UnderWorldZ_cm = -15000.f;
	/** Feet this far under the terrain surface (and not in a dungeon/secret place) count as under the world. */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (Units = "cm")) float UnderTerrainDepth_cm = 300.f;
	/** Checks in a row a hero must be under the terrain before the rescue (filters one-frame dips on steep slopes). */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (ClampMin = "1")) int32 UnderTerrainChecks = 2;
	/** Seconds between safe-spot updates while walking. */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (Units = "s")) float SafeSpotInterval_s = 1.f;
	/** Hold a falling hero in place while the terrain below is not streamed in yet. */
	UPROPERTY(Config, EditAnywhere, Category = "Safety") bool bHoldOverUnloadedTerrain = true;
	/** Seconds a hero may be held that way before the hold gives up (falls on). */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (Units = "s")) float MaxHold_s = 10.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLHeroSafetySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLHeroSafetySubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	/** Puts Hero back on its last safe ground (or the start town). Server. Returns false when nothing could be done. */
	bool RescueHero(ADLHeroCharacter* Hero, const TCHAR* Why);

	FString BuildStatsString() const;

private:
	struct FHeroState
	{
		FVector SafeSpot = FVector::ZeroVector;
		FRotator SafeRotation = FRotator::ZeroRotator;
		bool bHasSafeSpot = false;
		double SafeSpotTime = -1000.0;
		int32 UnderTerrainCount = 0;
		bool bHeld = false;
		bool bHoldUsed = false;
		double HeldSince = 0.0;
	};

	void CheckHero(ADLHeroCharacter* Hero, FHeroState& State, double Now);
	/** Height of the terrain (landscape) above Location, if Location is under it. */
	bool IsUnderTerrain(const FVector& Feet, float& OutTerrainZ) const;
	float GetKillLineZ() const;

	TMap<TWeakObjectPtr<ADLHeroCharacter>, FHeroState> Heroes;
	float CheckTimer = 0.f;
	int32 NumRescues = 0;
	int32 NumHolds = 0;
};
