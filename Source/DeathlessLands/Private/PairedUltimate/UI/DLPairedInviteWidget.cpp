#include "PairedUltimate/UI/DLPairedInviteWidget.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "GameFramework/GameStateBase.h"

#define LOCTEXT_NAMESPACE "DLPaired"

void UDLPairedInviteWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (AcceptButton) { AcceptButton->OnClicked.AddDynamic(this, &UDLPairedInviteWidget::HandleAcceptClicked); }
	if (DeclineButton) { DeclineButton->OnClicked.AddDynamic(this, &UDLPairedInviteWidget::HandleDeclineClicked); }
	if (BlockButton) { BlockButton->OnClicked.AddDynamic(this, &UDLPairedInviteWidget::HandleBlockClicked); }
	if (!Paired.IsValid()) { BindTo(UDLPairedUltimateComponent::FindFor(GetOwningPlayer())); }
	if (!Paired.IsValid() && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(BindRetryTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (!Paired.IsValid()) { BindTo(UDLPairedUltimateComponent::FindFor(GetOwningPlayer())); }
			if (Paired.IsValid() && GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(BindRetryTimer); }
		}), 0.5f, true);
	}
}

void UDLPairedInviteWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(BindRetryTimer); }
	Super::NativeDestruct();
}

void UDLPairedInviteWidget::BindTo(UDLPairedUltimateComponent* Component)
{
	if (!Component || Paired.Get() == Component) { return; }
	if (UDLPairedUltimateComponent* Old = Paired.Get())
	{
		Old->OnInviteReceived.RemoveDynamic(this, &UDLPairedInviteWidget::HandleInvite);
		Old->OnInviteClosed.RemoveDynamic(this, &UDLPairedInviteWidget::HandleClosed);
	}
	Paired = Component;
	Component->OnInviteReceived.AddDynamic(this, &UDLPairedInviteWidget::HandleInvite);
	Component->OnInviteClosed.AddDynamic(this, &UDLPairedInviteWidget::HandleClosed);
	if (Component->HasIncomingInvite()) { HandleInvite(Component->GetIncomingInvite()); }
}

void UDLPairedInviteWidget::HandleInvite(const FDLPairedInviteView& Invite)
{
	Current = Invite;
	if (TitleText) { TitleText->SetText(FText::Format(LOCTEXT("InviteTitle", "{0} invites you to a Paired Ultimate"), Invite.FromName)); }
	if (ComboNameText) { ComboNameText->SetText(Invite.ComboName); }
	if (ComboSummaryText) { ComboSummaryText->SetText(Invite.ComboSummary); }
	if (StyleText)
	{
		StyleText->SetText(Invite.Touch == EDLTouchLevel::Flirty ? LOCTEXT("StyleFlirty", "Style: Flirty") : LOCTEXT("StyleSweet", "Style: Sweet"));
	}
	if (AlwaysAcceptCheck)
	{
		AlwaysAcceptCheck->SetIsChecked(false);
		AlwaysAcceptCheck->SetToolTipText(FText::Format(LOCTEXT("AlwaysTip", "Skip this prompt for {0} from now on. Undo in Settings > Gameplay."), Invite.FromName));
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (AcceptButton) { AcceptButton->SetVisibility(ESlateVisibility::Visible); }
	if (DeclineButton) { DeclineButton->SetVisibility(ESlateVisibility::Visible); }
	if (BlockButton) { BlockButton->SetVisibility(ESlateVisibility::Visible); }
	OnShow(Invite);
}

void UDLPairedInviteWidget::HandleClosed(const FDLPairedInviteView& Invite)
{
	if (Invite.InviteId != Current.InviteId) { return; }
	Current = FDLPairedInviteView();
	OnHide(); // BP fades out, then collapses (or collapse here if no animation)
	SetVisibility(ESlateVisibility::Collapsed);
}

void UDLPairedInviteWidget::Accept()
{
	if (UDLPairedUltimateComponent* P = Paired.Get()) { P->AnswerInvite(true, AlwaysAcceptCheck && AlwaysAcceptCheck->IsChecked(), false); }
}

void UDLPairedInviteWidget::Decline()
{
	if (UDLPairedUltimateComponent* P = Paired.Get()) { P->AnswerInvite(false, false, false); }
}

void UDLPairedInviteWidget::BlockSender()
{
	if (UDLPairedUltimateComponent* P = Paired.Get()) { P->AnswerInvite(false, false, true); }
}

void UDLPairedInviteWidget::HandleAcceptClicked() { Accept(); }
void UDLPairedInviteWidget::HandleDeclineClicked() { Decline(); }
void UDLPairedInviteWidget::HandleBlockClicked() { BlockSender(); }

float UDLPairedInviteWidget::GetTimeLeftFraction() const
{
	if (Current.InviteId == 0 || Current.TimeoutSec <= 0.f) { return 0.f; }
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : 0.f;
	return FMath::Clamp((Current.ExpiresServerTime - Now) / Current.TimeoutSec, 0.f, 1.f);
}

void UDLPairedInviteWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (Current.InviteId == 0 || !TimerRing) { return; }
	if (UMaterialInstanceDynamic* MID = TimerRing->GetDynamicMaterial()) { MID->SetScalarParameterValue(TEXT("Progress"), GetTimeLeftFraction()); }
}

#undef LOCTEXT_NAMESPACE
