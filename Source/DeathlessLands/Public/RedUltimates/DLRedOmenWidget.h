// DeathlessLands - Red Omen panel: the hero's red ultimate, its signature, the upgrades taken and the omen tiers
// (24 ultimate, 29-49 upgrades) with their boss and quest state, plus the effects running now.
// Built in C++ (Slate inside a UUserWidget) in the Royal look (DLRoyalSlate), so it needs no WBP asset.
// Open: right-click the ultimate slot, or the console command DL.RedUlt.Omen.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DLRedOmenWidget.generated.h"

class UDLRedUltimateComponent;
class SBox;
class SWidget;

UCLASS()
class DEATHLESSLANDS_API UDLRedOmenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Bind(UDLRedUltimateComponent* Component);
	void Refresh();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeDestruct() override;

	UFUNCTION() void HandleChanged();

private:
	TSharedRef<SWidget> BuildContent() const;
	void Close();

	TWeakObjectPtr<UDLRedUltimateComponent> Bound;
	TSharedPtr<SBox> Body;
	FTimerHandle TickTimer;
};
