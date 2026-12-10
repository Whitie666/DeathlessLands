#include "Online/DLPartyUISubsystem.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Online/DLSocialComponent.h"
#include "Online/DLPartyComponent.h"
#include "Online/DLOnlineSettings.h"
#include "Online/DLDiscordPresenceSubsystem.h"
#include "Characters/DLHeroCharacter.h"
#include "Characters/DLCharacterBase.h"
#include "Game/DLPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/CoreStyle.h"
#include "UI/DLRoyalSlateStyle.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLPartyUI, Log, All);

namespace DLPartyUIPrivate
{
	const FLinearColor DLPartyUIGold(0.86f, 0.70f, 0.38f, 1.f);
	const FLinearColor DLPartyUIParchment(0.90f, 0.86f, 0.76f, 1.f);
	const FLinearColor DLPartyUIPanel(0.03f, 0.025f, 0.02f, 0.90f);

	FString DLPartyUIName(const APlayerState* PS)
	{
		return PS ? PS->GetPlayerName() : FString(TEXT("Someone"));
	}

	UDLPartyUISubsystem* DLPartyUIFromWorld(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->IsLocalController())
		{
			UE_LOG(LogDLPartyUI, Warning, TEXT("DL.Party commands run on a game client (no local player here)."));
			return nullptr;
		}
		return UDLPartyUISubsystem::GetFor(PC);
	}

	FString DLPartyUIJoinArgs(const TArray<FString>& Args)
	{
		return FString::Join(Args, TEXT(" ")).TrimStartAndEnd();
	}
}

// ------------------------------------------------------------------ lifetime

bool UDLPartyUISubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLPartyUISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::Tick));
}

void UDLPartyUISubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	if (UDLSocialComponent* Old = BoundSocial.Get())
	{
		Old->OnGroupInvite.RemoveDynamic(this, &ThisClass::HandleGroupInvite);
		Old->OnGroupMessage.RemoveDynamic(this, &ThisClass::HandleGroupMessage);
	}
	BoundSocial.Reset();
	RemoveToast();
	Super::Deinitialize();
}

UDLPartyUISubsystem* UDLPartyUISubsystem::GetFor(const APlayerController* PC)
{
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	return LP ? LP->GetSubsystem<UDLPartyUISubsystem>() : nullptr;
}

APlayerController* UDLPartyUISubsystem::GetPC() const
{
	ULocalPlayer* LP = GetLocalPlayer();
	UWorld* LPWorld = LP ? LP->GetWorld() : nullptr;
	return LPWorld ? LP->GetPlayerController(LPWorld) : nullptr;
}

UDLSocialComponent* UDLPartyUISubsystem::GetSocial() const
{
	const APlayerController* PC = GetPC();
	return PC ? PC->FindComponentByClass<UDLSocialComponent>() : nullptr;
}

void UDLPartyUISubsystem::EnsureBound()
{
	UDLSocialComponent* Social = GetSocial();
	if (Social == BoundSocial.Get()) { return; }
	if (UDLSocialComponent* Old = BoundSocial.Get())
	{
		Old->OnGroupInvite.RemoveDynamic(this, &ThisClass::HandleGroupInvite);
		Old->OnGroupMessage.RemoveDynamic(this, &ThisClass::HandleGroupMessage);
	}
	BoundSocial = Social;
	PendingFrom.Reset(); // new PlayerController (map travel): an old invite is gone with the old server
	if (Social)
	{
		Social->OnGroupInvite.AddUniqueDynamic(this, &ThisClass::HandleGroupInvite);
		Social->OnGroupMessage.AddUniqueDynamic(this, &ThisClass::HandleGroupMessage);
	}
}

bool UDLPartyUISubsystem::Tick(float DeltaTime)
{
	EnsureBound();
	const double Now = FPlatformTime::Seconds();
	if (PendingFrom.IsValid() && Now > PendingExpireTime) { PendingFrom.Reset(); }
	if (!PendingFrom.IsValid() && PendingExpireTime > 0.0 && Now > PendingExpireTime) { PendingExpireTime = 0.0; }
	if (!Notice.IsEmpty() && Now > NoticeExpireTime) { Notice.Reset(); }

	APlayerController* PC = GetPC();
	const ADLPlayerController* DLPC = Cast<ADLPlayerController>(PC);
	const bool bInMenu = DLPC && (DLPC->IsMenuOpen() || DLPC->IsCreatorOpen());
	if (PC && PC->IsLocalController() && !bInMenu && PC->GetPawn())
	{
		if (HasPendingInvite())
		{
			if (AcceptInviteKey.IsValid() && PC->WasInputKeyJustPressed(AcceptInviteKey)) { AnswerPendingInvite(true); }
			else if (DeclineInviteKey.IsValid() && PC->WasInputKeyJustPressed(DeclineInviteKey)) { AnswerPendingInvite(false); }
		}
		if (InviteNearestKey.IsValid() && PC->WasInputKeyJustPressed(InviteNearestKey)) { InviteNearestOrTarget(); }
	}
	RefreshToast();
	return true;
}

// ------------------------------------------------------------------ events

void UDLPartyUISubsystem::HandleGroupInvite(APlayerState* From, bool bAlliance, float TimeoutSeconds)
{
	if (!From) { return; }
	PendingFrom = From;
	bPendingAlliance = bAlliance;
	const float Timeout = TimeoutSeconds > 0.f ? TimeoutSeconds : UDLOnlineSettings::Get()->InviteTimeoutSeconds;
	PendingExpireTime = FPlatformTime::Seconds() + Timeout;
}

void UDLPartyUISubsystem::HandleGroupMessage(const FString& Message)
{
	if (!Message.IsEmpty()) { ShowNotice(Message); }
}

void UDLPartyUISubsystem::ShowNotice(const FString& Message)
{
	Notice = Message;
	NoticeExpireTime = FPlatformTime::Seconds() + NoticeSeconds;
	UE_LOG(LogDLPartyUI, Log, TEXT("%s"), *Message);
}

bool UDLPartyUISubsystem::HasPendingInvite() const
{
	return PendingFrom.IsValid() && FPlatformTime::Seconds() <= PendingExpireTime;
}

// ------------------------------------------------------------------ actions

bool UDLPartyUISubsystem::InviteToParty(APlayerState* Target)
{
	UDLSocialComponent* Social = GetSocial();
	const APlayerController* PC = GetPC();
	if (!Social || !Target) { return false; }
	if (PC && Target == PC->PlayerState) { ShowNotice(TEXT("You can't invite yourself.")); return false; }
	Social->Server_InviteToParty(Target);
	ShowNotice(FString::Printf(TEXT("Party invite sent to %s."), *DLPartyUIPrivate::DLPartyUIName(Target)));
	return true;
}

bool UDLPartyUISubsystem::InviteToAlliance(APlayerState* Target)
{
	UDLSocialComponent* Social = GetSocial();
	const APlayerController* PC = GetPC();
	if (!Social || !Target) { return false; }
	if (PC && Target == PC->PlayerState) { ShowNotice(TEXT("You can't invite yourself.")); return false; }
	Social->Server_InviteToAlliance(Target);
	ShowNotice(FString::Printf(TEXT("Alliance invite sent to %s."), *DLPartyUIPrivate::DLPartyUIName(Target)));
	return true;
}

APlayerState* UDLPartyUISubsystem::FindPlayerByName(const FString& PlayerName) const
{
	const FString Wanted = PlayerName.TrimStartAndEnd();
	const APlayerController* PC = GetPC();
	const UWorld* PCWorld = PC ? PC->GetWorld() : nullptr;
	const AGameStateBase* GS = PCWorld ? PCWorld->GetGameState() : nullptr;
	if (!GS || Wanted.IsEmpty()) { return nullptr; }
	if (Wanted.IsNumeric())
	{
		const int32 Index = FCString::Atoi(*Wanted);
		if (GS->PlayerArray.IsValidIndex(Index)) { return GS->PlayerArray[Index].Get(); }
	}
	APlayerState* Prefix = nullptr;
	int32 PrefixHits = 0;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!PS) { continue; }
		const FString N = PS->GetPlayerName();
		if (N.Equals(Wanted, ESearchCase::IgnoreCase)) { return PS; }
		if (N.StartsWith(Wanted, ESearchCase::IgnoreCase)) { Prefix = PS; ++PrefixHits; }
	}
	return PrefixHits == 1 ? Prefix : nullptr;
}

bool UDLPartyUISubsystem::InviteByName(const FString& PlayerName, bool bAlliance)
{
	APlayerState* Target = FindPlayerByName(PlayerName);
	if (!Target) { ShowNotice(FString::Printf(TEXT("No player called \"%s\" here."), *PlayerName)); return false; }
	return bAlliance ? InviteToAlliance(Target) : InviteToParty(Target);
}

bool UDLPartyUISubsystem::InviteNearestOrTarget()
{
	const APlayerController* PC = GetPC();
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (!Me) { return false; }

	// 1) The Tab target, when it is another player's hero.
	if (const ADLHeroCharacter* MyHero = Cast<ADLHeroCharacter>(Me))
	{
		const ADLCharacterBase* Target = MyHero->GetCurrentTarget();
		APlayerState* TargetPS = Target ? Target->GetPlayerState() : nullptr;
		if (TargetPS && TargetPS != PC->PlayerState) { return InviteToParty(TargetPS); }
	}

	// 2) The nearest other player within range who is not already in my party.
	const UWorld* PCWorld = PC->GetWorld();
	const AGameStateBase* GS = PCWorld ? PCWorld->GetGameState() : nullptr;
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(PC);
	APlayerState* Best = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(InviteRange_m) * 100.0);
	if (GS)
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			const APawn* Other = PS ? PS->GetPawn() : nullptr;
			if (!Other || PS == PC->PlayerState) { continue; }
			if (Parties && Parties->AreInSameParty(PC->PlayerState, PS)) { continue; }
			const double D = FVector::DistSquared(Me->GetActorLocation(), Other->GetActorLocation());
			if (D < BestDistSq) { BestDistSq = D; Best = PS; }
		}
	}
	if (!Best)
	{
		ShowNotice(FString::Printf(TEXT("No other player within %.0f m to invite."), InviteRange_m));
		return false;
	}
	return InviteToParty(Best);
}

bool UDLPartyUISubsystem::AnswerPendingInvite(bool bAccept)
{
	UDLSocialComponent* Social = GetSocial();
	APlayerState* From = PendingFrom.Get();
	if (!Social || !From || !HasPendingInvite()) { ShowNotice(TEXT("No party invite to answer.")); return false; }
	Social->Server_RespondToInvite(From, bPendingAlliance, bAccept);
	ShowNotice(bAccept
		? FString::Printf(TEXT("Joining %s's %s..."), *DLPartyUIPrivate::DLPartyUIName(From), bPendingAlliance ? TEXT("alliance") : TEXT("party"))
		: FString::Printf(TEXT("Declined %s's invite."), *DLPartyUIPrivate::DLPartyUIName(From)));
	PendingFrom.Reset();
	PendingExpireTime = 0.0;
	return true;
}

bool UDLPartyUISubsystem::LeaveParty()
{
	UDLSocialComponent* Social = GetSocial();
	if (!Social) { return false; }
	Social->Server_LeaveParty();
	ShowNotice(TEXT("You left the party."));
	return true;
}

bool UDLPartyUISubsystem::LeaveAlliance()
{
	UDLSocialComponent* Social = GetSocial();
	if (!Social) { return false; }
	Social->Server_LeaveAlliance();
	ShowNotice(TEXT("Your party left the alliance."));
	return true;
}

bool UDLPartyUISubsystem::KickByName(const FString& PlayerName)
{
	UDLSocialComponent* Social = GetSocial();
	APlayerState* Target = FindPlayerByName(PlayerName);
	if (!Social || !Target) { ShowNotice(FString::Printf(TEXT("No player called \"%s\" here."), *PlayerName)); return false; }
	Social->Server_KickFromParty(Target);
	return true;
}

bool UDLPartyUISubsystem::PromoteByName(const FString& PlayerName)
{
	UDLSocialComponent* Social = GetSocial();
	APlayerState* Target = FindPlayerByName(PlayerName);
	if (!Social || !Target) { ShowNotice(FString::Printf(TEXT("No player called \"%s\" here."), *PlayerName)); return false; }
	Social->Server_PromoteToLeader(Target);
	return true;
}

bool UDLPartyUISubsystem::SetAllowDiscordJoin(bool bAllow)
{
	UDLSocialComponent* Social = GetSocial();
	if (!Social) { return false; }
	Social->Server_SetAllowDiscordJoin(bAllow);
	return true;
}

void UDLPartyUISubsystem::ApplySocialSettings()
{
	UDLOnlineUserSettings::Get()->Save();
	ULocalPlayer* LP = GetLocalPlayer();
	if (UDLDiscordPresenceSubsystem* Presence = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr)
	{
		Presence->RefreshFromUserSettings();
	}
}

void UDLPartyUISubsystem::LinkDiscordAccount()
{
	ULocalPlayer* LP = GetLocalPlayer();
	if (UDLDiscordPresenceSubsystem* Presence = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr)
	{
		Presence->LinkDiscordAccount();
	}
}

bool UDLPartyUISubsystem::IsDiscordAvailable() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLDiscordPresenceSubsystem* Presence = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr;
	return Presence && Presence->IsDiscordAvailable();
}

bool UDLPartyUISubsystem::HandleChatCommand(const FString& Line)
{
	const FString L = Line.TrimStartAndEnd();
	FString Verb, Rest;
	if (!L.Split(TEXT(" "), &Verb, &Rest)) { Verb = L; }
	Verb = Verb.ToLower();
	Rest.TrimStartAndEndInline();

	if (Verb == TEXT("/invite") || Verb == TEXT("/inv"))      { Rest.IsEmpty() ? InviteNearestOrTarget() : InviteByName(Rest, false); return true; }
	if (Verb == TEXT("/ainvite"))                              { if (!Rest.IsEmpty()) { InviteByName(Rest, true); } return true; }
	if (Verb == TEXT("/accept") || Verb == TEXT("/join"))     { AnswerPendingInvite(true); return true; }
	if (Verb == TEXT("/decline"))                              { AnswerPendingInvite(false); return true; }
	if (Verb == TEXT("/leave"))                                { LeaveParty(); return true; }
	if (Verb == TEXT("/leavealliance"))                        { LeaveAlliance(); return true; }
	if (Verb == TEXT("/kick"))                                 { if (!Rest.IsEmpty()) { KickByName(Rest); } return true; }
	if (Verb == TEXT("/promote"))                              { if (!Rest.IsEmpty()) { PromoteByName(Rest); } return true; }
	return false;
}

// ------------------------------------------------------------------ Slate toast

void UDLPartyUISubsystem::RefreshToast()
{
	const bool bInvite = HasPendingInvite();
	if (!bShowSlateToast || (!bInvite && Notice.IsEmpty()))
	{
		RemoveToast();
		return;
	}

	FString Title;
	if (bInvite)
	{
		const int32 Secs = FMath::Max(0, FMath::CeilToInt(PendingExpireTime - FPlatformTime::Seconds()));
		Title = FString::Printf(TEXT("%s invites you to their %s (%d s)    [%s] Join    [%s] Decline"),
			*DLPartyUIPrivate::DLPartyUIName(PendingFrom.Get()), bPendingAlliance ? TEXT("alliance") : TEXT("party"), Secs,
			*AcceptInviteKey.GetDisplayName().ToString(), *DeclineInviteKey.GetDisplayName().ToString());
	}

	if (!ToastRoot.IsValid())
	{
		UGameInstance* GI = GetLocalPlayer() ? GetLocalPlayer()->GetGameInstance() : nullptr;
		UGameViewportClient* VC = GI ? GI->GetGameViewportClient() : nullptr;
		if (!VC) { return; }

		TWeakObjectPtr<UDLPartyUISubsystem> WeakThis(this);
		const FSlateFontInfo Font = DLRoyalSlate::DefaultFontStyle("Bold", 15);
		const FSlateFontInfo SmallFont = DLRoyalSlate::DefaultFontStyle("Regular", 13);

		TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f)
			[
				SNew(SButton)
				.OnClicked_Lambda([WeakThis]() { if (WeakThis.IsValid()) { WeakThis->AnswerPendingInvite(true); } return FReply::Handled(); })
				[ SNew(STextBlock).Text(NSLOCTEXT("DLPartyUI", "Join", "Join")).Font(SmallFont) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f)
			[
				SNew(SButton)
				.OnClicked_Lambda([WeakThis]() { if (WeakThis.IsValid()) { WeakThis->AnswerPendingInvite(false); } return FReply::Handled(); })
				[ SNew(STextBlock).Text(NSLOCTEXT("DLPartyUI", "Decline", "Decline")).Font(SmallFont) ]
			];
		ToastButtons = Buttons;

		ToastRoot = SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
			.Padding(FMargin(0.f, 260.f, 0.f, 0.f))
			.Visibility(EVisibility::SelfHitTestInvisible)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(DLPartyUIPrivate::DLPartyUIPanel)
				.Padding(FMargin(18.f, 10.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SAssignNew(ToastTitle, STextBlock).Font(Font).ColorAndOpacity(FSlateColor(DLPartyUIPrivate::DLPartyUIGold))
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						Buttons
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SAssignNew(ToastNotice, STextBlock).Font(SmallFont).ColorAndOpacity(FSlateColor(DLPartyUIPrivate::DLPartyUIParchment))
					]
				]
			];
		VC->AddViewportWidgetContent(ToastRoot.ToSharedRef(), 60);
		LastToastTitle.Reset();
		LastToastNotice.Reset();
		ToastTitle->SetVisibility(EVisibility::Collapsed);
		ToastNotice->SetVisibility(EVisibility::Collapsed);
		ToastButtons->SetVisibility(EVisibility::Collapsed);
	}

	if (Title != LastToastTitle)
	{
		LastToastTitle = Title;
		ToastTitle->SetText(DLLoc::T(Title));   // localization_sk
		ToastTitle->SetVisibility(Title.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		ToastButtons->SetVisibility(Title.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (Notice != LastToastNotice)
	{
		LastToastNotice = Notice;
		ToastNotice->SetText(DLLoc::T(Notice));   // localization_sk
		ToastNotice->SetVisibility(Notice.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
	}
}

void UDLPartyUISubsystem::RemoveToast()
{
	if (!ToastRoot.IsValid()) { return; }
	UGameInstance* GI = GetLocalPlayer() ? GetLocalPlayer()->GetGameInstance() : nullptr;
	if (UGameViewportClient* VC = GI ? GI->GetGameViewportClient() : nullptr)
	{
		VC->RemoveViewportWidgetContent(ToastRoot.ToSharedRef());
	}
	ToastRoot.Reset();
	ToastTitle.Reset();
	ToastNotice.Reset();
	ToastButtons.Reset();
}

// ------------------------------------------------------------------ console (client side, works in dev builds)

namespace DLPartyUIPrivate
{
	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdInvite(TEXT("DL.Party.Invite"),
		TEXT("DL.Party.Invite [Name|PlayerIndex]: invite a player to your party (no argument = Tab target or nearest player)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { Args.Num() == 0 ? P->InviteNearestOrTarget() : P->InviteByName(DLPartyUIJoinArgs(Args), false); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdAllianceInvite(TEXT("DL.Party.AllianceInvite"),
		TEXT("DL.Party.AllianceInvite <Name|PlayerIndex>: invite that player's party into your alliance (leader only)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { if (Args.Num() > 0) { P->InviteByName(DLPartyUIJoinArgs(Args), true); } }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdAccept(TEXT("DL.Party.Accept"),
		TEXT("DL.Party.Accept: accept the open party or alliance invite"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { P->AnswerPendingInvite(true); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdDecline(TEXT("DL.Party.Decline"),
		TEXT("DL.Party.Decline: decline the open party or alliance invite"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { P->AnswerPendingInvite(false); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdLeave(TEXT("DL.Party.Leave"),
		TEXT("DL.Party.Leave: leave your party"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { P->LeaveParty(); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdLeaveAlliance(TEXT("DL.Party.LeaveAlliance"),
		TEXT("DL.Party.LeaveAlliance: take your party out of its alliance (leader only)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { P->LeaveAlliance(); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdKick(TEXT("DL.Party.Kick"),
		TEXT("DL.Party.Kick <Name|PlayerIndex>: remove a member from your party (leader only)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { if (Args.Num() > 0) { P->KickByName(DLPartyUIJoinArgs(Args)); } }
		}));

	static FAutoConsoleCommandWithWorldAndArgs DLPartyUICmdPromote(TEXT("DL.Party.Promote"),
		TEXT("DL.Party.Promote <Name|PlayerIndex>: make a member the party leader (leader only)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLPartyUISubsystem* P = DLPartyUIFromWorld(World)) { if (Args.Num() > 0) { P->PromoteByName(DLPartyUIJoinArgs(Args)); } }
		}));

	static FAutoConsoleCommandWithWorld DLPartyUICmdList(TEXT("DL.Party.List"),
		TEXT("DL.Party.List: print every player with index, party and leader flag to the log"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
			const UDLPartyComponent* Parties = UDLPartyComponent::Get(World);
			if (!GS) { return; }
			for (int32 i = 0; i < GS->PlayerArray.Num(); ++i)
			{
				const APlayerState* PS = GS->PlayerArray[i].Get();
				if (!PS) { continue; }
				bool bFound = false;
				const FDLParty Party = Parties ? Parties->GetPartyOf(PS, bFound) : FDLParty();
				UE_LOG(LogDLPartyUI, Display, TEXT("[%d] %s  party=%s%s%s"), i, *PS->GetPlayerName(),
					bFound ? *Party.PartyId.ToString(EGuidFormats::Short) : TEXT("-"),
					(bFound && Party.Leader == PS) ? TEXT(" (leader)") : TEXT(""),
					(bFound && Party.AllianceId.IsValid()) ? TEXT(" alliance") : TEXT(""));
			}
		}));
}
