// Bottom-centre subtitle line for barks (built in C++, no WBP needed). One per local player, made by
// UDLVoiceoverSubsystem on first use. Never takes clicks.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DLSubtitleWidget.generated.h"

class UTextBlock;
class UBorder;

UCLASS()
class DEATHLESSLANDS_API UDLSubtitleWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void ShowLine(const FText& Speaker, const FText& Text, float Seconds);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	UPROPERTY(Transient) TObjectPtr<UBorder> Box;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Line;
	double HideAt = 0.0;
};
