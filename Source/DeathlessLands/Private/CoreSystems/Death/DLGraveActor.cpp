#include "CoreSystems/Death/DLGraveActor.h"
#include "CoreSystems/Death/DLGraveInventory.h"
#include "CoreSystems/DLCoreSystemsSettings.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

ADLGraveActor::ADLGraveActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetUpdateFrequency(2.f);
	SetNetCullDistanceSquared(FMath::Square(15000.f)); // visible from 150 m

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Mesh->SetCanEverAffectNavigation(false);
}

void ADLGraveActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLGraveActor, HeroName);
	DOREPLIFETIME(ADLGraveActor, ItemCount);
	DOREPLIFETIME(ADLGraveActor, Gold);
	DOREPLIFETIME(ADLGraveActor, ExpireServerTime);
	DOREPLIFETIME(ADLGraveActor, ClaimedBy);
	DOREPLIFETIME(ADLGraveActor, DeadOwner);
}

void ADLGraveActor::InitGrave(TArray<FInstancedStruct>&& InItems, int64 InGold, const FString& InHeroName, float LootWindowSeconds, APlayerState* InDeadOwner)
{
	check(HasAuthority());
	DeadOwner = InDeadOwner;
	Items = MoveTemp(InItems);
	ItemCount = Items.Num();
	Gold = InGold;
	HeroName = InHeroName;

	const AGameStateBase* GS = GetWorld()->GetGameState();
	ExpireServerTime = (GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds()) + LootWindowSeconds;
	GetWorldTimerManager().SetTimer(ExpireTimer, this, &ADLGraveActor::Crumble, LootWindowSeconds, false);
}

float ADLGraveActor::GetSecondsLeft() const
{
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : 0.f;
	return FMath::Max(0.f, ExpireServerTime - Now);
}

bool ADLGraveActor::CanBeLootedBy(const APawn* Looter) const
{
	if (!Looter) return false;
	// After permadeath nothing carries over: the dead player's next hero (same PlayerState) cannot loot this grave.
	if (DeadOwner && DeadOwner == Looter->GetPlayerState()) return false;
	if (ClaimedBy && ClaimedBy != Looter->GetPlayerState()) return false;
	const float Range = UDLCoreSystemsSettings::Get()->GraveLootRange;
	return FVector::DistSquared(Looter->GetActorLocation(), GetActorLocation()) <= FMath::Square(Range);
}

bool ADLGraveActor::TryLoot(APawn* Looter, IDLGraveInventory& LooterInventory)
{
	if (!HasAuthority() || bCrumbled || !CanBeLootedBy(Looter)) return false;

	if (!ClaimedBy)
	{
		ClaimedBy = Looter->GetPlayerState();
		OnRep_ClaimedBy(); // server-side broadcast
	}

	bool bMovedAny = false;
	if (Gold > 0)
	{
		LooterInventory.GiveGoldFromGrave(Gold);
		Gold = 0;
		bMovedAny = true;
	}

	for (int32 i = Items.Num() - 1; i >= 0; --i)
	{
		if (LooterInventory.GiveItemFromGrave(Items[i]))
		{
			Items.RemoveAtSwap(i, 1, EAllowShrinking::No);
			bMovedAny = true;
		}
	}
	ItemCount = Items.Num();

	if (ItemCount == 0 && Gold == 0)
	{
		Crumble();
	}
	return bMovedAny;
}

void ADLGraveActor::OnRep_ClaimedBy()
{
	OnClaimed.Broadcast(ClaimedBy);
}

void ADLGraveActor::Crumble()
{
	if (!HasAuthority() || bCrumbled || IsActorBeingDestroyed()) return;
	bCrumbled = true;
	GetWorldTimerManager().ClearTimer(ExpireTimer);
	MulticastCrumble();
	Items.Empty();         // anything left is lost
	SetLifeSpan(1.5f);     // let the crumble effect replicate and play
}

void ADLGraveActor::MulticastCrumble_Implementation()
{
	BP_OnCrumble();
}

void ADLGraveActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(ExpireTimer);
	Items.Empty();
	Super::EndPlay(EndPlayReason);
}
