// DeathlessLands - see header.
// Polls the death component at 4 Hz while a hero exists (and 10 Hz while downed) through DLHUDAdapters, so this file
// does not depend on the core-systems pack. The death component's state and deadline are replicated.

#include "HUD/DLReviveWidget.h"
#include "HUD/DLHUDAdapters.h"
#include "HUD/DLHUDBar.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLHUDRevive"

void UDLReviveWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RingMID = CountdownRing ? CountdownRing->GetDynamicMaterial() : nullptr;
	if (FreeReviveButton) { FreeReviveButton->OnClicked.AddUniqueDynamic(this, &UDLReviveWidget::HandleFreeReviveClicked); }
	if (LostPanel) { LostPanel->SetVisibility(ESlateVisibility::Collapsed); }
}

void UDLReviveWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(PollTimer); }
	Super::NativeDestruct();
}

void UDLReviveWidget::NativeHeroChanged(APawn* InHero, UAbilitySystemComponent* /*ASC*/)
{
	Hero = InHero;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (InHero)
	{
		World->GetTimerManager().SetTimer(PollTimer, FTimerDelegate::CreateUObject(this, &UDLReviveWidget::Poll), 0.25f, true);
		Poll();
	}
	else if (LifeState != 2)
	{
		// Pawn gone while not permanently dead (travel, respawn): hide. A dead hero keeps the "lost" panel.
		World->GetTimerManager().ClearTimer(PollTimer);
		LifeState = 0;
		RefreshVisibility();
	}
}

void UDLReviveWidget::Poll()
{
	int32 State = 0, Free = 0;
	float Left = 0.f;
	if (!DLHUDAdapters::GetLifeState(Hero.Get(), State, Left, Free))
	{
		return;
	}
	const int32 Old = LifeState;
	LifeState = State;
	if (State != Old)
	{
		if (State == 1) { OnDowned(); }
		else if (State == 0 && Old == 1) { OnRevived(); }
		else if (State == 2) { OnHeroLost(); }
		if (LostPanel) { LostPanel->SetVisibility(State == 2 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
		if (TitleText) { TitleText->SetText(State == 2 ? LOCTEXT("Lost", "YOUR HERO IS LOST") : LOCTEXT("Fallen", "YOU HAVE FALLEN")); }
		RefreshVisibility();
		// Faster updates only while the clock is running
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(PollTimer, FTimerDelegate::CreateUObject(this, &UDLReviveWidget::Poll), State == 1 ? 0.1f : 0.25f, true);
		}
	}
	if (State != 1)
	{
		return;
	}

	CountdownText->SetText(DLFormatSeconds(Left, false));
	const bool bUrgent = Left < 10.f;
	CountdownText->SetColorAndOpacity(bUrgent ? UrgentColor : NormalColor);
	if (RingMID)
	{
		RingMID->SetScalarParameterValue(TEXT("Sweep"), 1.f - FMath::Clamp(Left / FMath::Max(WindowSeconds, 1.f), 0.f, 1.f));
		RingMID->SetVectorParameterValue(TEXT("KindColor"), bUrgent ? UrgentColor : NormalColor);
	}
	if (FreeReviveButton)
	{
		FreeReviveButton->SetVisibility(Free > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (FreeReviveText)
	{
		FreeReviveText->SetText(FText::Format(LOCTEXT("Free", "Rise again ({0} free {0}|plural(one=revive,other=revives) left)"), Free));
	}
	if (HintText)
	{
		HintText->SetText(Free > 0 ? LOCTEXT("HintFree", "An ally with Revive can also bring you back.")
			: LOCTEXT("HintNone", "No free revive left. Only an ally's Revive can save you."));
	}
}

void UDLReviveWidget::UseFreeRevive()
{
	if (LifeState == 1)
	{
		DLHUDAdapters::RequestUseFreeRevive(Hero.Get());
	}
}

void UDLReviveWidget::HandleFreeReviveClicked()
{
	UseFreeRevive();
}

void UDLReviveWidget::NativeEditModeChanged(bool bEditing)
{
	if (bEditing && LifeState == 0)
	{
		CountdownText->SetText(FText::FromString(TEXT("0:42")));
	}
}

#undef LOCTEXT_NAMESPACE
