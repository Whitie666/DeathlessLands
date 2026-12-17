// Server standings are published by the game state. Only the visible page owns Slate rows.
#pragma once

#include "CoreMinimal.h"
#include "UI/Shell/DLWindowBase.h"
#include "DLLeaderboardWindow.generated.h"

class ADLLeaderboardState;
class SVerticalBox;
class STextBlock;
class SButton;
class SHorizontalBox;

UCLASS()
class DEATHLESSLANDS_API UDLLeaderboardWindow : public UDLWindowBase
{
	GENERATED_BODY()

protected:
	virtual FText GetTitle() const override;
	virtual FText GetSubTitle() const override;
	virtual FVector2D GetWindowSize() const override { return FVector2D(1160.f, 0.f); }
	virtual bool WantsBlur() const override { return false; }
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	void Refresh();
	void TurnPage(int32 Direction);
	FTimerHandle RefreshTimer;
	TWeakObjectPtr<ADLLeaderboardState> LastState;
	int32 Revision = INDEX_NONE;
	int32 Page = 0;
	int32 LastPage = 0;
	int32 ShownPage = INDEX_NONE;
	TSharedPtr<SVerticalBox> Standings;
	TSharedPtr<STextBlock> Range;
	TSharedPtr<SHorizontalBox> Pager;
	TSharedPtr<SButton> Previous;
	TSharedPtr<SButton> Next;
};
