// DeathlessLands - paired ultimate: trigger, consent and cooldowns. See the header for the flow.
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedLibrary.h"
#include "PairedUltimate/UI/DLPairedInviteWidget.h"
#include "PairedUltimate/DLPairedInviteInput.h"
#include "UI/DLShellFit.h"   // card_draft_royal
#include "Social/DLSocialEvents.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilityEffects.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/UnrealNetwork.h"

#if __has_include("Online/DLPartyComponent.h")
#include "Online/DLPartyComponent.h"
#define DL_PAIRED_WITH_PARTY 1
#else
#define DL_PAIRED_WITH_PARTY 0
#endif

DEFINE_LOG_CATEGORY(LogDLPaired);

namespace DLPairedTags
{
	UE_DEFINE_GAMEPLAY_TAG(State_Paired, "State.Paired");
	UE_DEFINE_GAMEPLAY_TAG(State_PairedInvite, "State.PairedInvite");
	UE_DEFINE_GAMEPLAY_TAG(Event_Paired_Impact, "Event.Paired.Impact");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Paired_Start, "GameplayCue.Paired.Start");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Paired_Burst, "GameplayCue.Paired.Burst");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Paired_Link, "GameplayCue.Paired.Link");
	UE_DEFINE_GAMEPLAY_TAG(Buff_Paired_Heartbound, "Buff.Paired.Heartbound");
	UE_DEFINE_GAMEPLAY_TAG(Buff_Paired_Entwined, "Buff.Paired.Entwined");
}

static const TCHAR* DLPairedPrefsSection = TEXT("DeathlessLands.Paired");

UDLPairedUltimateComponent::UDLPairedUltimateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLPairedUltimateComponent* UDLPairedUltimateComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (const APlayerState* PS = Cast<APlayerState>(Actor)) { return PS->FindComponentByClass<UDLPairedUltimateComponent>(); }
	if (const APawn* P = Cast<APawn>(Actor)) { return P->GetPlayerState() ? P->GetPlayerState()->FindComponentByClass<UDLPairedUltimateComponent>() : nullptr; }
	if (const AController* C = Cast<AController>(Actor)) { return C->PlayerState ? C->PlayerState->FindComponentByClass<UDLPairedUltimateComponent>() : nullptr; }
	return nullptr;
}

FString UDLPairedUltimateComponent::HeroKey(const APlayerState* PS)
{
	if (!PS) { return FString(); }
	const FUniqueNetIdRepl& Id = PS->GetUniqueId();
	return FString::Printf(TEXT("%s|%s"), Id.IsValid() ? *Id.ToString() : TEXT("local"), *PS->GetPlayerName());
}

void UDLPairedUltimateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLPairedUltimateComponent, HeroCooldownEnd); // everyone: the HUD of a nearby inviter greys the F glow
}

void UDLPairedUltimateComponent::BeginPlay()
{
	Super::BeginPlay();
	DLPairedLocalSetup();
}

void UDLPairedUltimateComponent::DLPairedLocalSetup()
{
	const APlayerState* PS = GetPS();
	const APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
	if (PC && PC->IsLocalController())
	{
		LoadLocalPrefs();
		if (!GetOwner()->HasAuthority()) { Server_SetPrefs(Prefs); }
		else if (UDLSkillComponent* Sk = GetSkills()) { Sk->Server_SetPairedOptIn(Prefs.bAllowInvites); } // listen host: runs locally
		GetWorld()->GetTimerManager().SetTimer(CandidateTimer, this, &UDLPairedUltimateComponent::CandidateTick, 0.25f, true);
		return;
	}
	// R5 smoke test (candidate=none on a client): a client can receive its own PlayerState before its owner (the
	// PlayerController) is mapped, so at BeginPlay the owner is null and the candidate timer and the prefs never
	// started. Retry for a while; remote players' PlayerStates (owner never local) stop after the retries.
	if (GetOwner() && GetOwner()->GetNetMode() == NM_Client && LocalSetupRetries < 40)
	{
		++LocalSetupRetries;
		FTimerHandle Retry;
		GetWorld()->GetTimerManager().SetTimer(Retry, FTimerDelegate::CreateUObject(this, &UDLPairedUltimateComponent::DLPairedLocalSetup), 0.25f, false);
	}
}

void UDLPairedUltimateComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(CandidateTimer);
		W->GetTimerManager().ClearTimer(ExpireTimer);
		W->GetTimerManager().ClearTimer(LinkTimer);
	}
	if (InviteWidget) { InviteWidget->RemoveFromParent(); InviteWidget = nullptr; }
	if (GetOwner() && GetOwner()->HasAuthority() && bLinkActive) { SetLinkActive(false); }
	// Leaving with an invite open: close it on the other side.
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (PendingOutgoing.IsValid()) { ResolveInvite(EDLPairedReply::Cancelled, false, false); }
		if (UDLPairedUltimateComponent* From = FindFor(PendingIncomingFrom.Get())) { From->ResolveInvite(EDLPairedReply::Unavailable, false, false); }
	}
	Super::EndPlay(Reason);
}

// ============================================================================ helpers
APlayerState* UDLPairedUltimateComponent::GetPS() const { return Cast<APlayerState>(GetOwner()); }
APawn* UDLPairedUltimateComponent::GetPawn() const { const APlayerState* PS = GetPS(); return PS ? PS->GetPawn() : nullptr; }
UDLSkillComponent* UDLPairedUltimateComponent::GetSkills() const { return UDLSkillComponent::FindFor(GetOwner()); }
UAbilitySystemComponent* UDLPairedUltimateComponent::GetASC() const
{
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner())) { return ASC; }
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPawn());
}
float UDLPairedUltimateComponent::ServerNow() const
{
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	return GS ? GS->GetServerWorldTimeSeconds() : (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f);
}
float UDLPairedUltimateComponent::GetCooldownRemaining() const { return FMath::Max(0.f, HeroCooldownEnd - ServerNow()); }

UDLPairedUltimateComponent::FPairHistory& UDLPairedUltimateComponent::History(const APlayerState* Partner)
{
	return Pairs.FindOrAdd(HeroKey(Partner));
}

EDLTouchLevel UDLPairedUltimateComponent::AllowedTouch(const UDLPairedUltimateComponent* Partner) const
{
	const uint8 A = static_cast<uint8>(Prefs.MaxTouch);
	const uint8 B = Partner ? static_cast<uint8>(Partner->Prefs.MaxTouch) : 0;
	return static_cast<EDLTouchLevel>(FMath::Min(A, B));
}

// ============================================================================ eligibility (same rules on client and server)
void UDLPairedUltimateComponent::DLPairedCollectIgnored(const UWorld* World, TArray<const AActor*>& Out)
{
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS) { return; }
	for (const APlayerState* PS : GS->PlayerArray)
	{
		const APawn* P = PS ? PS->GetPawn() : nullptr;
		if (!P) { continue; }
		Out.AddUnique(P);
		TArray<AActor*> Attached;
		P->GetAttachedActors(Attached, /*bResetArray*/ true, /*bRecursivelyIncludeAttachedActors*/ true);
		for (const AActor* Att : Attached) { Out.AddUnique(Att); }
	}
}

bool UDLPairedUltimateComponent::ValidatePair(const APlayerState* PartnerPS, bool bCheckMeter, FString* OutWhy) const
{
	auto Fail = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	const APlayerState* MyPS = GetPS();
	APawn* Me = GetPawn();
	APawn* Other = PartnerPS ? PartnerPS->GetPawn() : nullptr;
	if (!Me || !Other || PartnerPS == MyPS) { return Fail(TEXT("no pawn")); }

	const UDLSkillComponent* MySkills = GetSkills();
	const UDLSkillComponent* OtherSkills = UDLSkillComponent::FindFor(PartnerPS);
	const UDLPairedUltimateComponent* OtherPaired = FindFor(PartnerPS);
	if (!MySkills || !OtherSkills || !OtherPaired) { return Fail(TEXT("missing components")); }

	// Consent layer 1: both have "Allow paired ultimate invites" on.
	if (!MySkills->GetPairedOptIn() || !OtherSkills->GetPairedOptIn()) { return Fail(TEXT("opted out")); }
	// The initiator needs an ultimate in slot 12 and (when asked) a full meter.
	if (MySkills->GetSkillInSlot(UDLSkillComponent::UltimateInput).IsNone()) { return Fail(TEXT("no ultimate")); }
	if (bCheckMeter && MySkills->GetUltimateCharge() < 1.f) { return Fail(TEXT("meter")); }

	if (!UDLSkillCombat::IsAlive(Me) || !UDLSkillCombat::IsAlive(Other)) { return Fail(TEXT("dead")); }
	if (UDLSkillCombat::IsHostile(Me, Other)) { return Fail(TEXT("hostile")); }

#if DL_PAIRED_WITH_PARTY
	if (S->bGroupOnly)
	{
		const UDLPartyComponent* Party = UDLPartyComponent::Get(this);
		if (!Party || !Party->AreAllies(MyPS, PartnerPS)) { return Fail(TEXT("not in group")); }
	}
#endif

	// Cooldowns (hero cooldown replicates to everyone; pair history is server-only).
	const float Now = ServerNow();
	if (HeroCooldownEnd > Now || OtherPaired->HeroCooldownEnd > Now) { return Fail(TEXT("cooldown")); }
	if (GetOwner()->HasAuthority())
	{
		if (const FPairHistory* H = Pairs.Find(HeroKey(PartnerPS)))
		{
			if (H->bMuted) { return Fail(TEXT("muted")); }
			if (H->PairCooldownEnd > Now) { return Fail(TEXT("pair cooldown")); }
			if (H->ReaskBlockedUntil > Now) { return Fail(TEXT("re-ask cooldown")); }
		}
	}

	// States: downed, casting, mounted, gliding, swimming, duelling, CC...
	const UAbilitySystemComponent* MyASC = UDLSkillCombat::GetASC(Me);
	const UAbilitySystemComponent* OtherASC = UDLSkillCombat::GetASC(Other);
	for (const FName& N : S->BlockedTagNames)
	{
		const FGameplayTag T = FGameplayTag::RequestGameplayTag(N, false);
		if (!T.IsValid()) { continue; }
		if ((MyASC && MyASC->HasMatchingGameplayTag(T)) || (OtherASC && OtherASC->HasMatchingGameplayTag(T))) { return Fail(TEXT("blocked state")); }
	}
	const ACharacter* MyChar = Cast<ACharacter>(Me);
	const ACharacter* OtherChar = Cast<ACharacter>(Other);
	auto OnFoot = [](const ACharacter* C) { const UCharacterMovementComponent* M = C ? C->GetCharacterMovement() : nullptr; return M && M->IsMovingOnGround(); };
	if (!OnFoot(MyChar) || !OnFoot(OtherChar)) { return Fail(TEXT("not on ground")); }

	// Geometry.
	const FVector A = Me->GetActorLocation();
	const FVector B = Other->GetActorLocation();
	if (FVector::DistSquared2D(A, B) > FMath::Square(S->RangeCm)) { return Fail(TEXT("range")); }
	if (FMath::Abs(A.Z - B.Z) > S->MaxHeightDiffCm) { return Fail(TEXT("height")); }
	const FVector Fwd = Me->GetControlRotation().Vector().GetSafeNormal2D();
	const FVector To = (B - A).GetSafeNormal2D();
	if (!Fwd.IsNearlyZero() && FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Fwd, To))) > S->MaxFacingAngleDeg) { return Fail(TEXT("facing")); }
	// R5 smoke test: weapons, shields, backpacks and townsfolk gear are attached actors with their own collision; two
	// heroes side by side (or a third hero between them) blocked the line of sight / ground traces. Ignore every hero
	// and everything attached to one.
	TArray<const AActor*> TraceIgnore;
	DLPairedCollectIgnored(GetWorld(), TraceIgnore);
	if (S->bRequireLineOfSight)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(DLPairedLOS), false, Me);
		Q.AddIgnoredActors(TraceIgnore);
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, A + FVector(0, 0, 60), B + FVector(0, 0, 60), ECC_Visibility, Q)) { return Fail(TEXT("line of sight")); }
	}
	float SlopeDeg = 0.f;
	if (!UDLPairedLibrary::MeasureGround(this, (A + B) * 0.5f, TraceIgnore, SlopeDeg) || SlopeDeg > S->MaxSlopeDeg) { return Fail(TEXT("slope")); }
	return true;
}

APawn* UDLPairedUltimateComponent::FindCandidate() const
{
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const APawn* Me = GetPawn();
	if (!GS || !Me) { return nullptr; }
	APawn* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!PS || PS == GetPS() || !PS->GetPawn()) { continue; }
		if (!ValidatePair(PS, /*bCheckMeter*/ false)) { continue; }
		const float D = FVector::DistSquared(Me->GetActorLocation(), PS->GetPawn()->GetActorLocation());
		if (D < BestD) { BestD = D; Best = PS->GetPawn(); }
	}
	return Best;
}

void UDLPairedUltimateComponent::CandidateTick()
{
	APawn* New = FindCandidate();
	if (New != Candidate.Get())
	{
		Candidate = New;
		OnCandidateChanged.Broadcast();
	}
}

// ============================================================================ owning client: F press
bool UDLPairedUltimateComponent::TryPairedUltimateInputFrom(int32 SoloInputId)
{
	SoloFallbackInput = SoloInputId;
	const bool bHandled = TryPairedUltimateInput();
	if (!bHandled && !PendingOutgoing.IsValid()) { SoloFallbackInput = UDLSkillComponent::UltimateInput; }
	return bHandled;
}

bool UDLPairedUltimateComponent::TryPairedUltimateInput()
{
	// F again while waiting: cancel the invite and let the normal ultimate cast.
	if (PendingOutgoing.IsValid())
	{
		Server_CancelRequest(/*bCastSoloInstead*/ true);
		PendingOutgoing = FOutgoing();
		bAwaitingInviteAck = false; // the normal ultimate casts right now; a late refusal must not cast it again
		return false;
	}
	// The cached candidate is refreshed at 4 Hz; heroes moved on this tick (teleport, test script) are not in it yet.
	CandidateTick();
	const UDLSkillComponent* Skills = GetSkills();
	if (!Skills || Skills->GetUltimateCharge() < 1.f) { return false; }
	APawn* Partner = Candidate.Get();
	if (!Partner || !Partner->GetPlayerState()) { return false; }
	// Placeholder until Client_InviteSent; stops a double send. Set BEFORE the RPC: on a listen host the RPC runs
	// at once and sets the real InviteId (or resolves an auto-accept), which must not be overwritten afterwards.
	PendingOutgoing = FOutgoing();
	PendingOutgoing.InviteId = -1;
	PendingOutgoing.Partner = Partner->GetPlayerState();
	// The client cannot see server-only refusals (re-ask block, mute, pair cooldown, partner's block list). If the
	// server refuses before an invite exists, Client_InviteResult casts the normal ultimate instead (README 5 / 7.4).
	bAwaitingInviteAck = true;
	Server_RequestPaired(Partner->GetPlayerState());
	return true;
}

bool UDLPairedUltimateComponent::CastSoloUltimate()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return false; }
	// Pressed on the hero's R (prototype ultimate slot): cast that one, not the pack's slot 12.
	if (SoloFallbackInput != UDLSkillComponent::UltimateInput)
	{
		if (FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromInputID(SoloFallbackInput))
		{
			return ASC->TryActivateAbility(Spec->Handle);
		}
	}
	ASC->AbilityLocalInputPressed(UDLSkillComponent::UltimateInput);
	ASC->AbilityLocalInputReleased(UDLSkillComponent::UltimateInput);
	return true;
}

void UDLPairedUltimateComponent::AnswerInvite(bool bAccept, bool bAlways, bool bBlock)
{
	if (Incoming.InviteId == 0) { return; }
	const int32 Id = Incoming.InviteId;
	if (bAlways && Incoming.From) { Prefs.AutoAccept.AddUnique(HeroKey(Incoming.From)); }
	if (bBlock && Incoming.From) { Prefs.Blocked.AddUnique(HeroKey(Incoming.From)); Prefs.AutoAccept.Remove(HeroKey(Incoming.From)); }
	if (bAlways || bBlock) { SaveLocalPrefs(); }
	const FDLPairedInviteView Closed = Incoming;
	Incoming = FDLPairedInviteView();
	OnInviteClosed.Broadcast(Closed);
	if (const APlayerState* InvitePS = GetPS()) { UDLPairedInviteInput::SetInviteOpen(InvitePS->GetPlayerController(), this, false); }
	Server_AnswerInvite(Id, bAccept && !bBlock, bAlways, bBlock);
}

void UDLPairedUltimateComponent::SetPrefs(const FDLPairedPrefs& NewPrefs)
{
	Prefs = NewPrefs;
	SaveLocalPrefs();
	if (!GetOwner()->HasAuthority()) { Server_SetPrefs(Prefs); }
	else if (UDLSkillComponent* Sk = GetSkills()) { Sk->Server_SetPairedOptIn(Prefs.bAllowInvites); } // listen host: runs locally
}

void UDLPairedUltimateComponent::Unblock(const FString& Key)
{
	FDLPairedPrefs P = Prefs;
	P.Blocked.Remove(Key);
	SetPrefs(P);
}

void UDLPairedUltimateComponent::SetLocalViewOptions(EDLPairedCameraMode Camera, EDLPairedSpectatorMode Spectator)
{
	CameraMode = Camera;
	SpectatorMode = Spectator;
	SaveLocalPrefs();
}

void UDLPairedUltimateComponent::SaveLocalPrefs() const
{
	if (!GConfig) { return; }
	GConfig->SetInt(DLPairedPrefsSection, TEXT("MaxTouch"), static_cast<int32>(Prefs.MaxTouch), GGameUserSettingsIni);
	GConfig->SetBool(DLPairedPrefsSection, TEXT("AutoAcceptGroup"), Prefs.bAutoAcceptGroup, GGameUserSettingsIni);
	GConfig->SetBool(DLPairedPrefsSection, TEXT("AllowInvites"), Prefs.bAllowInvites, GGameUserSettingsIni);
	GConfig->SetArray(DLPairedPrefsSection, TEXT("AutoAccept"), Prefs.AutoAccept, GGameUserSettingsIni);
	GConfig->SetArray(DLPairedPrefsSection, TEXT("Blocked"), Prefs.Blocked, GGameUserSettingsIni);
	GConfig->SetInt(DLPairedPrefsSection, TEXT("Camera"), static_cast<int32>(CameraMode), GGameUserSettingsIni);
	GConfig->SetInt(DLPairedPrefsSection, TEXT("Spectator"), static_cast<int32>(SpectatorMode), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void UDLPairedUltimateComponent::LoadLocalPrefs()
{
	if (!GConfig) { return; }
	int32 V = 0;
	if (GConfig->GetInt(DLPairedPrefsSection, TEXT("MaxTouch"), V, GGameUserSettingsIni)) { Prefs.MaxTouch = static_cast<EDLTouchLevel>(FMath::Clamp(V, 0, 1)); }
	GConfig->GetBool(DLPairedPrefsSection, TEXT("AutoAcceptGroup"), Prefs.bAutoAcceptGroup, GGameUserSettingsIni);
	Prefs.bAllowInvites = UDLPairedSettings::Get()->bDefaultAllowInvites; // until the player changes it
	GConfig->GetBool(DLPairedPrefsSection, TEXT("AllowInvites"), Prefs.bAllowInvites, GGameUserSettingsIni);
	GConfig->GetArray(DLPairedPrefsSection, TEXT("AutoAccept"), Prefs.AutoAccept, GGameUserSettingsIni);
	GConfig->GetArray(DLPairedPrefsSection, TEXT("Blocked"), Prefs.Blocked, GGameUserSettingsIni);
	if (GConfig->GetInt(DLPairedPrefsSection, TEXT("Camera"), V, GGameUserSettingsIni)) { CameraMode = static_cast<EDLPairedCameraMode>(FMath::Clamp(V, 0, 1)); }
	if (GConfig->GetInt(DLPairedPrefsSection, TEXT("Spectator"), V, GGameUserSettingsIni)) { SpectatorMode = static_cast<EDLPairedSpectatorMode>(FMath::Clamp(V, 0, 2)); }
}

// ============================================================================ server: request / answer
void UDLPairedUltimateComponent::Server_SetPrefs_Implementation(const FDLPairedPrefs& NewPrefs)
{
	Prefs = NewPrefs;
	// Keep the lists sane (they come from a client).
	if (Prefs.AutoAccept.Num() > 200) { Prefs.AutoAccept.SetNum(200); }
	if (Prefs.Blocked.Num() > 500) { Prefs.Blocked.SetNum(500); }
	// Consent opt-in lives on the skill component (ValidatePair / FindPairedPartner read it there).
	if (UDLSkillComponent* Sk = GetSkills()) { Sk->Server_SetPairedOptIn(Prefs.bAllowInvites); }
}

void UDLPairedUltimateComponent::Server_RequestPaired_Implementation(APlayerState* PartnerPS)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	UDLPairedUltimateComponent* Other = FindFor(PartnerPS);
	FString Why;
	auto Refuse = [&](EDLPairedReply Reply)
	{
		UE_LOG(LogDLPaired, Verbose, TEXT("Paired request %s -> %s refused: %s"), *GetNameSafe(GetPS()), *GetNameSafe(PartnerPS), *Why);
		PendingOutgoing = FOutgoing();
		Client_InviteResult(PartnerPS, Reply);
	};

	if (PendingOutgoing.IsValid() && PendingOutgoing.InviteId > 0) { return; } // one open invite at a time
	if (!Other || !ValidatePair(PartnerPS, /*bCheckMeter*/ true, &Why)) { Refuse(EDLPairedReply::Unavailable); return; }
	if (Other->PendingIncomingId != 0 || Other->PendingOutgoing.IsValid()) { Why = TEXT("partner busy"); Refuse(EDLPairedReply::Unavailable); return; }

	const FString MyKey = HeroKey(GetPS());
	// Blocked: silent, indistinguishable from a decline, and counts towards the mute.
	if (Other->Prefs.Blocked.Contains(MyKey))
	{
		FPairHistory& H = History(PartnerPS);
		H.ReaskBlockedUntil = ServerNow() + S->ReaskCooldownSec;
		H.bMuted = ++H.Refusals >= S->MuteAfterRefusals;
		Why = TEXT("blocked");
		Refuse(EDLPairedReply::Declined);
		return;
	}

	PendingOutgoing.InviteId = NextInviteId++;
	PendingOutgoing.Partner = PartnerPS;
	PendingOutgoing.Expires = ServerNow() + S->InviteTimeoutSec;

	bool bAuto = Other->Prefs.AutoAccept.Contains(MyKey);
#if DL_PAIRED_WITH_PARTY
	if (!bAuto && Other->Prefs.bAutoAcceptGroup)
	{
		const UDLPartyComponent* Party = UDLPartyComponent::Get(this);
		bAuto = Party && Party->AreAllies(GetPS(), PartnerPS);
	}
#endif
	if (bAuto)
	{
		ResolveInvite(EDLPairedReply::Accepted, false, false);
		return;
	}

	Other->PendingIncomingFrom = GetPS();
	Other->PendingIncomingId = PendingOutgoing.InviteId;

	// What the prompt shows: the combo these two would make and the touch level that can play.
	FDLPairedInviteView View;
	View.InviteId = PendingOutgoing.InviteId;
	View.From = GetPS();
	View.FromName = FText::FromString(GetPS()->GetPlayerName());
	View.Touch = AllowedTouch(Other);
	View.ExpiresServerTime = PendingOutgoing.Expires;
	View.TimeoutSec = S->InviteTimeoutSec;
	if (const FDLPairedComboRow* Combo = UDLPairedLibrary::FindCombo(this, UDLPairedLibrary::GetUltimateTheme(GetPS()), UDLPairedLibrary::GetUltimateTheme(PartnerPS)))
	{
		View.ComboName = Combo->DisplayName;
		View.ComboSummary = Combo->Summary;
		View.Element = Combo->Element;
	}
	Other->Client_ShowInvite(View);
	Client_InviteSent(PartnerPS);
	GetWorld()->GetTimerManager().SetTimer(ExpireTimer, this, &UDLPairedUltimateComponent::ExpireTick, 0.25f, true);
}

void UDLPairedUltimateComponent::Server_CancelRequest_Implementation(bool bCastSoloInstead)
{
	if (!PendingOutgoing.IsValid()) { return; }
	ResolveInvite(EDLPairedReply::Cancelled, false, false);
	// The client already pressed the ultimate locally (predicted). Nothing else to do here.
	(void)bCastSoloInstead;
}

void UDLPairedUltimateComponent::Server_AnswerInvite_Implementation(int32 InviteId, bool bAccept, bool bAlways, bool bBlock)
{
	if (InviteId == 0 || InviteId != PendingIncomingId) { return; } // stale answer (already expired / cancelled)
	if (bAlways) { Prefs.AutoAccept.AddUnique(HeroKey(PendingIncomingFrom.Get())); }
	if (bBlock) { Prefs.Blocked.AddUnique(HeroKey(PendingIncomingFrom.Get())); }
	if (UDLPairedUltimateComponent* From = FindFor(PendingIncomingFrom.Get()))
	{
		From->ResolveInvite(bAccept ? EDLPairedReply::Accepted : EDLPairedReply::Declined, bAlways, bBlock);
	}
	PendingIncomingFrom.Reset();
	PendingIncomingId = 0;
}

void UDLPairedUltimateComponent::ExpireTick()
{
	if (!PendingOutgoing.IsValid()) { GetWorld()->GetTimerManager().ClearTimer(ExpireTimer); return; }
	if (ServerNow() >= PendingOutgoing.Expires) { ResolveInvite(EDLPairedReply::TimedOut, false, false); }
}

/** Runs on the INVITER's component (server). Closes both sides and acts on the answer. */
void UDLPairedUltimateComponent::ResolveInvite(EDLPairedReply Reply, bool bAlways, bool bBlock)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	APlayerState* PartnerPS = PendingOutgoing.Partner.Get();
	const int32 Id = PendingOutgoing.InviteId;
	PendingOutgoing = FOutgoing();
	GetWorld()->GetTimerManager().ClearTimer(ExpireTimer);

	if (UDLPairedUltimateComponent* Other = FindFor(PartnerPS))
	{
		if (Other->PendingIncomingId == Id)
		{
			Other->PendingIncomingFrom.Reset();
			Other->PendingIncomingId = 0;
			if (Reply != EDLPairedReply::Accepted && Reply != EDLPairedReply::Declined) { Other->Client_CloseInvite(Id); }
		}
	}
	if (!PartnerPS) { Client_InviteResult(nullptr, EDLPairedReply::Unavailable); return; }

	if (Reply == EDLPairedReply::Accepted)
	{
		// Re-check everything: a lot can happen in 6 seconds.
		FString Why;
		if (!ValidatePair(PartnerPS, true, &Why))
		{
			UE_LOG(LogDLPaired, Verbose, TEXT("Accepted but no longer valid: %s"), *Why);
			Client_InviteResult(PartnerPS, EDLPairedReply::Unavailable);
			return;
		}
		History(PartnerPS).Refusals = 0;
		Client_InviteResult(PartnerPS, EDLPairedReply::Accepted);
		StartPaired(PartnerPS);
		return;
	}

	FPairHistory& H = History(PartnerPS);
	if (Reply == EDLPairedReply::Declined || Reply == EDLPairedReply::TimedOut)
	{
		H.ReaskBlockedUntil = ServerNow() + S->ReaskCooldownSec;
		H.bMuted = ++H.Refusals >= S->MuteAfterRefusals || bBlock;
	}
	// Block looks exactly like a decline to the inviter. Timeout too (no "ignored you").
	const EDLPairedReply Shown = (Reply == EDLPairedReply::TimedOut) ? EDLPairedReply::Declined : Reply;
	Client_InviteResult(PartnerPS, Shown);
	(void)bAlways;
}

void UDLPairedUltimateComponent::StartPaired(APlayerState* PartnerPS)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) { return; }
	AcceptedPartner = PartnerPS;
	const FGameplayTag PairedTag = UDLSkillCombat::SkillTag(UDLAbilitySettings::Get()->PairedUltimateSkill);
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.GetDynamicSpecSourceTags().HasTagExact(PairedTag))
		{
			if (!ASC->TryActivateAbility(Spec.Handle))
			{
				UE_LOG(LogDLPaired, Warning, TEXT("GA_PairedUltimate failed to activate for %s"), *GetNameSafe(GetPS()));
				AcceptedPartner.Reset();
				Client_InviteResult(PartnerPS, EDLPairedReply::Unavailable);
			}
			else
			{
				// Social stats (README part B): both heroes of the pair.
				UDLSocialEvents::ReportStat(GetPS(), TEXT("PairedUltimates"), 1);
				UDLSocialEvents::ReportStat(PartnerPS, TEXT("PairedUltimates"), 1);
			}
			return;
		}
	}
	UE_LOG(LogDLPaired, Warning, TEXT("No PairedUltimate spec granted (check DT_SkillTuning row PairedUltimate)."));
	AcceptedPartner.Reset();
}

void UDLPairedUltimateComponent::NotifySceneFinished(APlayerState* PartnerPS, bool bReachedBurst)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	AcceptedPartner.Reset();
	if (!bReachedBurst)
	{
		// AbortRefund is a fraction (0.5 = half the meter); AddUltimateCharge takes percent.
		if (UDLSkillComponent* Skills = GetSkills()) { Skills->AddUltimateCharge(S->AbortRefund * 100.f); }
		return;
	}
	const float Now = ServerNow();
	HeroCooldownEnd = Now + S->HeroCooldownSec;
	History(PartnerPS).PairCooldownEnd = Now + S->PairCooldownSec;
	if (UDLPairedUltimateComponent* Other = FindFor(PartnerPS))
	{
		Other->HeroCooldownEnd = Now + S->HeroCooldownSec;
		Other->History(GetPS()).PairCooldownEnd = Now + S->PairCooldownSec;
	}
}

void UDLPairedUltimateComponent::SetHeroCooldown(float Seconds) { HeroCooldownEnd = ServerNow() + Seconds; }

// ============================================================================ Heartbound link (server)
void UDLPairedUltimateComponent::StartHeartLink(APlayerState* Partner, float Duration)
{
	if (bLinkActive) { SetLinkActive(false); }
	LinkPartner = Partner;
	LinkEnd = ServerNow() + Duration;
	HeartLinkTick();
	GetWorld()->GetTimerManager().SetTimer(LinkTimer, this, &UDLPairedUltimateComponent::HeartLinkTick, 0.5f, true);
}

void UDLPairedUltimateComponent::HeartLinkTick()
{
	const APawn* A = GetPawn();
	const APawn* B = LinkPartner.IsValid() ? LinkPartner->GetPawn() : nullptr;
	if (!A || !B || ServerNow() >= LinkEnd || !UDLSkillCombat::IsAlive(A) || !UDLSkillCombat::IsAlive(B))
	{
		SetLinkActive(false);
		GetWorld()->GetTimerManager().ClearTimer(LinkTimer);
		LinkPartner.Reset();
		return;
	}
	const bool bNear = FVector::DistSquared(A->GetActorLocation(), B->GetActorLocation()) <= FMath::Square(UDLPairedSettings::Get()->LinkRangeCm);
	if (bNear != bLinkActive) { SetLinkActive(bNear); }
}

void UDLPairedUltimateComponent::SetLinkActive(bool bOn)
{
	bLinkActive = bOn;
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	APawn* Pawns[] = { GetPawn(), LinkPartner.IsValid() ? LinkPartner->GetPawn() : nullptr };
	for (APawn* P : Pawns)
	{
		UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(P);
		if (!ASC) { continue; }
		if (bOn)
		{
			const float Left = FMath::Max(0.1f, LinkEnd - ServerNow());
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UDLGE_AfterCast_DamageReduction::StaticClass(), 1.f, ASC->MakeEffectContext());
			Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, S->HeartboundLinkDRPct);
			Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, Left);
			Spec.Data->SetDuration(Left, true);
			LinkHandles.Add(ASC, ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get()));
			ASC->AddGameplayCue(DLPairedTags::GameplayCue_Paired_Link); // tether VFX between the two (cue reads the partner from the Link tag owner)
		}
		else
		{
			if (FActiveGameplayEffectHandle* H = LinkHandles.Find(ASC)) { ASC->RemoveActiveGameplayEffect(*H); }
			LinkHandles.Remove(ASC);
			ASC->RemoveGameplayCue(DLPairedTags::GameplayCue_Paired_Link);
		}
	}
}

void UDLPairedUltimateComponent::ResetForNewLife()
{
	HeroCooldownEnd = 0.f;
	Pairs.Reset();
	PendingOutgoing = FOutgoing();
	bAwaitingInviteAck = false;
	PendingIncomingFrom.Reset();
	PendingIncomingId = 0;
}

// ============================================================================ client RPCs
void UDLPairedUltimateComponent::Client_ShowInvite_Implementation(const FDLPairedInviteView& Invite)
{
	Incoming = Invite;
	EnsureInviteWidget();
	OnInviteReceived.Broadcast(Invite);
	if (const APlayerState* InvitePS = GetPS()) { UDLPairedInviteInput::SetInviteOpen(InvitePS->GetPlayerController(), this, true); }
}

void UDLPairedUltimateComponent::EnsureInviteWidget()
{
	// The HUD Blueprint may create WBP_PairedInvite itself; if nothing listens yet, create the configured class here.
	// No class (asset not made yet) -> the canvas HUD draws a fallback prompt (ADLHUD::DrawPairedInvite).
	if (InviteWidget || bInviteWidgetTried || OnInviteReceived.IsBound()) { return; }
	const APlayerState* PS = GetPS();
	APlayerController* PC = PS ? PS->GetPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) { return; }
	bInviteWidgetTried = true;
	const TSoftClassPtr<UUserWidget>& ClassRef = UDLPairedSettings::Get()->InviteWidgetClass;
	UClass* WidgetClass = ClassRef.IsNull() ? nullptr : ClassRef.LoadSynchronous();
	if (!WidgetClass) { return; }
	InviteWidget = CreateWidget<UUserWidget>(PC, WidgetClass);
	if (!InviteWidget) { return; }
	InviteWidget->AddToPlayerScreen(10);
	// card_draft_royal: the Royal kit shell has no size: a prompt in the upper centre, not the whole screen.
	DLShellFit::FitIfShell(InviteWidget, FVector2D(560.f, 320.f), FVector2D(0.5f, 0.18f), FVector2D(0.5f, 0.f));
	if (UDLPairedInviteWidget* Prompt = Cast<UDLPairedInviteWidget>(InviteWidget)) { Prompt->BindTo(this); }
}

void UDLPairedUltimateComponent::Client_CloseInvite_Implementation(int32 InviteId)
{
	if (Incoming.InviteId != InviteId) { return; }
	const FDLPairedInviteView Closed = Incoming;
	Incoming = FDLPairedInviteView();
	OnInviteClosed.Broadcast(Closed);
	if (const APlayerState* InvitePS = GetPS()) { UDLPairedInviteInput::SetInviteOpen(InvitePS->GetPlayerController(), this, false); }
}

void UDLPairedUltimateComponent::Client_InviteSent_Implementation(APlayerState* Partner)
{
	bAwaitingInviteAck = false; // a real invite exists now: a later decline/timeout keeps the meter (README)
	PendingOutgoing.InviteId = FMath::Max(1, PendingOutgoing.InviteId);
	PendingOutgoing.Partner = Partner;
	OnWaitingForReply.Broadcast(Partner);
}

void UDLPairedUltimateComponent::Client_InviteResult_Implementation(APlayerState* Partner, EDLPairedReply Reply)
{
	const bool bRefusedBeforeInvite = bAwaitingInviteAck && Reply != EDLPairedReply::Accepted;
	bAwaitingInviteAck = false;
	PendingOutgoing = FOutgoing();
	OnReply.Broadcast(Partner, Reply);
	// The F press was spent on a request the server refused outright: cast the normal ultimate so it is not lost.
	if (bRefusedBeforeInvite)
	{
		CastSoloUltimate();
	}
	SoloFallbackInput = UDLSkillComponent::UltimateInput; // the R override lasts for this one invite only
}
