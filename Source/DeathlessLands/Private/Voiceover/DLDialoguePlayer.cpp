#include "Voiceover/DLDialoguePlayer.h"
#include "Voiceover/DLVoiceoverSubsystem.h"
#include "Voiceover/DLVoiceoverTypes.h"
#include "Quests/DLQuestWidgets.h"
#include "Quests/DLQuestDatabase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "UI/DLRoyalSlateStyle.h"

#define LOCTEXT_NAMESPACE "DLDialoguePlayer"

namespace DLDialoguePlayerPrivate
{
	// Action tags of the end buttons (>= 0 is a hero option index).
	constexpr int32 TagAccept = -1, TagDecline = -2, TagTurnIn = -3, TagClose = -4, TagStoryBase = -100, TagOtherBase = -1000;

	static const FLinearColor ColGold(0.807f, 0.571f, 0.195f);
	static const FLinearColor ColText(0.93f, 0.89f, 0.80f);
	static const FLinearColor ColHero(0.70f, 0.78f, 0.95f);
	static const FLinearColor ColHint(0.62f, 0.55f, 0.70f);
	static const FLinearColor ColButton(0.30f, 0.12f, 0.42f, 0.95f);

	static FSlateFontInfo BodyFont(int32 Size)
	{
		static TWeakObjectPtr<UObject> Cached;
		if (!Cached.IsValid()) Cached = LoadObject<UObject>(nullptr, TEXT("/Game/UI/Fonts/F_RobotoCondensed.F_RobotoCondensed"));
		FSlateFontInfo F;
		if (Cached.IsValid()) { F.FontObject = Cached.Get(); F.TypefaceFontName = TEXT("Regular"); }
		else { F = DLRoyalSlate::DefaultFontStyle("Regular", Size); }
		F.Size = Size;
		return F;
	}
}
using namespace DLDialoguePlayerPrivate;

void UDLDialoguePlayer::Init(UDLDialogueWidgetBase* InOwner, UVerticalBox* InBody, UTextBlock* InTitle, UButton* InClose)
{
	Owner = InOwner;
	Body = InBody;
	Title = InTitle;
	CloseButton = InClose;
	if (InClose) InClose->OnClicked.AddUniqueDynamic(this, &UDLDialoguePlayer::OnCloseClicked);
}

void UDLDialoguePlayer::Build()
{
	UDLDialogueWidgetBase* W = Owner.Get();
	UVerticalBox* B = Body.Get();
	if (bBuilt || !W || !B || !W->WidgetTree) return;
	bBuilt = true;
	UWidgetTree* Tree = W->WidgetTree;
	B->ClearChildren();

	SpeakerText = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DLVO_Speaker"));
	if (const UTextBlock* T = Title.Get())
	{
		FSlateFontInfo F = T->GetFont();   // Cinzel, like the window title
		F.Size = 16;
		F.LetterSpacing = 80;
		SpeakerText->SetFont(F);
	}
	SpeakerText->SetColorAndOpacity(FSlateColor(ColGold));
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(SpeakerText)) S->SetPadding(FMargin(0, 2, 0, 6));

	// The line sits in a flat button so a left click anywhere on it advances.
	LineButton = Tree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("DLVO_LineButton"));
	FButtonStyle Flat = LineButton->GetStyle();
	for (FSlateBrush* Br : { &Flat.Normal, &Flat.Hovered, &Flat.Pressed }) { Br->DrawAs = ESlateBrushDrawType::NoDrawType; }
	Flat.NormalPadding = FMargin(0); Flat.PressedPadding = FMargin(0);
	LineButton->SetStyle(Flat);
	LineButton->SetClickMethod(EButtonClickMethod::MouseDown);
	LineButton->OnClicked.AddUniqueDynamic(this, &UDLDialoguePlayer::OnTextClicked);
	LineText = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DLVO_Line"));
	LineText->SetFont(BodyFont(17));
	LineText->SetColorAndOpacity(FSlateColor(ColText));
	LineText->SetAutoWrapText(true);
	LineButton->AddChild(LineText);
	if (UButtonSlot* BS = Cast<UButtonSlot>(LineText->Slot)) { BS->SetHorizontalAlignment(HAlign_Left); BS->SetVerticalAlignment(VAlign_Top); BS->SetPadding(FMargin(0)); }
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(LineButton)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	ButtonBox = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLVO_Buttons"));
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(ButtonBox)) S->SetPadding(FMargin(0, 8, 0, 4));

	HintText = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DLVO_Hint"));
	HintText->SetFont(BodyFont(12));
	HintText->SetColorAndOpacity(FSlateColor(ColHint));
	HintText->SetJustification(ETextJustify::Right);
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(HintText)) S->SetHorizontalAlignment(HAlign_Fill);
}

void UDLDialoguePlayer::Open(const FDLDialogueView& InView, const TArray<FDLDialogueLine>& InLines, AActor* InSpeakerActor)
{
	Build();
	if (!bBuilt) return;
	View = InView;
	Lines = InLines;
	SpeakerActor = InSpeakerActor;
	bActive = true;
	bAtEnd = false;
	bWaitingForChoice = false;
	if (UTextBlock* T = Title.Get())
	{
		const UDLQuestDatabase* DB = UDLQuestDatabase::Get(Owner.Get());
		T->SetText(DB && !View.NPCId.IsNone() ? DB->GetNPCName(View.NPCId).ToUpper() : LOCTEXT("Title", "DIALOGUE"));
	}
	SetCursor(true);
	if (Lines.Num() == 0) { ShowEnd(); return; }
	ShowLine(0);
}

void UDLDialoguePlayer::Close()
{
	if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(Owner.Get())) VO->StopDialogueLine();
	if (bActive) SetCursor(false);
	bActive = false;
	Current = INDEX_NONE;
	ClearButtons();
}

void UDLDialoguePlayer::ShowLine(int32 Index)
{
	ClearButtons();
	Current = Index;
	bWaitingForChoice = false;
	const FDLDialogueLine& L = Lines[Index];
	SpeakerText->SetText(L.SpeakerName.ToUpper());
	SpeakerText->SetColorAndOpacity(FSlateColor(L.bIsHero ? ColHero : ColGold));
	LineText->SetColorAndOpacity(FSlateColor(L.bIsHero ? ColHero : ColText));
	FullText = L.Text.ToString();
	Shown = 0.f;
	LineText->SetText(FText::GetEmpty());

	if (L.Options.Num() > 0)
	{
		// Hero choice: no voice (the hero is the player), options as buttons.
		if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(Owner.Get())) VO->StopDialogueLine();
		FinishTypewriter();
		ShowChoiceButtons(L);
		return;
	}

	float VoiceLen = 0.f;
	if (!L.bIsHero)
	{
		if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(Owner.Get())) VoiceLen = VO->PlayDialogueLine(L.SpeakerId, L.Text, SpeakerActor.Get());
	}
	const UDLVoiceoverSettings* S = UDLVoiceoverSettings::Get();
	const float Silent = FMath::Max(2.5f, FullText.Len() * S->SilentSecondsPerChar);
	const UWorld* World = Owner.IsValid() ? Owner->GetWorld() : nullptr;
	LineEndsAt = World ? World->GetTimeSeconds() + (VoiceLen > 0.f ? VoiceLen : Silent) + S->AutoAdvanceDelay : 0.0;
	if (HintText) HintText->SetText(Index + 1 < Lines.Num() ? LOCTEXT("HintNext", "Space / click: next") : LOCTEXT("HintLast", "Space / click: continue"));
}

void UDLDialoguePlayer::FinishTypewriter()
{
	Shown = FullText.Len();
	if (LineText) LineText->SetText(FText::FromString(FullText));
}

void UDLDialoguePlayer::Advance()
{
	if (!bActive || bWaitingForChoice || bAtEnd) return;
	if (Shown < FullText.Len()) { FinishTypewriter(); return; }
	if (Current + 1 < Lines.Num()) ShowLine(Current + 1);
	else ShowEnd();
}

void UDLDialoguePlayer::ShowChoiceButtons(const FDLDialogueLine& L)
{
	bWaitingForChoice = true;
	for (int32 i = 0; i < L.Options.Num(); ++i)
	{
		AddButton(FText::Format(LOCTEXT("OptFmt", "{0}. {1}"), FText::AsNumber(i + 1), L.Options[i]), i);
	}
	if (HintText) HintText->SetText(LOCTEXT("HintChoose", "Choose an answer"));
}

void UDLDialoguePlayer::ShowEnd()
{
	ClearButtons();
	bAtEnd = true;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(Owner.Get());
	switch (View.End)
	{
	case EDLDialogueEnd::AcceptOrDecline:
		AddButton(LOCTEXT("Accept", "Accept"), TagAccept);
		AddButton(LOCTEXT("Decline", "Not now"), TagDecline);
		break;
	case EDLDialogueEnd::TurnIn:
		AddButton(LOCTEXT("TurnIn", "Complete quest"), TagTurnIn);
		break;
	case EDLDialogueEnd::StoryChoice:
		for (int32 i = 0; i < View.StoryChoices.Num(); ++i)
		{
			const FDLStoryChoiceOption& O = View.StoryChoices[i];
			AddButton(O.Effect.IsEmpty() ? O.Label : FText::Format(LOCTEXT("StoryFmt", "{0}  ({1})"), O.Label, O.Effect), TagStoryBase - i);
		}
		break;
	default:
		break;
	}
	for (int32 i = 0; i < View.OtherQuests.Num() && i < 6; ++i)
	{
		if (View.OtherQuests[i] == View.QuestId) continue;
		const FText Name = DB ? DB->GetQuestName(View.OtherQuests[i]) : FText::FromName(View.OtherQuests[i]);
		AddButton(FText::Format(LOCTEXT("OtherFmt", "Ask about: {0}"), Name), TagOtherBase - i);
	}
	if (View.End != EDLDialogueEnd::StoryChoice) AddButton(LOCTEXT("Goodbye", "Goodbye"), TagClose);
	if (HintText) HintText->SetText(View.End == EDLDialogueEnd::StoryChoice ? LOCTEXT("HintStory", "This choice changes the world for everyone.") : FText::GetEmpty());
}

void UDLDialoguePlayer::ClearButtons()
{
	if (ButtonBox) ButtonBox->ClearChildren();
	ButtonTags.Reset();
}

UButton* UDLDialoguePlayer::AddButton(const FText& Label, int32 Tag)
{
	UDLDialogueWidgetBase* W = Owner.Get();
	if (!W || !W->WidgetTree || !ButtonBox) return nullptr;
	UButton* Btn = W->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	Btn->SetBackgroundColor(ColButton);
	UTextBlock* T = W->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetFont(BodyFont(15));
	T->SetColorAndOpacity(FSlateColor(ColText));
	T->SetText(Label);
	T->SetAutoWrapText(true);
	Btn->AddChild(T);
	if (UButtonSlot* BS = Cast<UButtonSlot>(T->Slot)) { BS->SetHorizontalAlignment(HAlign_Left); BS->SetPadding(FMargin(12, 5)); }
	Btn->OnClicked.AddUniqueDynamic(this, &UDLDialoguePlayer::OnButtonClicked);
	if (UVerticalBoxSlot* S = ButtonBox->AddChildToVerticalBox(Btn)) S->SetPadding(FMargin(0, 2));
	ButtonTags.Add(Btn, Tag);
	return Btn;
}

void UDLDialoguePlayer::OnTextClicked() { Advance(); }

void UDLDialoguePlayer::OnCloseClicked()
{
	if (UDLDialogueWidgetBase* W = Owner.Get()) W->CloseDialogue();   // server Close + local close -> HandleClosed -> Close()
}

void UDLDialoguePlayer::OnButtonClicked()
{
	// Dynamic OnClicked has no sender: the clicked button is the hovered (mouse) or focused (pad / keys) one.
	int32 Tag = INT32_MIN;
	for (const TPair<TObjectPtr<UButton>, int32>& P : ButtonTags)
	{
		if (P.Key && (P.Key->IsHovered() || P.Key->HasKeyboardFocus())) { Tag = P.Value; break; }
	}
	if (Tag != INT32_MIN) DoAction(Tag);
}

void UDLDialoguePlayer::DoAction(int32 Tag)
{
	UDLDialogueWidgetBase* W = Owner.Get();
	if (!W) return;

	if (Tag >= 0)
	{
		const TArray<FDLDialogueLine> Branch = W->ChooseOption(Tag);
		Lines.SetNum(Current + 1);
		Lines.Append(Branch);
		bWaitingForChoice = false;
		if (Current + 1 < Lines.Num()) ShowLine(Current + 1); else ShowEnd();
		return;
	}
	switch (Tag)
	{
	case TagAccept:  W->AcceptQuest();  ClearButtons(); AddButton(LOCTEXT("Goodbye2", "Goodbye"), TagClose); break;
	case TagTurnIn:  W->TurnInQuest();  ClearButtons(); AddButton(LOCTEXT("Goodbye3", "Goodbye"), TagClose); break;
	case TagDecline: W->DeclineQuest(); break;
	case TagClose:   W->CloseDialogue(); break;
	default:
		if (Tag <= TagOtherBase)
		{
			const int32 i = TagOtherBase - Tag;
			if (View.OtherQuests.IsValidIndex(i)) W->OpenOtherQuest(View.OtherQuests[i]);
		}
		else if (Tag <= TagStoryBase)
		{
			const int32 i = TagStoryBase - Tag;
			if (View.StoryChoices.IsValidIndex(i)) { W->PickStoryChoice(View.StoryChoices[i].Letter); ClearButtons(); }
		}
		break;
	}
}

void UDLDialoguePlayer::Tick(float DeltaTime)
{
	if (!bActive) return;
	UDLDialogueWidgetBase* W = Owner.Get();
	APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
	const UWorld* World = W ? W->GetWorld() : nullptr;
	if (!PC || !World) return;

	// Typewriter
	if (Shown < FullText.Len())
	{
		Shown = FMath::Min<float>(FullText.Len(), Shown + DeltaTime * UDLVoiceoverSettings::Get()->TypewriterCharsPerSecond);
		LineText->SetText(FText::FromString(FullText.Left(FMath::FloorToInt(Shown))));
	}

	// Keys (read directly, like the Royal UI windows, so no new input assets are needed)
	if (PC->WasInputKeyJustPressed(EKeys::Escape)) { W->CloseDialogue(); return; }
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom))
	{
		Advance();
		return;
	}
	if (bWaitingForChoice || bAtEnd)
	{
		// 1..4 pick an answer or end button
		static const FKey Num[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
		if (bWaitingForChoice && Current >= 0 && Lines.IsValidIndex(Current))
		{
			for (int32 i = 0; i < 4 && i < Lines[Current].Options.Num(); ++i)
			{
				if (PC->WasInputKeyJustPressed(Num[i])) { DoAction(i); return; }
			}
		}
		return;
	}

	// Auto-advance when the voice (or the silent timer) is done
	if (UDLVoiceoverSubsystem::IsAutoAdvanceEnabled() && Shown >= FullText.Len() && LineEndsAt > 0.0 && World->GetTimeSeconds() >= LineEndsAt)
	{
		const UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(W);
		if (!VO || !VO->IsDialogueLinePlaying()) Advance();
	}
}

void UDLDialoguePlayer::SetCursor(bool bShow)
{
	UDLDialogueWidgetBase* W = Owner.Get();
	APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
	if (!PC) return;
	if (bShow)
	{
		bCursorWasShown = PC->bShowMouseCursor;
		if (!bCursorWasShown)
		{
			PC->SetShowMouseCursor(true);
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(Mode);
		}
	}
	else if (!bCursorWasShown)
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
		bCursorWasShown = true;
	}
}

#undef LOCTEXT_NAMESPACE
