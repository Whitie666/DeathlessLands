#include "Social/DLInstanceStateSubsystem.h"
#include "Breach/DLBreachPortal.h"
#include "World/DLWorldSubsystem.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

namespace DLInstanceStatePrivate
{
	UAbilitySystemComponent* DLInstanceStateASCOf(const AActor* Actor)
	{
		if (!Actor) { return nullptr; }
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor)) { return ASC; }
		if (const APawn* P = Cast<APawn>(Actor))
		{
			return P->GetPlayerState() ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(P->GetPlayerState()) : nullptr;
		}
		if (const AController* C = Cast<AController>(Actor))
		{
			if (C->GetPawn()) { return DLInstanceStateASCOf(C->GetPawn()); }
			return C->PlayerState ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(C->PlayerState) : nullptr;
		}
		if (const APlayerState* PS = Cast<APlayerState>(Actor))
		{
			return PS->GetPawn() ? DLInstanceStateASCOf(PS->GetPawn()) : nullptr;
		}
		return nullptr;
	}
}

FGameplayTag UDLInstanceStateSubsystem::GetInInstanceTag()
{
	// Registered in Config/Tags/DLSocial.ini; ErrorIfNotFound = false so a missing ini line only disables the feature.
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.InInstance"), false);
	return Tag;
}

bool UDLInstanceStateSubsystem::IsInInstance(const AActor* Hero)
{
	const UAbilitySystemComponent* ASC = DLInstanceStatePrivate::DLInstanceStateASCOf(Hero);
	const FGameplayTag Tag = GetInInstanceTag();
	return ASC && Tag.IsValid() && ASC->HasMatchingGameplayTag(Tag);
}

void UDLInstanceStateSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client) { return; }
	InWorld.GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateUObject(this, &UDLInstanceStateSubsystem::ServerTick), 0.5f, true);
}

void UDLInstanceStateSubsystem::Deinitialize()
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(TickTimer); }
	Tagged.Reset();
	Super::Deinitialize();
}

bool UDLInstanceStateSubsystem::IsPawnInInstance(const APawn* Pawn) const
{
	if (!Pawn) { return false; }
	const FVector Where = Pawn->GetActorLocation();
	if (const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(Pawn))
	{
		float SurfaceZ = 0.f;
		if (WorldRules->FindUndergroundPlaceAt(Where) && WorldRules->FindGround(FVector2D(Where), SurfaceZ) && Where.Z < SurfaceZ - DungeonDepthCm)
		{
			return true;
		}
	}
	return false;
}

void UDLInstanceStateSubsystem::ServerTick()
{
	UWorld* World = GetWorld();
	const FGameplayTag Tag = GetInInstanceTag();
	if (!World || !Tag.IsValid()) { return; }

	// Breach interiors: the portal keeps its own list (covers deaths, revives and other ways in).
	TSet<const APawn*> InBreach;
	for (TActorIterator<ADLBreachPortal> It(World); It; ++It)
	{
		for (APawn* P : It->GetPlayersInside()) { InBreach.Add(P); }
	}

	TSet<TWeakObjectPtr<UAbilitySystemComponent>> Want;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn) { continue; }
		if (InBreach.Contains(Pawn) || IsPawnInInstance(Pawn))
		{
			if (UAbilitySystemComponent* ASC = DLInstanceStatePrivate::DLInstanceStateASCOf(Pawn)) { Want.Add(ASC); }
		}
	}

	for (const TWeakObjectPtr<UAbilitySystemComponent>& W : Tagged)
	{
		UAbilitySystemComponent* ASC = W.Get();
		if (ASC && !Want.Contains(W) && ASC->HasMatchingGameplayTag(Tag))
		{
			ASC->RemoveLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
	for (const TWeakObjectPtr<UAbilitySystemComponent>& W : Want)
	{
		UAbilitySystemComponent* ASC = W.Get();
		if (ASC && !Tagged.Contains(W) && !ASC->HasMatchingGameplayTag(Tag))
		{
			ASC->AddLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
	Tagged = MoveTemp(Want);
}
