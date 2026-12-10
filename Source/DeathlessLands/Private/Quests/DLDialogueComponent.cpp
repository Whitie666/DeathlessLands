#include "Quests/DLDialogueComponent.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestPOIComponent.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLWaystone.h"
#include "Quests/DLSparringSubsystem.h"
#include "Characters/DLHeroCharacter.h"
#include "Game/DLMenuGameMode.h"
#include "Quests/DLQuestWidgets.h"
#include "UI/Royal/DLRoyalWidgets.h"   // map_journal: journal on the Royal window stack
#include "Engine/LocalPlayer.h"
#include "Blueprint/UserWidget.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

namespace
{
	const FName NAME_Hero(TEXT("Hero"));

	/** Interact reach for a quest prop: talk range, or the prop's own radius up to 10 m. */
	float DLDialogueQuestPropRange(const UDLQuestPOIComponent* POI)
	{
		const float Talk = UDLQuestSettings::Get()->TalkRange_m * 100.f;
		return POI ? FMath::Max(Talk, FMath::Min(POI->GetRadius_cm(), 1000.f)) : Talk;
	}

	FName StageName(EDLDialogueStage Stage)
	{
		switch (Stage)
		{
		case EDLDialogueStage::Offer: return TEXT("Offer");
		case EDLDialogueStage::Progress: return TEXT("Progress");
		case EDLDialogueStage::Complete: return TEXT("Complete");
		default: return TEXT("Ambient");
		}
	}
}

UDLDialogueComponent::UDLDialogueComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLDialogueComponent* UDLDialogueComponent::GetLocal(const UObject* WorldContext)
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(WorldContext, 0);
	return PC ? PC->FindComponentByClass<UDLDialogueComponent>() : nullptr;
}

void UDLDialogueComponent::BeginPlay()
{
	Super::BeginPlay();
	CreateQuestWidgets();
}

void UDLDialogueComponent::CreateQuestWidgets()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	UWorld* World = GetWorld();
	if (!PC || !PC->IsLocalController() || !World || IsRunningDedicatedServer()) return;
	if (Cast<ADLMenuGameMode>(World->GetAuthGameMode())) return; // main menu: no quest UI
	if (!PC->GetLocalPlayer())
	{
		// Client: the controller can begin play before its LocalPlayer is assigned.
		World->GetTimerManager().SetTimer(QuestWidgetTimer, this, &UDLDialogueComponent::CreateQuestWidgets, 0.5f, false);
		return;
	}
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	auto Make = [PC](const TSoftClassPtr<UUserWidget>& Soft, int32 ZOrder, ESlateVisibility StartVisibility) -> UUserWidget*
	{
		if (Soft.IsNull()) return nullptr;
		const TSubclassOf<UUserWidget> Cls = Soft.LoadSynchronous();
		UUserWidget* W = Cls ? CreateWidget<UUserWidget>(PC, Cls) : nullptr;
		if (!W) return nullptr;
		W->AddToViewport(ZOrder);
		W->SetVisibility(StartVisibility);
		return W;
	};
	// The dialogue shows itself when a conversation opens (UDLDialogueWidgetBase::HandleOpened); toasts never take clicks.
	if (!DialogueWidget) DialogueWidget = Make(S->DialogueWidgetClass, 20, ESlateVisibility::Collapsed);
	if (!JournalWidget) JournalWidget = Make(S->JournalWidgetClass, 15, ESlateVisibility::Collapsed);
	// Toast fix 7 Dec: the toast layout is a full-fill box, so give it a top-centre band instead of the whole screen
	// and start it collapsed (UDLDiscoveryToastWidgetBase shows it per toast). It was covering the game in purple.
	if (!ToastWidget)
	{
		ToastWidget = Make(S->ToastWidgetClass, 30, ESlateVisibility::Collapsed);
		if (ToastWidget)
		{
			ToastWidget->SetAnchorsInViewport(FAnchors(0.5f, 0.f));
			ToastWidget->SetAlignmentInViewport(FVector2D(0.5, 0.0));
			ToastWidget->SetPositionInViewport(FVector2D(0.0, 150.0), /*bRemoveDPIScale*/ false);
			ToastWidget->SetDesiredSizeInViewport(FVector2D(620.0, 44.0));
		}
	}
}

void UDLDialogueComponent::ToggleQuestJournal()
{
	if (!JournalWidget) return;
	// map_journal: open on the Royal window stack so the cursor shows (list and buttons are clickable) and Escape closes it.
	const APlayerController* OwnerPC = Cast<APlayerController>(GetOwner());
	const ULocalPlayer* LP = OwnerPC ? OwnerPC->GetLocalPlayer() : nullptr;
	if (UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr)
	{
		if (RW->IsRoyalUIActive())
		{
			const bool bShowRoyal = !RW->IsWindowShown(JournalWidget);
			RW->ShowExternal(JournalWidget, bShowRoyal);
			if (bShowRoyal)
			{
				if (UDLQuestJournalWidgetBase* Journal = Cast<UDLQuestJournalWidgetBase>(JournalWidget)) Journal->Refresh();
			}
			return;
		}
	}
	const bool bShow = !JournalWidget->IsVisible();
	JournalWidget->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (bShow)
	{
		if (UDLQuestJournalWidgetBase* Journal = Cast<UDLQuestJournalWidgetBase>(JournalWidget)) Journal->Refresh();
	}
}

void UDLDialogueComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(QuestWidgetTimer);
	for (UUserWidget* W : { DialogueWidget.Get(), JournalWidget.Get(), ToastWidget.Get() })
	{
		if (W) W->RemoveFromParent();
	}
	DialogueWidget = nullptr;
	JournalWidget = nullptr;
	ToastWidget = nullptr;
	SessionNPC.Reset();
	Super::EndPlay(EndPlayReason);
}

UDLQuestComponent* UDLDialogueComponent::GetQuests() const
{
	return UDLQuestComponent::FindFor(GetOwner());
}

bool UDLDialogueComponent::IsNPCInRange(const AActor* NPCActor) const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn || !NPCActor) return false;
	const float Range = UDLQuestSettings::Get()->TalkRange_m * 100.f + 150.f;   // small grace for latency
	return FVector::DistSquared(Pawn->GetActorLocation(), NPCActor->GetActorLocation()) <= FMath::Square(Range);
}

// ---------------------------------------------------------------------------------------------
// Client requests
// ---------------------------------------------------------------------------------------------

void UDLDialogueComponent::RequestTalk(AActor* NPCActor, FName PreferredQuest)
{
	if (!NPCActor) return;
	LastRequestedNPC = NPCActor;
	bTextFallbackOffer = false;
	Server_BeginTalk(NPCActor, PreferredQuest);
}

bool UDLDialogueComponent::TryInteractNearestQuestTarget()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	if (!Pawn || !W) return false;
	const FVector Loc = Pawn->GetActorLocation();
	const float TalkRange = UDLQuestSettings::Get()->TalkRange_m * 100.f;

	// 1) Quest NPCs and town boards.
	AActor* BestNPC = nullptr;
	double BestDistSq = FMath::Square((double)TalkRange);
	TArray<UDLQuestNPCComponent*> NPCs;
	W->GetAllNPCs(NPCs);
	for (const UDLQuestNPCComponent* N : NPCs)
	{
		AActor* A = N ? N->GetOwner() : nullptr;
		if (!A) continue;
		const double DistSq = FVector::DistSquared(A->GetActorLocation(), Loc);
		if (DistSq <= BestDistSq) { BestDistSq = DistSq; BestNPC = A; }
	}
	if (BestNPC)
	{
		// Text fallback (no dialogue widget): the second press at the same NPC accepts the offered quest.
		if (bOpen && bTextFallbackOffer && TextFallbackNPC.Get() == BestNPC)
		{
			bTextFallbackOffer = false;
			Accept();
			return true;
		}
		RequestTalk(BestNPC);
		return true;
	}

	// 2) A Waystone the hero has not attuned yet.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ADLWaystone> It(World); It; ++It)
		{
			ADLWaystone* Stone = *It;
			if (Stone && !Stone->IsAttunedForLocalHero() && FVector::DistSquared(Stone->GetActorLocation(), Loc) <= FMath::Square((double)TalkRange))
			{
				Server_InteractQuestObject(Stone);
				return true;
			}
		}
	}

	// 3) The nearest quest prop the hero has an objective on (Interact, Break, Place, Deliver, Search ...).
	const UDLQuestPOIComponent* BestPOI = nullptr;
	double BestPOIDistSq = TNumericLimits<double>::Max();
	TArray<UDLQuestPOIComponent*> POIs;
	W->GetAllPOIs(POIs);
	for (const UDLQuestPOIComponent* POI : POIs)
	{
		if (!POI || !POI->GetOwner() || !POI->IsObjectiveForLocalHero()) continue;
		const double DistSq = FVector::DistSquared(POI->GetComponentLocation(), Loc);
		if (DistSq <= FMath::Square((double)DLDialogueQuestPropRange(POI)) && DistSq < BestPOIDistSq)
		{
			BestPOIDistSq = DistSq;
			BestPOI = POI;
		}
	}
	if (BestPOI)
	{
		Server_InteractQuestObject(BestPOI->GetOwner());
		return true;
	}
	return false;
}

void UDLDialogueComponent::Server_InteractQuestObject_Implementation(AActor* Target)
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
	if (!Target || !Pawn || !PS) return;
	if (const ADLCharacterBase* HeroChar = Cast<ADLCharacterBase>(Pawn); HeroChar && (HeroChar->IsDead() || HeroChar->IsDowned())) return;
	const float Grace = 150.f;   // latency

	if (ADLWaystone* Stone = Cast<ADLWaystone>(Target))
	{
		const float Range = UDLQuestSettings::Get()->TalkRange_m * 100.f + Grace;
		if (FVector::DistSquared(Stone->GetActorLocation(), Pawn->GetActorLocation()) <= FMath::Square(Range)) Stone->Use(PS);
		return;
	}
	// Never trust the client's pick: the prop must carry a quest POI and be in reach of the server's pawn.
	TArray<UDLQuestPOIComponent*> TargetPOIs;
	Target->GetComponents<UDLQuestPOIComponent>(TargetPOIs);
	for (UDLQuestPOIComponent* POI : TargetPOIs)
	{
		if (POI && FVector::DistSquared(POI->GetComponentLocation(), Pawn->GetActorLocation()) <= FMath::Square(DLDialogueQuestPropRange(POI) + Grace))
		{
			POI->ReportInteract(PS);
			// Searching a prop (loot pile, rookery ...) is using it: server-checked here, no longer client-trusted.
			static const FName QuestSearchType(TEXT("Search"));
			if (POI->ObjectiveType != QuestSearchType) UDLQuestEvents::ReportEvent(PS, QuestSearchType, POI->Id);
			return;
		}
	}
}

void UDLDialogueComponent::Server_BeginTalk_Implementation(AActor* NPCActor, FName PreferredQuest)
{
	const UDLQuestNPCComponent* NPC = NPCActor ? NPCActor->FindComponentByClass<UDLQuestNPCComponent>() : nullptr;
	UDLQuestComponent* Quests = GetQuests();
	if (!NPC || !Quests || !IsNPCInRange(NPCActor)) return;

	SessionNPC = NPCActor;
	PendingBranch.Reset();
	SessionView = BuildView(Quests, NPC->NPCId, PreferredQuest);
	Client_OpenDialogue(SessionView);

	// Talking is the objective: credit it now (closing early still counts). If it was the last step, the quest completes.
	Quests->NotifyTalkedTo(NPC->NPCId, NPCActor);   // HF1: the actor, so 'talk to 5' needs 5 different NPCs

	// A Duel objective against this NPC: its sparring partner steps out (UDLSparringSubsystem).
	if (UDLSparringSubsystem* Sparring = UDLSparringSubsystem::Get(this))
	{
		const APlayerController* PC = Cast<APlayerController>(GetOwner());
		Sparring->TryStartFromTalk(PC ? PC->GetPawn() : nullptr, NPC->NPCId, NPCActor, NPC->GetDisplayName());
	}
}

FDLDialogueView UDLDialogueComponent::BuildView(UDLQuestComponent* Quests, FName NPCId, FName PreferredQuest) const
{
	FDLDialogueView V;
	V.NPCId = NPCId;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB || !Quests) return V;

	TArray<FName> Avail, TurnIn, Locked;
	Quests->GetQuestsAtNPC(NPCId, Avail, TurnIn, Locked);
	V.OtherQuests.Append(TurnIn);
	V.OtherQuests.Append(Avail);

	auto Pick = [&](const TArray<FName>& L) { return (!PreferredQuest.IsNone() && L.Contains(PreferredQuest)) ? PreferredQuest : (L.Num() ? L[0] : NAME_None); };

	// 1) Hand-in
	if (const FName Q = Pick(TurnIn); !Q.IsNone())
	{
		FDLQuestProgress P;
		Quests->GetProgress(Q, P);
		V.QuestId = Q; V.Stage = EDLDialogueStage::Complete; V.End = EDLDialogueEnd::TurnIn; V.BranchLetter = P.ChoiceLetter;
	}
	// 2) A Talk objective that points at this NPC (hand-in or story step)
	else if (const FName TalkQ = Quests->GetQuestWaitingForTalk(NPCId); !TalkQ.IsNone() && (PreferredQuest.IsNone() || PreferredQuest == TalkQ))
	{
		FDLQuestProgress P;
		Quests->GetProgress(TalkQ, P);
		const bool bLast = P.Step >= DB->NumObjectives(TalkQ) - 1;
		V.QuestId = TalkQ;
		V.Stage = bLast ? EDLDialogueStage::Complete : EDLDialogueStage::Progress;
		// quest_markers_autostart: a quest given on spawn still waits at "Talk to <giver>": the giver says the offer
		// lines (the introduction the hero never heard), and the talk completes the step as usual.
		const FQuestRow* TalkRow = DB->FindQuest(TalkQ);
		if (!bLast && P.Step == 0 && TalkRow && TalkRow->Giver == NPCId) V.Stage = EDLDialogueStage::Offer;
		V.End = EDLDialogueEnd::Close;
		V.BranchLetter = P.ChoiceLetter;
	}
	// 3) Offer
	else if (const FName OfferQ = Pick(Avail); !OfferQ.IsNone())
	{
		V.QuestId = OfferQ; V.Stage = EDLDialogueStage::Offer; V.End = EDLDialogueEnd::AcceptOrDecline;
	}
	// 4) Reminder for a quest this NPC gave
	else
	{
		for (const FDLQuestProgress& P : Quests->GetActiveQuests())
		{
			const FQuestRow* Row = DB->FindQuest(P.QuestId);
			if (Row && Row->Giver == NPCId) { V.QuestId = P.QuestId; V.Stage = EDLDialogueStage::Progress; break; }
		}
	}
	V.OtherQuests.Remove(V.QuestId);

	// Story choice pending on this quest? (rare: the Choice step is talked through with the NPC)
	if (!V.QuestId.IsNone())
	{
		FDLQuestProgress P;
		if (Quests->GetProgress(V.QuestId, P))
		{
			const FQuestObjective* O = DB->FindObjective(V.QuestId, P.Step);
			if (O && O->Type == TEXT("Choice"))
			{
				for (const FDLQuestChoiceRow* C : DB->GetStoryChoices(V.QuestId))
				{
					FDLStoryChoiceOption& Opt = V.StoryChoices.AddDefaulted_GetRef();
					Opt.Letter = C->Letter; Opt.Label = C->Label; Opt.Effect = C->Effect;
				}
				if (V.StoryChoices.Num()) V.End = EDLDialogueEnd::StoryChoice;
			}
		}
	}
	return V;
}

void UDLDialogueComponent::Server_Action_Implementation(EDLDialogueAction Action, const FString& Param)
{
	UDLQuestComponent* Quests = GetQuests();
	AActor* NPCActor = SessionNPC.Get();
	if (!Quests) return;

	switch (Action)
	{
	case EDLDialogueAction::PickBranch:
		PendingBranch = Param.Left(1);
		if (!SessionView.QuestId.IsNone() && Quests->IsQuestActive(SessionView.QuestId)) Quests->SetBranchLetter(SessionView.QuestId, PendingBranch);
		return;

	case EDLDialogueAction::Accept:
		if (NPCActor && IsNPCInRange(NPCActor) && SessionView.End == EDLDialogueEnd::AcceptOrDecline)
		{
			if (Quests->AcceptQuest(SessionView.QuestId) && !PendingBranch.IsEmpty())
			{
				Quests->SetBranchLetter(SessionView.QuestId, PendingBranch);
			}
		}
		break;

	case EDLDialogueAction::TurnIn:
		if (NPCActor && IsNPCInRange(NPCActor) && SessionView.End == EDLDialogueEnd::TurnIn)
		{
			Quests->TurnInQuest(SessionView.QuestId);
		}
		break;

	case EDLDialogueAction::PickStoryChoice:
		if (NPCActor && IsNPCInRange(NPCActor) && SessionView.End == EDLDialogueEnd::StoryChoice)
		{
			Quests->RequestStoryChoice(SessionView.QuestId, Param);   // runs the server RPC body directly on the server
		}
		break;

	default:
		break;
	}
	SessionNPC.Reset();
	SessionView = FDLDialogueView();
	PendingBranch.Reset();
	Client_CloseDialogue();
}

void UDLDialogueComponent::Client_OpenDialogue_Implementation(const FDLDialogueView& View)
{
	CurrentView = View;
	bOpen = true;
	bTextFallbackOffer = false;
	OnDialogueOpened.Broadcast(View);
	if (!OnDialogueOpened.IsBound())
	{
		RunTextFallback(View);
	}
}

void UDLDialogueComponent::RunTextFallback(const FDLDialogueView& View)
{
	// No WBP_Dialogue on screen: the talk goes to the hero's log so quests can still be taken and handed in.
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	ADLHeroCharacter* Hero = PC ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr;
	const FLinearColor TalkColor(0.95f, 0.88f, 0.7f);
	const FLinearColor HintColor(1.f, 0.85f, 0.2f);
	auto Say = [Hero](const FString& Text, const FLinearColor& Color) { if (Hero && !Text.IsEmpty()) Hero->AddLocalLog(Text, Color); };

	for (const FDLDialogueLine& L : GetLines(View))
	{
		if (!L.Text.IsEmpty()) Say(FString::Printf(TEXT("%s: %s"), *L.SpeakerName.ToString(), *L.Text.ToString()), TalkColor);
	}
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FString QuestName = (DB && !View.QuestId.IsNone()) ? DB->GetQuestName(View.QuestId).ToString() : View.QuestId.ToString();

	switch (View.End)
	{
	case EDLDialogueEnd::TurnIn:
		TurnIn();   // the server checks range and that it is ready
		break;
	case EDLDialogueEnd::AcceptOrDecline:
		bTextFallbackOffer = true;
		TextFallbackNPC = LastRequestedNPC;
		Say(FString::Printf(TEXT("Press G again to accept \"%s\"."), *QuestName), HintColor);
		break;
	case EDLDialogueEnd::StoryChoice:
		// Story choices change the server for good: never pick one for the player.
		for (const FDLStoryChoiceOption& Opt : View.StoryChoices)
		{
			Say(FString::Printf(TEXT("  %s) %s"), *Opt.Letter, *Opt.Label.ToString()), TalkColor);
		}
		Say(TEXT("This choice needs the dialogue window."), HintColor);
		Close();
		break;
	default:
		Close();
		break;
	}
}

void UDLDialogueComponent::Client_CloseDialogue_Implementation()
{
	CloseLocal();
}

void UDLDialogueComponent::CloseLocal()
{
	bTextFallbackOffer = false;
	if (!bOpen) return;
	bOpen = false;
	OnDialogueClosed.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Lines (client)
// ---------------------------------------------------------------------------------------------

FDLDialogueLine UDLDialogueComponent::MakeLine(const FDLDialogueRow& Row) const
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	FDLDialogueLine L;
	L.SpeakerId = Row.Speaker;
	L.bIsHero = Row.Speaker == NAME_Hero;
	if (L.bIsHero)
	{
		const APlayerController* PC = Cast<APlayerController>(GetOwner());
		L.SpeakerName = (PC && PC->PlayerState) ? FText::FromString(PC->PlayerState->GetPlayerName()) : NSLOCTEXT("DLDialogue", "You", "You");
	}
	else
	{
		L.SpeakerName = DB ? DB->GetNPCName(Row.Speaker) : FText::FromName(Row.Speaker);
	}

	if (Row.Kind == EDLDialogueKind::Choice)
	{
		// "A: I'll end it. | B: What is he carrying?"
		TArray<FString> Parts;
		Row.Text.ToString().ParseIntoArray(Parts, TEXT("|"), true);
		for (FString& P : Parts)
		{
			P.TrimStartAndEndInline();
			int32 Colon;
			if (P.Len() > 2 && P[1] == TEXT(':') && P.FindChar(TEXT(':'), Colon)) P = P.RightChop(Colon + 1).TrimStart();
			L.Options.Add(DLLoc::T(P));   // localization_sk
		}
	}
	else if (Row.Kind == EDLDialogueKind::Bark)
	{
		TArray<FString> Alts;
		Row.Text.ToString().ParseIntoArray(Alts, TEXT(" | "), true);
		L.Text = Alts.Num() ? DLLoc::T(Alts[FMath::RandHelper(Alts.Num())]) : DLLoc::T(Row.Text);   // localization_sk
	}
	else
	{
		L.Text = Row.Text;
	}
	return L;
}

void UDLDialogueComponent::AppendStage(TArray<FDLDialogueLine>& Out, FName QuestId, FName Stage, FName OnlyNPC, bool bStopAtChoice) const
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB) return;
	for (const FDLDialogueRow* Row : DB->GetDialogue(QuestId, Stage))
	{
		if (!OnlyNPC.IsNone() && Row->NPC != OnlyNPC) continue;
		if (Row->Kind == EDLDialogueKind::Bark && Stage == TEXT("Progress")) continue;   // barks are speech bubbles
		Out.Add(MakeLine(*Row));
		if (bStopAtChoice && Row->Kind == EDLDialogueKind::Choice) return;
	}
}

TArray<FDLDialogueLine> UDLDialogueComponent::GetLines(const FDLDialogueView& View) const
{
	TArray<FDLDialogueLine> Out;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB) return Out;
	const FQuestRow* Q = DB->FindQuest(View.QuestId);

	if (View.Stage == EDLDialogueStage::Ambient || !Q)
	{
		const TArray<const FDLDialogueRow*>& Amb = DB->GetAmbient(View.NPCId);
		TArray<const FDLDialogueRow*> Lines = Amb.FilterByPredicate([](const FDLDialogueRow* R) { return R->Kind == EDLDialogueKind::Line; });
		if (Lines.Num() == 0) Lines = Amb;
		if (Lines.Num()) Out.Add(MakeLine(*Lines[FMath::RandHelper(Lines.Num())]));
		return Out;
	}

	const FName Stage = StageName(View.Stage);
	AppendStage(Out, View.QuestId, Stage, View.Stage == EDLDialogueStage::Complete ? NAME_None : View.NPCId, /*bStopAtChoice*/ true);

	if (View.Stage == EDLDialogueStage::Complete && !View.BranchLetter.IsEmpty())
	{
		AppendStage(Out, View.QuestId, FName(*(TEXT("Complete_") + View.BranchLetter)), NAME_None, false);
	}

	if (Out.Num() == 0)
	{
		// Fallback for quests without written dialogue (60 of them): giver line + summary.
		FDLDialogueLine L;
		L.SpeakerId = View.NPCId;
		L.SpeakerName = DB->GetNPCName(View.NPCId);
		switch (View.Stage)
		{
		case EDLDialogueStage::Offer:
			if (!Q->GiverLine.IsEmpty()) { L.Text = Q->GiverLine; Out.Add(L); }
			L.Text = Q->Summary; Out.Add(L);
			break;
		case EDLDialogueStage::Complete:
			L.Text = NSLOCTEXT("DLDialogue", "Done", "It's done, then. Take this, you've earned it."); Out.Add(L);
			break;
		default:
			L.Text = Q->GiverLine.IsEmpty() ? Q->Summary : Q->GiverLine; Out.Add(L);
			break;
		}
	}
	return Out;
}

TArray<FDLDialogueLine> UDLDialogueComponent::PickBranch(int32 OptionIndex)
{
	TArray<FDLDialogueLine> Out;
	const FString Letter = FString::Chr(TEXT('A') + FMath::Clamp(OptionIndex, 0, 3));
	Server_Action(EDLDialogueAction::PickBranch, Letter);
	AppendStage(Out, CurrentView.QuestId, FName(*(TEXT("Choice_") + Letter)), NAME_None, false);
	return Out;
}
