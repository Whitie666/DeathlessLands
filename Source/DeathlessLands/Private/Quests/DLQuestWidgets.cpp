#include "Quests/DLQuestWidgets.h"
#include "Quests/DLDialogueComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Voiceover/DLDialoguePlayer.h"
#include "Voiceover/DLVoiceoverSubsystem.h"
#include "Quests/DLQuestJournalFill.h"   // map_journal
#include "UI/DLShellFit.h"               // card_draft_royal

#include "Blueprint/WidgetTree.h"   // toast fix
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

// ------------------------------------------------------------------------------------------------ Dialogue

void UDLDialogueWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	Dialogue = UDLDialogueComponent::GetLocal(this);
	if (Dialogue.IsValid())
	{
		Dialogue->OnDialogueOpened.AddUniqueDynamic(this, &UDLDialogueWidgetBase::HandleOpened);
		Dialogue->OnDialogueClosed.AddUniqueDynamic(this, &UDLDialogueWidgetBase::HandleClosed);
	}
	// No Blueprint graph for the lines (Royal UI shell): play them natively in Body.
	if (Body && !NativePlayer && !GetClass()->IsFunctionImplementedInScript(GET_FUNCTION_NAME_CHECKED(UDLDialogueWidgetBase, BP_OnOpened)))
	{
		NativePlayer = NewObject<UDLDialoguePlayer>(this);
		NativePlayer->Init(this, Body, TitleText, CloseButton);
	}
}

void UDLDialogueWidgetBase::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (NativePlayer) NativePlayer->Tick(InDeltaTime);
}

void UDLDialogueWidgetBase::NativeDestruct()
{
	if (Dialogue.IsValid())
	{
		Dialogue->OnDialogueOpened.RemoveDynamic(this, &UDLDialogueWidgetBase::HandleOpened);
		Dialogue->OnDialogueClosed.RemoveDynamic(this, &UDLDialogueWidgetBase::HandleClosed);
	}
	Super::NativeDestruct();
}

void UDLDialogueWidgetBase::HandleOpened(const FDLDialogueView& View)
{
	if (const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this))
	{
		// Shared ids (a board in every town): the one next to the local hero.
		const APlayerController* PC = GetOwningPlayer();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const UDLQuestNPCComponent* NPC = Pawn ? W->FindNearestNPC(View.NPCId, Pawn->GetActorLocation()) : W->FindNPC(View.NPCId);
		if (NPC) LastNPC = NPC->GetOwner();
	}
	if (!IsVisible()) SetVisibility(ESlateVisibility::Visible); // created collapsed by UDLDialogueComponent
	// card_draft_royal: the Royal kit shell has no size: a dialogue window low in the centre, not the whole screen.
	DLShellFit::FitIfShell(this, FVector2D(860.f, 380.f), FVector2D(0.5f, 0.92f), FVector2D(0.5f, 1.f));
	if (NativePlayer)
	{
		NativePlayer->Open(View, Dialogue.IsValid() ? Dialogue->GetLines(View) : TArray<FDLDialogueLine>(), LastNPC.Get());
		return;
	}
	BP_OnOpened(View, Dialogue.IsValid() ? Dialogue->GetLines(View) : TArray<FDLDialogueLine>());
}

void UDLDialogueWidgetBase::HandleClosed()
{
	if (NativePlayer) NativePlayer->Close();
	else if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(this)) VO->StopDialogueLine();
	BP_OnClosed();
	SetVisibility(ESlateVisibility::Collapsed);
}

TArray<FDLDialogueLine> UDLDialogueWidgetBase::ChooseOption(int32 Index) { return Dialogue.IsValid() ? Dialogue->PickBranch(Index) : TArray<FDLDialogueLine>(); }
void UDLDialogueWidgetBase::AcceptQuest() { if (Dialogue.IsValid()) Dialogue->Accept(); }
void UDLDialogueWidgetBase::DeclineQuest() { if (Dialogue.IsValid()) Dialogue->Decline(); }
void UDLDialogueWidgetBase::TurnInQuest() { if (Dialogue.IsValid()) Dialogue->TurnIn(); }
void UDLDialogueWidgetBase::PickStoryChoice(const FString& Letter) { if (Dialogue.IsValid()) Dialogue->PickStoryChoice(Letter); }
void UDLDialogueWidgetBase::CloseDialogue() { if (Dialogue.IsValid()) Dialogue->Close(); }
void UDLDialogueWidgetBase::OpenOtherQuest(FName QuestId) { if (Dialogue.IsValid() && LastNPC.IsValid()) Dialogue->RequestTalk(LastNPC.Get(), QuestId); }

FDLQuestJournalEntry UDLDialogueWidgetBase::GetQuestInfo() const
{
	return Dialogue.IsValid() ? UDLQuestUILibrary::MakeJournalEntry(this, Dialogue->GetCurrentView().QuestId) : FDLQuestJournalEntry();
}

// ------------------------------------------------------------------------------------------------ Journal

void UDLQuestJournalWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	// map_journal: no Blueprint graph for the list (Royal UI shell): fill Body natively.
	if (Body && !NativeFill && !GetClass()->IsFunctionImplementedInScript(GET_FUNCTION_NAME_CHECKED(UDLQuestJournalWidgetBase, BP_Refresh)))
	{
		NativeFill = NewObject<UDLQuestJournalFill>(this);
		NativeFill->Init(this, Body, TitleText, CloseButton);
	}
	BindQuests();
	Refresh();
}

void UDLQuestJournalWidgetBase::BindQuests()
{
	if (!Quests.IsValid())
	{
		Quests = UDLQuestComponent::GetLocal(this);
		if (Quests.IsValid())
		{
			Quests->OnQuestLogChanged.AddUniqueDynamic(this, &UDLQuestJournalWidgetBase::HandleChanged);
			if (IsVisible()) Refresh();
		}
	}
	// Created before the PlayerState replicated: try again until the quest component exists.
	if (UWorld* W = GetWorld())
	{
		FTimerManager& TM = W->GetTimerManager();
		if (Quests.IsValid()) TM.ClearTimer(BindTimer);
		else if (!TM.IsTimerActive(BindTimer)) TM.SetTimer(BindTimer, FTimerDelegate::CreateUObject(this, &UDLQuestJournalWidgetBase::BindQuests), 0.5f, true);
	}
}

void UDLQuestJournalWidgetBase::NativeDestruct()
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(BindTimer);
	if (Quests.IsValid()) Quests->OnQuestLogChanged.RemoveDynamic(this, &UDLQuestJournalWidgetBase::HandleChanged);
	Super::NativeDestruct();
}

void UDLQuestJournalWidgetBase::HandleChanged() { if (IsVisible()) Refresh(); }
void UDLQuestJournalWidgetBase::SetTab(int32 Tab) { CurrentTab = FMath::Clamp(Tab, 0, 2); Refresh(); }
void UDLQuestJournalWidgetBase::Refresh()
{
	// card_draft_royal: fixed size for the Royal kit shell (it is in the viewport whenever the journal opens).
	DLShellFit::FitIfShell(this, FVector2D(1000.f, 740.f), FVector2D(0.5f, 0.5f), FVector2D(0.5f, 0.5f));
	const TArray<FDLQuestJournalEntry> Entries = UDLQuestUILibrary::BuildJournal(this, CurrentTab);
	if (NativeFill) { NativeFill->Refresh(CurrentTab, Entries); return; }
	BP_Refresh(CurrentTab, Entries);
}
void UDLQuestJournalWidgetBase::Track(FName QuestId, bool bTrack) { if (Quests.IsValid()) Quests->RequestSetTracked(QuestId, bTrack); }
void UDLQuestJournalWidgetBase::Abandon(FName QuestId) { if (Quests.IsValid()) Quests->RequestAbandon(QuestId); }
void UDLQuestJournalWidgetBase::Share(FName QuestId) { if (Quests.IsValid()) Quests->RequestShare(QuestId); }

// ------------------------------------------------------------------------------------------------ Tracker

UDLQuestTrackerWidget::UDLQuestTrackerWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Element = EDLHUDElement::QuestTracker;
	DisplayName = NSLOCTEXT("DLQuestUI", "TrackerName", "Quest tracker");
}

void UDLQuestTrackerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// map_journal: no Blueprint graph for the rows (Royal UI layout): draw them natively in Rows.
	if (Rows && !NativeFill && !GetClass()->IsFunctionImplementedInScript(GET_FUNCTION_NAME_CHECKED(UDLQuestTrackerWidget, BP_Refresh)))
	{
		NativeFill = NewObject<UDLQuestTrackerFill>(this);
		NativeFill->Init(this, Rows);
	}
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateUObject(this, &UDLQuestTrackerWidget::RefreshTracker), RefreshSeconds, true, 0.f);
		if (NativeFill) W->GetTimerManager().SetTimer(GlowTimer, FTimerDelegate::CreateUObject(this, &UDLQuestTrackerWidget::TickGlow), 0.05f, true);
	}
}

void UDLQuestTrackerWidget::NativeDestruct()
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(Timer);
		W->GetTimerManager().ClearTimer(GlowTimer);
	}
	Super::NativeDestruct();
}

void UDLQuestTrackerWidget::RefreshTracker()
{
	const TArray<FDLQuestTrackerEntry> Entries = UDLQuestUILibrary::BuildTracker(this, MaxEntries);
	if (NativeFill) { NativeFill->Refresh(Entries); return; }
	BP_Refresh(Entries);
}

void UDLQuestTrackerWidget::TickGlow()
{
	if (NativeFill) NativeFill->TickGlow(FPlatformTime::Seconds());
}

// ------------------------------------------------------------------------------------------------ Toasts

void UDLDiscoveryToastWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed); // toast fix: only on screen while a toast is up
	BindComponents();
}

void UDLDiscoveryToastWidgetBase::ShowToast(FName BPEvent, const FText& Message)
{
	const UFunction* Fn = GetClass()->FindFunctionByName(BPEvent);
	const bool bHasGraph = Fn && GetClass()->IsFunctionImplementedInScript(BPEvent);
	if (!bHasGraph && WidgetTree)
	{
		UTextBlock* First = nullptr;
		WidgetTree->ForEachWidget([&First](UWidget* W) { if (!First) First = Cast<UTextBlock>(W); });
		if (First) First->SetText(Message);
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().SetTimer(HideTimer, FTimerDelegate::CreateUObject(this, &UDLDiscoveryToastWidgetBase::HideToast), ToastShowSeconds, false);
	}
}

void UDLDiscoveryToastWidgetBase::HideToast()
{
	SetVisibility(ESlateVisibility::Collapsed);
}

void UDLDiscoveryToastWidgetBase::BindComponents()
{
	if (!Explore.IsValid())
	{
		Explore = UDLExplorationComponent::GetLocal(this);
		if (Explore.IsValid())
		{
			Explore->OnLocationDiscovered.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleDiscovered);
			Explore->OnAchievementUnlocked.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleAchievement);
			Explore->OnRegionUncovered.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleRegion);
		}
	}
	if (!Quests.IsValid())
	{
		Quests = UDLQuestComponent::GetLocal(this);
		if (Quests.IsValid())
		{
			Quests->OnQuestCompleted.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleQuestCompleted);
			Quests->OnStoryChoiceResult.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleChoice);
			Quests->OnQuestShareOffered.AddUniqueDynamic(this, &UDLDiscoveryToastWidgetBase::HandleShare);
		}
	}
	// Created before the PlayerState replicated: try again until both components exist.
	if (UWorld* W = GetWorld())
	{
		FTimerManager& TM = W->GetTimerManager();
		if (Explore.IsValid() && Quests.IsValid()) TM.ClearTimer(BindTimer);
		else if (!TM.IsTimerActive(BindTimer)) TM.SetTimer(BindTimer, FTimerDelegate::CreateUObject(this, &UDLDiscoveryToastWidgetBase::BindComponents), 0.5f, true);
	}
}

void UDLDiscoveryToastWidgetBase::NativeDestruct()
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(BindTimer); W->GetTimerManager().ClearTimer(HideTimer); }
	if (Explore.IsValid())
	{
		Explore->OnLocationDiscovered.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleDiscovered);
		Explore->OnAchievementUnlocked.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleAchievement);
		Explore->OnRegionUncovered.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleRegion);
	}
	if (Quests.IsValid())
	{
		Quests->OnQuestCompleted.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleQuestCompleted);
		Quests->OnStoryChoiceResult.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleChoice);
		Quests->OnQuestShareOffered.RemoveDynamic(this, &UDLDiscoveryToastWidgetBase::HandleShare);
	}
	Super::NativeDestruct();
}

void UDLDiscoveryToastWidgetBase::HandleDiscovered(FName LocationId, FText DisplayName, int64 XP, FName AchievementId)
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FDLAchievementRow* A = (DB && !AchievementId.IsNone()) ? DB->FindAchievement(AchievementId) : nullptr;
	const FText Ach = A ? A->AchievementName : FText::GetEmpty();
	BP_Discovered(DisplayName, XP, Ach);
	FText Msg = FText::Format(NSLOCTEXT("DLToast", "Discovered", "Location discovered · {0} · +{1} XP"), DisplayName, FText::AsNumber(XP));
	if (!Ach.IsEmpty()) Msg = FText::Format(NSLOCTEXT("DLToast", "DiscoveredAch", "{0} · {1}"), Msg, Ach);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_Discovered), Msg);
}

void UDLDiscoveryToastWidgetBase::HandleAchievement(FName AchievementId, const FDLAchievementRow& Row)
{
	BP_Achievement(Row.AchievementName, Row.Condition, Row.Reward);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_Achievement),
		FText::Format(NSLOCTEXT("DLToast", "Achievement", "Achievement unlocked · {0}"), Row.AchievementName));
}

void UDLDiscoveryToastWidgetBase::HandleRegion(FName RegionId)
{
	const FText Name = UDLQuestUILibrary::GetDisplayName(this, RegionId);
	BP_RegionUncovered(Name);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_RegionUncovered),
		FText::Format(NSLOCTEXT("DLToast", "Region", "Region uncovered · {0}"), Name));
}

void UDLDiscoveryToastWidgetBase::HandleQuestCompleted(FName QuestId, int64 XP, int64 Gold, bool bRepeatable)
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FQuestRow* Q = DB ? DB->FindQuest(QuestId) : nullptr;
	const FText Name = Q ? Q->QuestName : FText::FromName(QuestId);
	BP_QuestCompleted(Name, Q ? Q->Marker : EQuestMarker::Green, XP, Gold);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_QuestCompleted),
		FText::Format(NSLOCTEXT("DLToast", "QuestDone", "Quest complete · {0} · +{1} XP · +{2} gold"), Name, FText::AsNumber(XP), FText::AsNumber(Gold)));
}

void UDLDiscoveryToastWidgetBase::HandleChoice(FName QuestId, const FString& Letter, bool bWorldHadAlreadyChosen)
{
	const FText Name = UDLQuestUILibrary::GetDisplayName(this, QuestId);
	BP_StoryChoiceResult(Name, bWorldHadAlreadyChosen);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_StoryChoiceResult), bWorldHadAlreadyChosen
		? FText::Format(NSLOCTEXT("DLToast", "ChoiceWorld", "{0} · the world already chose"), Name)
		: FText::Format(NSLOCTEXT("DLToast", "Choice", "{0} · your choice shapes the world"), Name));
}

void UDLDiscoveryToastWidgetBase::HandleShare(FName QuestId, const FString& From)
{
	const FText Name = UDLQuestUILibrary::GetDisplayName(this, QuestId);
	BP_ShareOffered(QuestId, Name, From);
	ShowToast(GET_FUNCTION_NAME_CHECKED(UDLDiscoveryToastWidgetBase, BP_ShareOffered),
		FText::Format(NSLOCTEXT("DLToast", "Share", "{0} shares a quest · {1}"), FText::FromString(From), Name));
}
