#include "Quests/DLQuestNPCComponent.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Voiceover/DLVoiceoverSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

UDLQuestNPCComponent::UDLQuestNPCComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.5f;   // bark proximity only, client side
}

void UDLQuestNPCComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->RegisterNPC(this);
	// Barks are cosmetic: clients (and listen-server hosts) only. A dedicated server never ticks this.
	SetComponentTickEnabled(!bIsBoard && BarkRange_m > 0.f && GetNetMode() != NM_DedicatedServer);
	NextBarkTime = FMath::FRandRange(0.0, 10.0);
}

void UDLQuestNPCComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->UnregisterNPC(this);
	Super::EndPlay(EndPlayReason);
}

FText UDLQuestNPCComponent::GetDisplayName() const
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	return DB ? DB->GetNPCName(NPCId) : FText::FromName(NPCId);
}

FDLNPCMarkerState UDLQuestNPCComponent::GetMarkerStateForLocalHero() const
{
	const UDLQuestComponent* Q = UDLQuestComponent::GetLocal(this);
	return Q ? Q->GetMarkerForNPC(NPCId) : FDLNPCMarkerState();
}

FText UDLQuestNPCComponent::PickBark() const
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB) return FText::GetEmpty();

	// While the local hero is on one of this NPC's quests, prefer that quest's Progress barks.
	TArray<const FDLDialogueRow*> Pool;
	if (const UDLQuestComponent* Q = UDLQuestComponent::GetLocal(this))
	{
		for (const FDLQuestProgress& P : Q->GetActiveQuests())
		{
			for (const FDLDialogueRow* Row : DB->GetDialogue(P.QuestId, TEXT("Progress")))
			{
				if (Row->NPC == NPCId) Pool.Add(Row);
			}
		}
	}
	if (Pool.Num() == 0)
	{
		for (const FDLDialogueRow* Row : DB->GetAmbient(NPCId))
		{
			if (Row->Kind == EDLDialogueKind::Bark || Row->Kind == EDLDialogueKind::Line) Pool.Add(Row);
		}
	}
	if (Pool.Num() == 0) return FText::GetEmpty();

	const FDLDialogueRow* Row = Pool[FMath::RandHelper(Pool.Num())];
	TArray<FString> Alts;
	Row->Text.ToString().ParseIntoArray(Alts, TEXT(" | "), true);
	return Alts.Num() ? DLLoc::T(Alts[FMath::RandHelper(Alts.Num())]) : DLLoc::T(Row->Text);   // localization_sk
}

void UDLQuestNPCComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const APawn* Hero = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Hero || !GetOwner()) return;

	const bool bNear = FVector::DistSquared(Hero->GetActorLocation(), GetOwner()->GetActorLocation()) <= FMath::Square(BarkRange_m * 100.f);
	const double Now = GetWorld()->GetTimeSeconds();
	if (bNear && !bLocalHeroWasNear && Now >= NextBarkTime)
	{
		const FText Line = PickBark();
		if (!Line.IsEmpty())
		{
			OnBark.Broadcast(Line);
			if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(this)) VO->PlayBark(NPCId, Line, GetOwner());
			NextBarkTime = Now + BarkCooldownSeconds;
		}
	}
	bLocalHeroWasNear = bNear;
}
