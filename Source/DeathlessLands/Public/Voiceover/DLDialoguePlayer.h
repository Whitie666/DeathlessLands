// Native dialogue window logic for WBP_Dialogue (Royal UI shell: TitleText, CloseButton, Body). Used while the WBP has
// no BP_OnOpened graph, which is the case in live (6 Dec 2026): until now a conversation opened an empty frame.
//
// Shows one line at a time (speaker name + typewriter text), plays its voice line, advances when the voice ends
// (dl.VO.AutoAdvance) or on Space / Enter / E / left click on the text; the first press finishes the typewriter.
// Hero choice lines show their options as buttons; the end of the talk shows Accept / Decline, Complete, the story
// choices, the NPC's other quests, or Goodbye. Esc or the x button closes.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLDialoguePlayer.generated.h"

class UDLDialogueWidgetBase;
class UVerticalBox;
class UHorizontalBox;
class UTextBlock;
class UButton;

UCLASS()
class DEATHLESSLANDS_API UDLDialoguePlayer : public UObject
{
	GENERATED_BODY()
public:
	/** Body: the shell's content box. Title/Close are optional. */
	void Init(UDLDialogueWidgetBase* InOwner, UVerticalBox* InBody, UTextBlock* InTitle, UButton* InClose);
	void Open(const FDLDialogueView& View, const TArray<FDLDialogueLine>& InLines, AActor* InSpeakerActor);
	void Close();
	/** Called from the owner's NativeTick. */
	void Tick(float DeltaTime);
	bool IsActive() const { return bActive; }

private:
	void Build();
	void ShowLine(int32 Index);
	void Advance();
	void FinishTypewriter();
	void ShowEnd();
	void ShowChoiceButtons(const FDLDialogueLine& L);
	void ClearButtons();
	UButton* AddButton(const FText& Label, int32 Tag);
	void SetCursor(bool bShow);
	/** >= 0: hero option; < 0: end button tag. */
	void DoAction(int32 Tag);

	UFUNCTION() void OnTextClicked();
	UFUNCTION() void OnCloseClicked();
	UFUNCTION() void OnButtonClicked();

	TWeakObjectPtr<UDLDialogueWidgetBase> Owner;
	TWeakObjectPtr<UVerticalBox> Body;
	TWeakObjectPtr<UTextBlock> Title;
	TWeakObjectPtr<UButton> CloseButton;
	TWeakObjectPtr<AActor> SpeakerActor;

	UPROPERTY(Transient) TObjectPtr<UTextBlock> SpeakerText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LineText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HintText;
	UPROPERTY(Transient) TObjectPtr<UButton> LineButton;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ButtonBox;
	/** Button -> action tag (>= 0 option index; see EndTags in the cpp). */
	UPROPERTY(Transient) TMap<TObjectPtr<UButton>, int32> ButtonTags;

	FDLDialogueView View;
	TArray<FDLDialogueLine> Lines;
	int32 Current = INDEX_NONE;
	FString FullText;
	float Shown = 0.f;          // typewriter characters shown
	double LineEndsAt = 0.0;    // auto-advance time (voice end + delay)
	bool bWaitingForChoice = false;
	bool bAtEnd = false;
	bool bActive = false;
	bool bBuilt = false;
	bool bCursorWasShown = true;
};
