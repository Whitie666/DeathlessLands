// DeathlessLands - ui_panels pack. See header.
#include "Panels/DLChat.h"
#include "Panels/DLPanelBase.h"
#include "Panels/DLPanelsSubsystem.h"
#include "UI/DLRoyalSlateStyle.h"

#include "Characters/DLCharacterBase.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLHUDTypes.h"
#include "Online/DLPartyComponent.h"
#include "Online/DLPartyUISubsystem.h"
#include "Social/DLChatCommandRouter.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogDLChat);

#define LOCTEXT_NAMESPACE "DLChat"

namespace DLChatPrivate
{
	static FAutoConsoleCommandWithWorldAndArgs CmdSay(
		TEXT("DL.Say"), TEXT("DL.Say <line> - types a line into the chat (ui_panels pack), e.g. DL.Say /p hello"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (UDLChatComponent* C = PC ? PC->FindComponentByClass<UDLChatComponent>() : nullptr) C->SubmitLine(FString::Join(Args, TEXT(" ")));
		}));

	/** Printable text only, one line, at most MaxLen characters. */
	static FString Clean(const FString& In, int32 MaxLen)
	{
		FString Out;
		Out.Reserve(FMath::Min(In.Len(), MaxLen));
		for (const TCHAR C : In)
		{
			if (Out.Len() >= MaxLen) break;
			if (FChar::IsWhitespace(C)) Out.AppendChar(TEXT(' '));   // newlines and tabs become spaces
			else if (C >= 32) Out.AppendChar(C);                      // other control characters are dropped
		}
		Out.TrimStartAndEndInline();
		return Out;
	}

	static FLinearColor ChannelColor(EDLChatChannel C)
	{
		switch (C)
		{
		case EDLChatChannel::Party:    return FLinearColor(0.36f, 0.62f, 1.00f, 1.f);   // blue
		case EDLChatChannel::Alliance: return FLinearColor(1.00f, 0.52f, 0.20f, 1.f);   // orange
		case EDLChatChannel::Whisper:  return FLinearColor(0.93f, 0.45f, 0.86f, 1.f);   // pink
		case EDLChatChannel::System:   return DLRoyalSlate::Gold();
		default:                       return DLRoyalSlate::Parchment();
		}
	}

	static FText FormatLine(const FDLChatLine& L)
	{
		const FText Msg = FText::FromString(L.Text);
		const FText From = FText::FromString(L.From);
		switch (L.Channel)
		{
		case EDLChatChannel::System:   return Msg;
		case EDLChatChannel::Party:    return FText::Format(LOCTEXT("LineParty", "[Party] {0}: {1}"), From, Msg);
		case EDLChatChannel::Alliance: return FText::Format(LOCTEXT("LineAlliance", "[Alliance] {0}: {1}"), From, Msg);
		case EDLChatChannel::Whisper:
			return L.To.IsEmpty()
				? FText::Format(LOCTEXT("LineWhisperIn", "{0} whispers: {1}"), From, Msg)
				: FText::Format(LOCTEXT("LineWhisperOut", "To {0}: {1}"), FText::FromString(L.To), Msg);
		default:                       return FText::Format(LOCTEXT("LineAll", "{0}: {1}"), From, Msg);
		}
	}
}

// ================================================================================================ parse

FDLChatParsed FDLChatParsed::Parse(const FString& InLine)
{
	FDLChatParsed R;
	const FString Line = InLine.TrimStartAndEnd();
	if (Line.IsEmpty() || Line == TEXT("/")) return R;

	if (!Line.StartsWith(TEXT("/")))
	{
		R.Kind = EKind::Say;
		R.Channel = EDLChatChannel::All;
		R.Text = Line;
		return R;
	}

	FString Verb = Line, Rest;
	if (Line.Split(TEXT(" "), &Verb, &Rest)) Rest.TrimStartAndEndInline();
	Verb = Verb.Mid(1).ToLower();

	auto Say = [&R, &Rest](EDLChatChannel Channel, const TCHAR* Usage)
	{
		if (Rest.IsEmpty()) { R.Kind = EKind::Usage; R.Text = Usage; return; }
		R.Kind = EKind::Say;
		R.Channel = Channel;
		R.Text = Rest;
	};

	if (Verb == TEXT("s") || Verb == TEXT("say") || Verb == TEXT("all")) { Say(EDLChatChannel::All, TEXT("/s message")); return R; }
	if (Verb == TEXT("p") || Verb == TEXT("party"))                       { Say(EDLChatChannel::Party, TEXT("/p message")); return R; }
	if (Verb == TEXT("a") || Verb == TEXT("alliance"))                    { Say(EDLChatChannel::Alliance, TEXT("/a message")); return R; }
	if (Verb == TEXT("r") || Verb == TEXT("reply"))
	{
		if (Rest.IsEmpty()) { R.Kind = EKind::Usage; R.Text = TEXT("/r message"); return R; }
		R.Kind = EKind::Reply;
		R.Channel = EDLChatChannel::Whisper;
		R.Text = Rest;
		return R;
	}
	if (Verb == TEXT("w") || Verb == TEXT("whisper") || Verb == TEXT("t") || Verb == TEXT("tell"))
	{
		FString Target, Msg;
		if (Rest.StartsWith(TEXT("\"")))
		{
			int32 Close = INDEX_NONE;
			if (Rest.Mid(1).FindChar(TEXT('"'), Close))
			{
				Target = Rest.Mid(1, Close);
				Msg = Rest.Mid(Close + 2);
			}
		}
		else if (!Rest.Split(TEXT(" "), &Target, &Msg))
		{
			Target = Rest;
		}
		Target.TrimStartAndEndInline();
		Msg.TrimStartAndEndInline();
		if (Target.IsEmpty() || Msg.IsEmpty()) { R.Kind = EKind::Usage; R.Text = TEXT("/w Name message"); return R; }
		R.Kind = EKind::Say;
		R.Channel = EDLChatChannel::Whisper;
		R.Target = Target;
		R.Text = Msg;
		return R;
	}
	if (Verb == TEXT("help") || Verb == TEXT("?")) { R.Kind = EKind::Help; return R; }

	R.Kind = EKind::Command;
	R.Text = Line;
	return R;
}

// ================================================================================================ component

UDLChatComponent::UDLChatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

APlayerController* UDLChatComponent::GetPC() const
{
	return Cast<APlayerController>(GetOwner());
}

FString UDLChatComponent::NameOf(const APlayerState* PS)
{
	if (!PS) return FString();
	if (const ADLCharacterBase* C = Cast<ADLCharacterBase>(PS->GetPawn()))
	{
		const FString N = C->GetDisplayName();
		if (!N.IsEmpty()) return N;
	}
	return PS->GetPlayerName();
}

APlayerState* UDLChatComponent::FindPlayerByName(const UObject* WorldContext, const FString& Name)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS || Name.IsEmpty()) return nullptr;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!PS) continue;
		if (NameOf(PS).Equals(Name, ESearchCase::IgnoreCase) || PS->GetPlayerName().Equals(Name, ESearchCase::IgnoreCase)) return PS;
	}
	return nullptr;
}

void UDLChatComponent::AddLine(const FString& From, const FString& To, EDLChatChannel Channel, const FString& Text)
{
	FDLChatLine& L = Lines.AddDefaulted_GetRef();
	L.From = From;
	L.To = To;
	L.Channel = Channel;
	L.Text = Text;
	const int32 Max = FMath::Max(20, UDLPanelSettings::Get()->ChatHistory);
	if (Lines.Num() > Max) Lines.RemoveAt(0, Lines.Num() - Max);
	++Serial;
}

void UDLChatComponent::AddSystemLine(const FString& Text)
{
	if (!Text.IsEmpty()) AddLine(FString(), FString(), EDLChatChannel::System, Text);
}

void UDLChatComponent::ShowHelp()
{
	AddSystemLine(LOCTEXT("Help1", "Chat: just type to talk to everyone.").ToString());
	AddSystemLine(LOCTEXT("Help2", "/p party, /a alliance, /w Name whisper, /r reply, /s everyone.").ToString());
	AddSystemLine(LOCTEXT("Help3", "/invite Name, /accept, /decline, /leave, /kick Name, /promote Name, /duel Name, /yield, /hud.").ToString());
}

void UDLChatComponent::SubmitLine(const FString& Line)
{
	const FDLChatParsed P = FDLChatParsed::Parse(Line);
	switch (P.Kind)
	{
	case FDLChatParsed::EKind::Empty:
		return;
	case FDLChatParsed::EKind::Help:
		ShowHelp();
		return;
	case FDLChatParsed::EKind::Usage:
		AddSystemLine(FText::Format(LOCTEXT("Usage", "Usage: {0}"), FText::FromString(P.Text)).ToString());
		return;
	case FDLChatParsed::EKind::Reply:
		if (LastWhisperFrom.IsEmpty()) { AddSystemLine(LOCTEXT("NoReply", "Nobody has whispered to you yet.").ToString()); return; }
		Server_Say(EDLChatChannel::Whisper, LastWhisperFrom, P.Text);
		return;
	case FDLChatParsed::EKind::Say:
		Server_Say(P.Channel, P.Target, P.Text);
		return;
	case FDLChatParsed::EKind::Command:
	{
		if (UDLChatCommandRouter::RouteChatLine(GetOwner(), P.Text)) return;          // /duel, /yield, /hud ...
		if (UDLPartyUISubsystem* UI = UDLPartyUISubsystem::GetFor(GetPC()))
		{
			if (UI->HandleChatCommand(P.Text)) return;                                   // /invite, /accept, /leave ...
		}
		AddSystemLine(FText::Format(LOCTEXT("Unknown", "Unknown command {0}. Type /help."), FText::FromString(P.Text.Left(32))).ToString());
		return;
	}
	}
}

void UDLChatComponent::Server_Say_Implementation(EDLChatChannel Channel, const FString& Target, const FString& InText)
{
	APlayerController* PC = GetPC();
	APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
	UWorld* World = GetWorld();
	if (!PS || !World || Channel == EDLChatChannel::System) return;

	const UDLPanelSettings* Cfg = UDLPanelSettings::Get();
	const FString Text = DLChatPrivate::Clean(InText, FMath::Clamp(Cfg->ChatMaxLength, 20, 1000));
	if (Text.IsEmpty()) return;

	// Rate limit per player.
	const double Now = World->GetRealTimeSeconds();
	RecentSays.RemoveAll([Now, Cfg](double T) { return Now - T > Cfg->ChatRateWindow; });
	if (RecentSays.Num() >= FMath::Max(1, Cfg->ChatRateLines))
	{
		Client_Receive(FString(), FString(), EDLChatChannel::System, LOCTEXT("TooFast", "You are sending messages too fast.").ToString());
		return;
	}
	RecentSays.Add(Now);

	const FString From = NameOf(PS);
	TArray<APlayerState*> To;
	FString EchoTo;

	switch (Channel)
	{
	case EDLChatChannel::All:
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* Other = It->Get()) To.AddUnique(Other->PlayerState.Get());
		}
		break;
	case EDLChatChannel::Party:
	case EDLChatChannel::Alliance:
	{
		const bool bAlliance = Channel == EDLChatChannel::Alliance;
		UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
		if (Parties) To = Parties->GetGroupMembers(PS, bAlliance);
		if (To.Num() <= 1)
		{
			Client_Receive(FString(), FString(), EDLChatChannel::System, bAlliance
				? LOCTEXT("NoAlliance", "You are not in an alliance.").ToString()
				: LOCTEXT("NoParty", "You are not in a party.").ToString());
			return;
		}
		To.AddUnique(PS);
		break;
	}
	case EDLChatChannel::Whisper:
	{
		APlayerState* TargetPS = FindPlayerByName(this, Target);
		if (!TargetPS)
		{
			Client_Receive(FString(), FString(), EDLChatChannel::System,
				FText::Format(LOCTEXT("NoTarget", "No hero named {0} is online."), FText::FromString(Target.Left(40))).ToString());
			return;
		}
		if (TargetPS != PS) To.Add(TargetPS);
		EchoTo = NameOf(TargetPS);
		break;
	}
	default:
		return;
	}

	const FString Arrow = EchoTo.IsEmpty() ? FString() : FString(TEXT(" -> ")) + EchoTo;
	UE_LOG(LogDLChat, Log, TEXT("[%s] %s%s: %s"), *UEnum::GetValueAsString(Channel), *From, *Arrow, *Text);

	for (APlayerState* R : To)
	{
		APlayerController* RPC = R ? Cast<APlayerController>(R->GetOwner()) : nullptr;
		if (!RPC) continue;
		UDLChatComponent* RC = RPC->FindComponentByClass<UDLChatComponent>();
		if (!RC) continue;
		RC->Client_Receive(From, FString(), Channel, Text);
	}
	if (Channel == EDLChatChannel::Whisper) Client_Receive(From, EchoTo, Channel, Text);   // "To Name: ..."
}

void UDLChatComponent::Client_Receive_Implementation(const FString& From, const FString& To, EDLChatChannel Channel, const FString& Text)
{
	if (Channel == EDLChatChannel::Whisper && To.IsEmpty() && !From.IsEmpty()) LastWhisperFrom = From;
	AddLine(From, To, Channel, Text);
}

// ================================================================================================ chat box

void UDLChatBoxWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Build();
}

void UDLChatBoxWidget::Build()
{
	if (!WidgetTree || Panel) return;
	const FVector2D Size = UDLPanelSettings::Get()->ChatSize;

	USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DLChat_Size"));
	Box->SetWidthOverride(FMath::Max(240.f, Size.X));
	Box->SetHeightOverride(FMath::Max(120.f, Size.Y));
	WidgetTree->RootWidget = Box;

	Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DLChat_Panel"));
	Panel->SetBrush(*DLRoyalSlate::Panel());
	Panel->SetPadding(FMargin(16.f, 10.f));
	Box->SetContent(Panel);

	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLChat_V"));
	Panel->SetContent(V);

	Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("DLChat_Scroll"));
	Scroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Scroll)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLChat_List"));
	Scroll->AddChild(List);

	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DLChat_InputRow"));
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(InputRow)) S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	SlashLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DLChat_Slash"));
	SlashLabel->SetText(FText::FromString(TEXT("/")));
	SlashLabel->SetFont(DLRoyalSlate::BodyFont(14, true));
	SlashLabel->SetColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()));
	SlashLabel->SetVisibility(ESlateVisibility::Collapsed);
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(SlashLabel)) { S->SetVerticalAlignment(VAlign_Center); S->SetPadding(FMargin(2.f, 0.f, 6.f, 0.f)); }

	Input = WidgetTree->ConstructWidget<UDLRoyalTextInput>(UDLRoyalTextInput::StaticClass(), TEXT("DLChat_Input"));
	Input->Hint = LOCTEXT("Hint", "Say something... (/help)");
	Input->FontSize = 13;
	TWeakObjectPtr<UDLChatBoxWidget> WeakThis(this);
	Input->OnCommit = [WeakThis](const FString& Text, bool bEnter)
	{
		if (UDLChatBoxWidget* Self = WeakThis.Get()) Self->Commit(Text, bEnter);
	};
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(Input)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Input->SetVisibility(ESlateVisibility::Collapsed);

	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UpdateLook();
}

void UDLChatBoxWidget::ApplyHUDLayout()
{
	FDLHUDElementLayout L;
	if (const UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetOwningPlayer()))
	{
		L = H->GetLayout(EDLHUDElement::Chat);
	}
	else
	{
		L.Anchor = EDLHUDAnchor::BottomLeft;
		L.Position = FVector2D(24.f, -24.f);
	}

	const int32 A = static_cast<int32>(L.Anchor);
	const FVector2D Pivot((A % 3) * 0.5f, (A / 3) * 0.5f);
	// hud_menus_help: SetPositionInViewport resets the anchors to the top left, so it has to come first (the chat box
	// anchored bottom left ended up above the top edge of the screen).
	SetPositionInViewport(L.Position, false);   // reference units = Slate units
	SetAnchorsInViewport(FAnchors(Pivot.X, Pivot.Y));
	SetAlignmentInViewport(Pivot);
	SetRenderTransformPivot(Pivot);
	SetRenderScale(FVector2D(FMath::Clamp(L.Scale, 0.4f, 2.5f)));
	bLayoutVisible = L.bVisible;
	LayoutKey = FString::Printf(TEXT("%d|%.1f|%.1f|%.2f|%.2f|%d"), A, L.Position.X, L.Position.Y, L.Scale, L.Opacity, L.bVisible ? 1 : 0);
	SetRenderOpacity(FMath::Clamp(L.Opacity, 0.2f, 1.f));
	UpdateLook();
}

void UDLChatBoxWidget::UpdateLook()
{
	if (!Panel) return;
	// Idle: soft, see-through panel; typing: full panel. Old lines fade so the box doesn't sit on the screen all the time.
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;
	const bool bRecent = Now - LastLineAt < 15.0;
	Panel->SetBrushColor(FLinearColor(1.f, 1.f, 1.f, bTyping ? 0.92f : (bRecent ? 0.55f : 0.0f)));
	if (List) List->SetRenderOpacity(bTyping || bRecent ? 1.f : 0.35f);

	const bool bShow = bTyping || bLayoutVisible;
	const ESlateVisibility Want = bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
	// UDLPanelsSubsystem collapses the box while the HUD is hidden (F10); leave that alone.
	const UDLPanelsSubsystem* PS = UDLPanelsSubsystem::GetFor(GetOwningPlayer());
	if (!(PS && PS->IsHUDHidden()) && GetVisibility() != Want) SetVisibility(Want);
}

void UDLChatBoxWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	APlayerController* PC = GetOwningPlayer();
	UDLChatComponent* Chat = PC ? PC->FindComponentByClass<UDLChatComponent>() : nullptr;
	if (Chat && Chat->GetSerial() != ShownSerial) RefreshLines(Chat);

	LayoutCheck -= InDeltaTime;
	if (LayoutCheck <= 0.f)
	{
		LayoutCheck = 0.5f;
		// Follow the HUD edit mode / profile changes for the Chat element.
		if (const UDLHUDSubsystem* H = UDLHUDSubsystem::Get(PC))
		{
			const FDLHUDElementLayout L = H->GetLayout(EDLHUDElement::Chat);
			const FString Key = FString::Printf(TEXT("%d|%.1f|%.1f|%.2f|%.2f|%d"), static_cast<int32>(L.Anchor), L.Position.X, L.Position.Y, L.Scale, L.Opacity, L.bVisible ? 1 : 0);
			if (Key != LayoutKey) ApplyHUDLayout();
		}
		UpdateLook();
	}
}

void UDLChatBoxWidget::RefreshLines(UDLChatComponent* Chat)
{
	if (!List || !WidgetTree) return;
	ShownSerial = Chat->GetSerial();
	List->ClearChildren();
	for (const FDLChatLine& L : Chat->GetLines())
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(DLChatPrivate::FormatLine(L));
		T->SetFont(DLRoyalSlate::BodyFont(13, false));
		T->SetColorAndOpacity(FSlateColor(DLChatPrivate::ChannelColor(L.Channel)));
		T->SetShadowOffset(FVector2D(1.f, 1.f));
		T->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		T->SetAutoWrapText(true);
		if (UVerticalBoxSlot* S = List->AddChildToVerticalBox(T)) S->SetPadding(FMargin(0.f, 1.f));
	}
	if (Scroll) Scroll->ScrollToEnd();
	if (const UWorld* World = GetWorld()) LastLineAt = World->GetRealTimeSeconds();
	UpdateLook();
}

void UDLChatBoxWidget::BeginTyping(APlayerController* PC, bool bCommand)
{
	if (!Input || !PC) return;
	bTyping = true;
	bCommandMode = bCommand;
	SlashLabel->SetVisibility(bCommand ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Input->SetVisibility(ESlateVisibility::Visible);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Input->SetText(FString());
	Input->BeginTyping(PC);
	UpdateLook();
}

void UDLChatBoxWidget::Commit(const FString& Text, bool bEnter)
{
	if (!bTyping) return;   // focus loss after Enter commits a second time
	FString Line = Text.TrimStartAndEnd();
	if (bEnter && !Line.IsEmpty())
	{
		if (bCommandMode && !Line.StartsWith(TEXT("/"))) Line = TEXT("/") + Line;
		if (UDLChatComponent* Chat = GetOwningPlayer() ? GetOwningPlayer()->FindComponentByClass<UDLChatComponent>() : nullptr)
		{
			Chat->SubmitLine(Line);
		}
	}
	EndTyping();
}

void UDLChatBoxWidget::EndTyping()
{
	if (!bTyping) return;
	bTyping = false;
	bCommandMode = false;
	if (Input)
	{
		Input->SetText(FString());
		Input->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (SlashLabel) SlashLabel->SetVisibility(ESlateVisibility::Collapsed);
	UpdateLook();
	if (UDLPanelsSubsystem* S = UDLPanelsSubsystem::GetFor(GetOwningPlayer())) S->OnChatTypingEnded();
}

#undef LOCTEXT_NAMESPACE
