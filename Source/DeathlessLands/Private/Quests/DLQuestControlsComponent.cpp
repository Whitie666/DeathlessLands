// DeathlessLands - see header. R5 group 5.
#include "Quests/DLQuestControlsComponent.h"
#include "Input/DLKeybindSubsystem.h"   // ui_keys_rebind
#include "Localization/DLLoc.h"   // localization_sk
#include "Quests/DLQuestRulesSubsystem.h"
#include "Quests/DLQuestSettings.h"
#include "Blueprint/UserWidget.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestUILibrary.h"
#include "Quests/DLQuestMarkerDraw.h"   // quest_markers_autostart
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLDialogueComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLGameplayAbility_ReturnSpell.h"
#include "Crafting/DLCraftingComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLEnemyCharacter.h"
#include "Characters/DLHeroCharacter.h"
#include "AI/DLEnemyBrainComponent.h"

#include "Camera/PlayerCameraManager.h"   // quest_markers_autostart: marker line of sight
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "CanvasItem.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "TimerManager.h"

namespace DLQuestControlsPrivate
{
	const FLinearColor QuestControlsGold(0.95f, 0.78f, 0.35f, 1.f);
	const FLinearColor QuestControlsParchment(0.86f, 0.80f, 0.66f, 1.f);
	const FLinearColor QuestControlsDim(0.52f, 0.48f, 0.42f, 1.f);

	void QuestControlsText(UCanvas* Canvas, const FString& Str, float X, float Y, const FLinearColor& Colour, float Scale, bool bCentered, UFont* Font = nullptr)
	{
		if (!Canvas || Str.IsEmpty()) return;
		UFont* F = Font ? Font : (GEngine ? GEngine->GetMediumFont() : nullptr);
		if (!F) return;
		FCanvasTextItem Item(FVector2D(X, Y), DLLoc::T(Str), F, Colour);   // localization_sk
		Item.Scale = FVector2D(Scale, Scale);
		Item.bCentreX = bCentered;
		Item.bOutlined = true;
		Item.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.85f);
		Canvas->DrawItem(Item);
	}

	void QuestControlsRect(UCanvas* Canvas, const FLinearColor& Colour, float X, float Y, float W, float H)
	{
		if (!Canvas) return;
		FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Colour);
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}

	bool QuestControlsProject(UCanvas* Canvas, const FVector& World, FVector2D& Out)
	{
		const FVector P = Canvas->Project(World);
		if (P.Z <= 0.f || P.X < 0.f || P.X > Canvas->ClipX || P.Y < 0.f || P.Y > Canvas->ClipY) return false;
		Out = FVector2D(P.X, P.Y);
		return true;
	}

	FString QuestControlsTimespan(const FTimespan& T)
	{
		const int32 Days = T.GetDays();
		return Days > 0 ? FString::Printf(TEXT("%dd %dh"), Days, T.GetHours()) : FString::Printf(TEXT("%dh %02dm"), T.GetHours(), T.GetMinutes());
	}
}

// ------------------------------------------------------------------------------------------------ bark listener

void UDLQuestBarkListener::HandleBark(const FText& Line)
{
	if (UDLQuestControlsComponent* C = Owner.Get()) C->AddBark(NPC.Get(), Line);
}

// ------------------------------------------------------------------------------------------------ lifetime

UDLQuestControlsComponent::UDLQuestControlsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

UDLQuestControlsComponent* UDLQuestControlsComponent::FindFor(const AActor* PawnOrController)
{
	if (!PawnOrController) return nullptr;
	if (const APawn* Pawn = Cast<APawn>(PawnOrController))
	{
		PawnOrController = Pawn->GetController();
		if (!PawnOrController) return nullptr;
	}
	return PawnOrController->FindComponentByClass<UDLQuestControlsComponent>();
}

APlayerController* UDLQuestControlsComponent::GetPC() const
{
	return Cast<APlayerController>(GetOwner());
}

void UDLQuestControlsComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	if (!World) return;
	if (GetOwner()->HasAuthority())
	{
		World->GetTimerManager().SetTimer(MarkerTimer, FTimerDelegate::CreateUObject(this, &UDLQuestControlsComponent::ServerBuildKillMarkers), 1.f, true, 1.f);
	}
	if (World->GetNetMode() != NM_DedicatedServer)
	{
		World->GetTimerManager().SetTimer(SetupTimer, FTimerDelegate::CreateUObject(this, &UDLQuestControlsComponent::TrySetupLocal), 0.5f, true, 0.1f);
	}
}

void UDLQuestControlsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MarkerTimer);
		World->GetTimerManager().ClearTimer(SetupTimer);
	}
	SetPickerInput(false);
	BarkListeners.Reset();
	Super::EndPlay(EndPlayReason);
}

void UDLQuestControlsComponent::TrySetupLocal()
{
	APlayerController* PC = GetPC();
	if (!PC) return;
	if (!PC->IsLocalController())
	{
		// A remote client's controller on a listen server never becomes local: stop polling.
		if (PC->HasAuthority() && PC->GetNetConnection()) GetWorld()->GetTimerManager().ClearTimer(SetupTimer);
		return;
	}
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PC->InputComponent);
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Input || !Sub) return;   // try again shortly
	GetWorld()->GetTimerManager().ClearTimer(SetupTimer);

	auto MakeAction = [this](const TCHAR* Name)
	{
		UInputAction* A = NewObject<UInputAction>(this, FName(Name));
		A->ValueType = EInputActionValueType::Boolean;
		A->bConsumeInput = true;
		Actions.Add(A);
		return A;
	};
	typedef void (UDLQuestControlsComponent::*FQuestControlsFunc)();

	// Always on: journal (UI.Quests, default J) and emote (Emote, default T). The keys follow Settings > Keybinds.
	ControlsContext = NewObject<UInputMappingContext>(this, TEXT("IMC_QuestControls"));
	JournalAction = MakeAction(TEXT("IA_QuestJournal"));
	EmoteAction = MakeAction(TEXT("IA_Emote"));
	Input->BindAction(JournalAction, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnJournalKey);
	Input->BindAction(EmoteAction, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnEmoteKey);
	SyncRebindableKeys(nullptr);
	Sub->AddMappingContext(ControlsContext, 5);

	// Only while a picker is open (high priority, consumes 1-9 / arrows / Enter / Esc so skills and the menu stay quiet).
	PickerContext = NewObject<UInputMappingContext>(this, TEXT("IMC_QuestPicker"));
	const FKey NumberKeys[9] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	const FQuestControlsFunc PickFuncs[9] = {
		&UDLQuestControlsComponent::OnPick1, &UDLQuestControlsComponent::OnPick2, &UDLQuestControlsComponent::OnPick3,
		&UDLQuestControlsComponent::OnPick4, &UDLQuestControlsComponent::OnPick5, &UDLQuestControlsComponent::OnPick6,
		&UDLQuestControlsComponent::OnPick7, &UDLQuestControlsComponent::OnPick8, &UDLQuestControlsComponent::OnPick9 };
	for (int32 i = 0; i < 9; ++i)
	{
		UInputAction* A = MakeAction(*FString::Printf(TEXT("IA_QuestPick%d"), i + 1));
		PickerContext->MapKey(A, NumberKeys[i]);
		Input->BindAction(A, ETriggerEvent::Started, this, PickFuncs[i]);
	}
	UInputAction* Up = MakeAction(TEXT("IA_QuestPickUp"));
	UInputAction* Down = MakeAction(TEXT("IA_QuestPickDown"));
	UInputAction* Confirm = MakeAction(TEXT("IA_QuestPickConfirm"));
	UInputAction* Close = MakeAction(TEXT("IA_QuestPickClose"));
	PickerContext->MapKey(Up, EKeys::Up);
	PickerContext->MapKey(Up, EKeys::Gamepad_DPad_Up);
	PickerContext->MapKey(Down, EKeys::Down);
	PickerContext->MapKey(Down, EKeys::Gamepad_DPad_Down);
	PickerContext->MapKey(Confirm, EKeys::Enter);
	PickerContext->MapKey(Confirm, EKeys::Gamepad_FaceButton_Bottom);
	PickerContext->MapKey(Close, EKeys::Escape);
	PickerContext->MapKey(Close, EKeys::Gamepad_FaceButton_Right);
	Input->BindAction(Up, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnPickUp);
	Input->BindAction(Down, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnPickDown);
	Input->BindAction(Confirm, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnPickConfirm);
	Input->BindAction(Close, ETriggerEvent::Started, this, &UDLQuestControlsComponent::OnPickClose);

	bLocalSetupDone = true;
	SetComponentTickEnabled(true);
}

void UDLQuestControlsComponent::SyncRebindableKeys(UEnhancedInputLocalPlayerSubsystem* Sub)
{
	if (!ControlsContext || !JournalAction || !EmoteAction) return;
	const APlayerController* PC = GetPC();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	// Keyboard key of the keybind row, else the old default (row missing, or Emote left at None).
	FKey WantJournal = Keys ? Keys->GetKeyForDevice(TEXT("UI.Quests"), false) : FKey();
	FKey WantEmote = Keys ? Keys->GetKeyForDevice(TEXT("Emote"), false) : FKey();
	if (!WantJournal.IsValid()) WantJournal = EKeys::J;
	if (!WantEmote.IsValid()) WantEmote = EKeys::T;
	if (WantJournal == JournalKeyMapped && WantEmote == EmoteKeyMapped) return;
	ControlsContext->UnmapAllKeysFromAction(JournalAction);
	ControlsContext->UnmapAllKeysFromAction(EmoteAction);
	ControlsContext->MapKey(JournalAction, WantJournal);
	if (WantEmote != WantJournal) ControlsContext->MapKey(EmoteAction, WantEmote);
	JournalKeyMapped = WantJournal;
	EmoteKeyMapped = WantEmote;
	if (Sub) Sub->RequestRebuildControlMappings();
}

void UDLQuestControlsComponent::SetPickerInput(bool bOpen)
{
	const APlayerController* PC = GetPC();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Sub || !PickerContext) return;
	if (bOpen) Sub->AddMappingContext(PickerContext, 1000);
	else Sub->RemoveMappingContext(PickerContext);
}

void UDLQuestControlsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController()) return;
	const double Now = GetWorld()->GetTimeSeconds();

	// Fade towards the target (in fast, out slower).
	const float Speed = FadeTarget > FadeAlpha ? 4.f : 1.25f;
	FadeAlpha = FMath::FInterpConstantTo(FadeAlpha, FadeTarget, DeltaTime, Speed);

	// Late bindings: the PlayerState (exploration, inventory) arrives after the controller on clients.
	if (APlayerState* PS = PC->PlayerState)
	{
		if (!bArrivalBound)
		{
			if (UDLExplorationComponent* Ex = PS->FindComponentByClass<UDLExplorationComponent>())
			{
				Ex->OnReturnArrival.AddUniqueDynamic(this, &UDLQuestControlsComponent::HandleReturnArrival);
				bArrivalBound = true;
			}
		}
		if (!bInventoryBound)
		{
			if (UDLInventoryComponent* Inv = PS->FindComponentByClass<UDLInventoryComponent>())
			{
				Inv->OnConsumableNeedsUI.AddUniqueDynamic(this, &UDLQuestControlsComponent::HandleConsumableNeedsUI);
				bInventoryBound = true;
			}
		}
	}

	Barks.RemoveAll([Now](const FBark& B) { return Now > B.Until || !B.Speaker.IsValid(); });
	if (Now >= NextBarkRefresh)
	{
		NextBarkRefresh = Now + 1.0;
		RefreshBarkListeners();
		// Something may have cleared every mapping context (keybind rebuild): put ours back.
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
		SyncRebindableKeys(Sub);	// the player may have rebound the journal / emote key in Settings > Keybinds
		if (Sub && ControlsContext && !Sub->HasMappingContext(ControlsContext)) Sub->AddMappingContext(ControlsContext, 5);
		if (Sub && PickerContext && IsPickerOpen() && !Sub->HasMappingContext(PickerContext)) Sub->AddMappingContext(PickerContext, 1000);
	}
	if (Now - KillMarkersTime > 3.0) KillMarkers.Reset();

	if (bPickerRemovePending)
	{
		static const FKey PickerKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven,
			EKeys::Eight, EKeys::Nine, EKeys::Up, EKeys::Down, EKeys::Enter, EKeys::Escape, EKeys::Gamepad_DPad_Up,
			EKeys::Gamepad_DPad_Down, EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right };
		bool bHeld = false;
		for (const FKey& K : PickerKeys) { if (PC->IsInputKeyDown(K)) { bHeld = true; break; } }
		if (!bHeld)
		{
			bPickerRemovePending = false;
			SetPickerInput(false);
		}
	}
}

// ------------------------------------------------------------------------------------------------ journal + emote

void UDLQuestControlsComponent::ToggleJournal()
{
	if (JournalWidgetState < 0)
	{
		JournalWidgetState = UDLQuestSettings::Get()->JournalWidgetClass.LoadSynchronous() ? 1 : 0;
	}
	if (JournalWidgetState == 0)
	{
		bCanvasJournal = !bCanvasJournal;   // no WBP_QuestJournal yet: the canvas list
		return;
	}
	if (const APlayerController* PC = GetPC())
	{
		if (UDLDialogueComponent* Dialogue = PC->FindComponentByClass<UDLDialogueComponent>())
		{
			Dialogue->ToggleQuestJournal();
		}
	}
}

void UDLQuestControlsComponent::Emote()
{
	if (IsPickerOpen()) return;
	Server_Emote();
}

void UDLQuestControlsComponent::Server_Emote_Implementation()
{
	const APlayerController* PC = GetPC();
	UDLQuestRulesSubsystem* Rules = UDLQuestRulesSubsystem::Get(this);
	const bool bCredited = PC && Rules && Rules->HandleEmote(PC->PlayerState);
	Client_EmoteResult(bCredited);
}

void UDLQuestControlsComponent::Client_EmoteResult_Implementation(bool bCredited)
{
	const APlayerController* PC = GetPC();
	if (ADLHeroCharacter* Hero = PC ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr)
	{
		Hero->AddLocalLog(bCredited ? TEXT("You perform the gesture. Quest updated.") : TEXT("You gesture. Nothing here responds."),
			bCredited ? DLQuestControlsPrivate::QuestControlsGold : DLQuestControlsPrivate::QuestControlsDim);
	}
}

// ------------------------------------------------------------------------------------------------ pickers

bool UDLQuestControlsComponent::ToggleReturnPickerFor(APawn* Hero)
{
	UDLQuestControlsComponent* C = FindFor(Hero);
	if (!C || !C->bLocalSetupDone) return false;
	C->ToggleReturnPicker();
	return true;
}

void UDLQuestControlsComponent::ToggleReturnPicker()
{
	if (PickerMode == EPicker::Return) { ClosePicker(); return; }
	APlayerController* PC = GetPC();
	APlayerState* PS = PC ? PC->PlayerState : nullptr;
	if (!PS) return;

	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(PC->GetPawn());
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
	if (ASC && !ASC->FindAbilitySpecFromClass(UDLGameplayAbility_ReturnSpell::StaticClass()))
	{
		if (Hero) Hero->AddLocalLog(TEXT("You have not learned the Return Spell yet."), DLQuestControlsPrivate::QuestControlsDim);
		return;
	}

	PickerRows.Reset();
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (const UDLExplorationComponent* Ex = PS->FindComponentByClass<UDLExplorationComponent>())
	{
		for (const FName& Id : Ex->GetAttunedWaystones())
		{
			FPickerRow Row;
			Row.Id = Id;
			const FDLWaystoneRow* W = DB ? DB->FindWaystone(Id) : nullptr;
			Row.Label = W && !W->TownName.IsEmpty() ? W->TownName.ToString() : Id.ToString();
			PickerRows.Add(Row);
		}
	}
	PickerRows.Sort([](const FPickerRow& A, const FPickerRow& B) { return A.Label < B.Label; });
	PickerTitle = TEXT("Return Spell: choose a town");
	PickerMode = EPicker::Return;
	PickerSelection = 0;
	bPickerRemovePending = false;
	SetPickerInput(true);
}

void UDLQuestControlsComponent::OpenResetScrollPicker(bool bRaid)
{
	const APlayerController* PC = GetPC();
	APlayerState* PS = PC ? PC->PlayerState : nullptr;
	const UDLDungeonLockoutComponent* L = PS ? PS->FindComponentByClass<UDLDungeonLockoutComponent>() : nullptr;
	if (!L) return;
	PickerRows.Reset();
	for (const FDLLockoutEntry& E : L->GetEntries())
	{
		if (E.bRaid != bRaid) continue;
		const FTimespan Left = L->GetRemaining(E.DungeonId);
		if (Left <= FTimespan::Zero()) continue;
		FPickerRow Row;
		Row.Id = E.DungeonId;
		Row.Label = FString::Printf(TEXT("%s   (%s left)"), *UDLQuestUILibrary::GetDisplayName(this, E.DungeonId).ToString(), *DLQuestControlsPrivate::QuestControlsTimespan(Left));
		PickerRows.Add(Row);
	}
	bPickerRaid = bRaid;
	PickerTitle = bRaid ? TEXT("Raid Reset Scroll: choose a raid") : TEXT("Dungeon Reset Scroll: choose a dungeon");
	PickerMode = EPicker::ResetScroll;
	PickerSelection = 0;
	bPickerRemovePending = false;
	SetPickerInput(true);
}

void UDLQuestControlsComponent::ClosePicker()
{
	if (PickerMode == EPicker::None) return;
	PickerMode = EPicker::None;
	PickerRows.Reset();
	bPickerRemovePending = true;   // removed in TickComponent once the picking key is up
}

void UDLQuestControlsComponent::MoveSelection(int32 Delta)
{
	if (PickerRows.Num() == 0) return;
	PickerSelection = (PickerSelection + Delta + PickerRows.Num()) % PickerRows.Num();
}

void UDLQuestControlsComponent::PickIndex(int32 Index)
{
	if (!PickerRows.IsValidIndex(Index)) return;
	PickerSelection = Index;
	ConfirmSelection();
}

void UDLQuestControlsComponent::ConfirmSelection()
{
	if (!PickerRows.IsValidIndex(PickerSelection)) { ClosePicker(); return; }
	const FPickerRow Row = PickerRows[PickerSelection];
	const EPicker Mode = PickerMode;
	ClosePicker();
	APlayerController* PC = GetPC();
	APlayerState* PS = PC ? PC->PlayerState : nullptr;
	if (!PS) return;
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(PC->GetPawn());
	if (Mode == EPicker::Return)
	{
		if (UDLExplorationComponent* Ex = PS->FindComponentByClass<UDLExplorationComponent>())
		{
			Ex->RequestReturn(Row.Id);   // server: starts the channel if attuned, not on cooldown and out of combat
			if (Hero) Hero->AddLocalLog(FString::Printf(TEXT("Return Spell: %s"), *Row.Label), DLQuestControlsPrivate::QuestControlsGold);
		}
	}
	else if (Mode == EPicker::ResetScroll)
	{
		if (UDLCraftingComponent* Crafting = PC->FindComponentByClass<UDLCraftingComponent>())
		{
			FDLCraftRequest Req;
			Req.Action = EDLCraftAction::UseResetScroll;
			Req.Id = Row.Id;
			Req.Level = bPickerRaid ? 2 : 1;
			Crafting->RequestCraft(Req);
		}
	}
}

void UDLQuestControlsComponent::HandleConsumableNeedsUI(FName Effect, const FGuid& EntryId)
{
	const FString E = Effect.ToString();
	if (E.Contains(TEXT("ResetScroll"))) OpenResetScrollPicker(E.Contains(TEXT("Raid")));
}

void UDLQuestControlsComponent::HandleReturnArrival(FName WaystoneId, bool bReady)
{
	if (bReady)
	{
		FadeTarget = 0.f;
		return;
	}
	FadeTarget = 1.f;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FDLWaystoneRow* W = DB ? DB->FindWaystone(WaystoneId) : nullptr;
	FadeText = FString::Printf(TEXT("Returning to %s..."), W && !W->TownName.IsEmpty() ? *W->TownName.ToString() : *WaystoneId.ToString());
}

// ------------------------------------------------------------------------------------------------ barks

void UDLQuestControlsComponent::AddBark(UDLQuestNPCComponent* NPC, const FText& Line)
{
	if (!NPC || !NPC->GetOwner() || Line.IsEmpty()) return;
	Barks.RemoveAll([NPC](const FBark& B) { return B.Speaker.Get() == NPC->GetOwner(); });
	FBark& B = Barks.AddDefaulted_GetRef();
	B.Speaker = NPC->GetOwner();
	B.Text = Line.ToString();
	B.Until = GetWorld()->GetTimeSeconds() + 4.5;
}

void UDLQuestControlsComponent::RefreshBarkListeners()
{
	BarkListeners.RemoveAll([](const TObjectPtr<UDLQuestBarkListener>& L) { return !L || !L->NPC.IsValid(); });
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	const APlayerController* PC = GetPC();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!W || !Pawn) return;
	TArray<UDLQuestNPCComponent*> NPCs;
	W->GetAllNPCs(NPCs);
	for (UDLQuestNPCComponent* NPC : NPCs)
	{
		if (!NPC || NPC->bIsBoard || !NPC->GetOwner()) continue;
		if (FVector::DistSquared(NPC->GetOwner()->GetActorLocation(), Pawn->GetActorLocation()) > FMath::Square(4000.f)) continue;
		if (BarkListeners.ContainsByPredicate([NPC](const TObjectPtr<UDLQuestBarkListener>& L) { return L && L->NPC.Get() == NPC; })) continue;
		UDLQuestBarkListener* L = NewObject<UDLQuestBarkListener>(this);
		L->NPC = NPC;
		L->Owner = this;
		NPC->OnBark.AddDynamic(L, &UDLQuestBarkListener::HandleBark);
		BarkListeners.Add(L);
	}
}

// ------------------------------------------------------------------------------------------------ kill markers (server)

void UDLQuestControlsComponent::ServerBuildKillMarkers()
{
	APlayerController* PC = GetPC();
	APlayerState* PS = PC ? PC->PlayerState : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS);
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!Pawn || !Q || !DB) return;

	struct FKillStep { const FQuestObjective* O; const FDLQuestProgress* P; EQuestMarker Type; };
	TArray<FKillStep> Steps;
	const TArray<FDLQuestProgress> Active = Q->GetActiveQuests();
	for (const FDLQuestProgress& P : Active)
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!O || !(O->Type == TEXT("Kill") || O->Type == TEXT("KillTag") || O->Type == TEXT("DefeatBoss") || O->Type == TEXT("Chase"))) continue;
		if (O->Target == TEXT("Any")) continue;   // "kill anything" would mark every enemy
		const FQuestRow* Row = DB->FindQuest(P.QuestId);
		Steps.Add({ O, &P, Row ? Row->Marker : EQuestMarker::Green });
	}
	TArray<FDLQuestKillMarker> Out;
	if (Steps.Num() > 0)
	{
		const FVector Here = Pawn->GetActorLocation();
		TArray<FName> Candidates;
		for (TActorIterator<ADLCharacterBase> It(GetWorld()); It; ++It)
		{
			ADLCharacterBase* Other = *It;
			if (!Other || Other->IsHero() || Other->IsDead()) continue;
			if (FVector::DistSquared(Other->GetActorLocation(), Here) > FMath::Square(5000.f)) continue;
			FDLQuestKillInfo K;
			if (const UDLEnemyBrainComponent* Brain = Other->FindComponentByClass<UDLEnemyBrainComponent>())
			{
				const FDLEnemySpawnInit& Init = Brain->GetSpawnInit();
				K.EnemyId = Init.EnemyId;
				K.NamedId = Init.NamedId;
				K.Family = Init.Family.IsEmpty() ? Brain->GetArchetype().Family : Init.Family;
				K.RegionId = Init.RegionId;
			}
			Candidates.Reset();
			UDLQuestEvents::GetKillTargets(K, Candidates);
			for (const FKillStep& S : Steps)
			{
				if (!Candidates.Contains(S.O->Target)) continue;
				FDLQuestKillMarker& M = Out.AddDefaulted_GetRef();
				M.Enemy = Other;
				M.Type = S.Type;
				M.Current = static_cast<int16>(FMath::Clamp(S.P->Count, 0, 32000));
				M.Needed = static_cast<int16>(FMath::Clamp(S.O->Count, 0, 32000));
				M.bBoss = S.O->Type == TEXT("DefeatBoss");
				M.bNamed = !K.NamedId.IsNone() && S.O->Target == K.NamedId;
				break;
			}
			if (Out.Num() >= 32) break;
		}
	}
	if (Out.Num() > 0 || KillMarkers.Num() > 0)
	{
		KillMarkers = Out;   // server copy only decides whether an empty update is needed
		Client_KillMarkers(Out);
	}
}

void UDLQuestControlsComponent::Client_KillMarkers_Implementation(const TArray<FDLQuestKillMarker>& Markers)
{
	KillMarkers = Markers;
	KillMarkersTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

// ------------------------------------------------------------------------------------------------ overlay

void UDLQuestControlsComponent::DrawHUDOverlay(AHUD* HUD, UCanvas* Canvas, APawn* Hero, float UIScale)
{
	if (!HUD || !Canvas || !HUD->PlayerOwner) return;
	if (UDLQuestControlsComponent* C = HUD->PlayerOwner->FindComponentByClass<UDLQuestControlsComponent>())
	{
		C->Draw(HUD, Canvas, Hero, UIScale);
	}
}

void UDLQuestControlsComponent::Draw(AHUD* HUD, UCanvas* Canvas, APawn* Hero, float S)
{
	using namespace DLQuestControlsPrivate;
	UWorld* World = GetWorld();
	if (!World || !Hero) return;
	const FVector Here = Hero->GetActorLocation();
	UFont* Big = GEngine ? GEngine->GetLargeFont() : nullptr;

	// ---- NPC quest markers (quest_markers_autostart: animated icon per quest type, UMG spec §7a)
	DrawNPCMarkers(Canvas, Hero, S);

	// ---- NPC barks: a line over the speaker for a few seconds
	for (const FBark& B : Barks)
	{
		const AActor* Speaker = B.Speaker.Get();
		if (!Speaker || FVector::DistSquared(Speaker->GetActorLocation(), Here) > FMath::Square(2500.f)) continue;
		FVector2D P;
		if (!QuestControlsProject(Canvas, Speaker->GetActorLocation() + FVector(0.f, 0.f, 120.f), P)) continue;
		float TW = 0.f, TH = 0.f;
		if (UFont* F = GEngine ? GEngine->GetMediumFont() : nullptr) Canvas->StrLen(F, B.Text, TW, TH);
		TW *= 0.8f * S; TH *= 0.8f * S;
		QuestControlsRect(Canvas, FLinearColor(0.f, 0.f, 0.f, 0.55f), P.X - TW * 0.5f - 6.f * S, P.Y - 3.f * S, TW + 12.f * S, TH + 6.f * S);
		QuestControlsText(Canvas, B.Text, P.X, P.Y, QuestControlsParchment, 0.8f * S, true);
	}

	// ---- Enemy kill markers above the nameplates (server picked them for this hero)
	for (const FDLQuestKillMarker& M : KillMarkers)
	{
		const ACharacter* Enemy = Cast<ACharacter>(M.Enemy);
		const ADLCharacterBase* EnemyBase = Cast<ADLCharacterBase>(M.Enemy);
		if (!Enemy || (EnemyBase && EnemyBase->IsDead())) continue;
		if (FVector::DistSquared(Enemy->GetActorLocation(), Here) > FMath::Square(3500.f)) continue;   // same range as the nameplates
		const float Half = Enemy->GetCapsuleComponent() ? Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		FVector2D P;
		if (!QuestControlsProject(Canvas, Enemy->GetActorLocation() + FVector(0.f, 0.f, Half + 35.f), P)) continue;
		// quest_markers_autostart: the quest's own small icon (§7a), x = kill, ! = named target, boss label beside it.
		const FLinearColor Col = M.Type == EQuestMarker::Black ? FLinearColor(0.8f, 0.8f, 0.85f) : UDLQuestUILibrary::GetMarkerColour(M.Type);
		const float Lift = (M.bBoss ? 62.f : 46.f) * S;
		const float IconSize = (M.bBoss ? 30.f : 22.f) * S;
		DLQuestMarkerDraw::FMarkerStyle KillStyle;
		KillStyle.Type = M.Type;
		KillStyle.Glyph = EDLMarkerGlyph::Available;
		KillStyle.GlyphOverride = (M.bNamed || M.bBoss) ? TEXT("!") : TEXT("x");
		KillStyle.bAnimate = !UDLQuestSettings::Get()->bReduceMarkerMotion;
		const FVector2D IconC(P.X, P.Y - Lift);
		DLQuestMarkerDraw::DrawMarker(Canvas, IconC, IconSize, KillStyle, World->GetTimeSeconds());
		FString Label = M.bBoss ? TEXT("BOSS") : FString();
		if (M.Needed > 1) Label = Label.IsEmpty() ? FString::Printf(TEXT("%d/%d"), M.Current, M.Needed) : FString::Printf(TEXT("%s %d/%d"), *Label, M.Current, M.Needed);
		if (!Label.IsEmpty()) QuestControlsText(Canvas, Label, IconC.X + IconSize * 0.75f, IconC.Y - 9.f * S, Col, 0.85f * S, false);
	}

	// ---- quest_markers_autostart: "New campaign quest" / "Quest accepted" banner
	DrawStartedBanner(Canvas, S);

	// ---- Picker / canvas journal
	if (IsPickerOpen()) DrawPicker(Canvas, S);
	else if (bCanvasJournal) DrawJournal(Canvas, S);

	// ---- Return arrival fade (over everything)
	if (FadeAlpha > 0.01f)
	{
		QuestControlsRect(Canvas, FLinearColor(0.f, 0.f, 0.f, FadeAlpha), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
		if (FadeTarget > 0.f && !FadeText.IsEmpty())
		{
			QuestControlsText(Canvas, FadeText, Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f, QuestControlsGold * FadeAlpha, 1.3f * S, true, Big);
		}
	}
}

void UDLQuestControlsComponent::DrawPicker(UCanvas* Canvas, float S)
{
	using namespace DLQuestControlsPrivate;
	const int32 Rows = FMath::Max(1, PickerRows.Num());
	const float W = 420.f * S, LineH = 28.f * S;
	const float H = 70.f * S + Rows * LineH + 34.f * S;
	const float X = Canvas->ClipX * 0.5f - W * 0.5f, Y = Canvas->ClipY * 0.28f;
	QuestControlsRect(Canvas, FLinearColor(0.004f, 0.003f, 0.003f, 0.92f), X, Y, W, H);
	QuestControlsRect(Canvas, FLinearColor(0.42f, 0.26f, 0.08f, 1.f), X, Y, W, 2.f);
	QuestControlsRect(Canvas, FLinearColor(0.42f, 0.26f, 0.08f, 1.f), X, Y + H - 2.f, W, 2.f);
	QuestControlsText(Canvas, PickerTitle, X + W * 0.5f, Y + 14.f * S, QuestControlsGold, 1.0f * S, true);
	if (PickerRows.Num() == 0)
	{
		QuestControlsText(Canvas, PickerMode == EPicker::Return ? TEXT("No Waystone attuned yet.") : TEXT("You are not locked out of anything."),
			X + W * 0.5f, Y + 60.f * S, QuestControlsDim, 0.85f * S, true);
	}
	for (int32 i = 0; i < PickerRows.Num(); ++i)
	{
		const float RowY = Y + 56.f * S + i * LineH;
		const bool bSel = i == PickerSelection;
		if (bSel) QuestControlsRect(Canvas, FLinearColor(0.12f, 0.075f, 0.025f, 0.9f), X + 8.f * S, RowY - 3.f * S, W - 16.f * S, LineH - 2.f * S);
		const FString Key = i < 9 ? FString::Printf(TEXT("%d"), i + 1) : TEXT(" ");
		QuestControlsText(Canvas, Key, X + 22.f * S, RowY, QuestControlsGold, 0.9f * S, false);
		QuestControlsText(Canvas, PickerRows[i].Label, X + 50.f * S, RowY, bSel ? FLinearColor::White : QuestControlsParchment, 0.9f * S, false);
	}
	QuestControlsText(Canvas, TEXT("1-9 or Up/Down + Enter to choose     Esc to close"), X + W * 0.5f, Y + H - 26.f * S, QuestControlsDim, 0.7f * S, true);
}

void UDLQuestControlsComponent::DrawJournal(UCanvas* Canvas, float S)
{
	using namespace DLQuestControlsPrivate;
	const APlayerController* PC = GetPC();
	const UDLQuestComponent* Q = PC ? UDLQuestComponent::FindFor(PC->PlayerState) : nullptr;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!Q || !DB) return;
	const TArray<FDLQuestProgress> Active = Q->GetActiveQuests();
	const float W = 520.f * S, LineH = 22.f * S;
	const int32 Shown = FMath::Min(Active.Num(), 14);
	const float H = 60.f * S + FMath::Max(1, Shown) * LineH * 2.f + 24.f * S;
	const float X = Canvas->ClipX - W - 30.f * S, Y = Canvas->ClipY * 0.12f;
	QuestControlsRect(Canvas, FLinearColor(0.004f, 0.003f, 0.003f, 0.9f), X, Y, W, H);
	QuestControlsRect(Canvas, FLinearColor(0.42f, 0.26f, 0.08f, 1.f), X, Y, W, 2.f);
	QuestControlsText(Canvas, FString::Printf(TEXT("Quest Journal  (%d)"), Active.Num()), X + W * 0.5f, Y + 12.f * S, QuestControlsGold, 1.0f * S, true);
	if (Active.Num() == 0)
	{
		QuestControlsText(Canvas, TEXT("No active quests."), X + W * 0.5f, Y + 52.f * S, QuestControlsDim, 0.85f * S, true);
	}
	for (int32 i = 0; i < Shown; ++i)
	{
		const FDLQuestProgress& P = Active[i];
		const FQuestRow* Row = DB->FindQuest(P.QuestId);
		const float RowY = Y + 48.f * S + i * LineH * 2.f;
		const FLinearColor Col = Row ? UDLQuestUILibrary::GetMarkerColour(Row->Marker) : QuestControlsParchment;
		QuestControlsText(Canvas, DB->GetQuestName(P.QuestId).ToString(), X + 16.f * S, RowY, Row && Row->Marker == EQuestMarker::Black ? QuestControlsParchment : Col, 0.85f * S, false);
		FString Step;
		if (P.State == EDLQuestState::Active)
		{
			if (const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step)) Step = UDLQuestUILibrary::DescribeObjective(this, *O, P.Count).ToString();
		}
		else
		{
			Step = TEXT("Return to the quest giver.");
		}
		QuestControlsText(Canvas, Step, X + 32.f * S, RowY + LineH * 0.9f, QuestControlsDim, 0.72f * S, false);
	}
	QuestControlsText(Canvas, TEXT("J to close"), X + W * 0.5f, Y + H - 20.f * S, QuestControlsDim, 0.65f * S, true);
}

// ------------------------------------------------------------------------------------------------ quest_markers_autostart

namespace DLQuestControlsPrivate
{
	void QuestMarkerText(UCanvas* Canvas, const FText& Txt, float X, float Y, const FLinearColor& Colour, float Scale, UFont* Font = nullptr)
	{
		if (!Canvas || Txt.IsEmpty()) return;
		UFont* F = Font ? Font : (GEngine ? GEngine->GetMediumFont() : nullptr);
		if (!F) return;
		FCanvasTextItem Item(FVector2D(X, Y), Txt, F, Colour);   // FText: already localized (NSLOCTEXT / table text)
		Item.Scale = FVector2D(Scale, Scale);
		Item.bCentreX = true;
		Item.bOutlined = true;
		Item.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.85f * Colour.A);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	FText QuestMarkerTypeLabel(EQuestMarker Type)
	{
		switch (Type)
		{
		case EQuestMarker::Yellow: return NSLOCTEXT("DLQuestMarkers", "TypeCampaign", "Campaign");
		case EQuestMarker::Green: return NSLOCTEXT("DLQuestMarkers", "TypeSide", "Side quest");
		case EQuestMarker::Blue: return NSLOCTEXT("DLQuestMarkers", "TypeBoard", "Town board");
		case EQuestMarker::Red: return NSLOCTEXT("DLQuestMarkers", "TypeRed", "Red Omen");
		case EQuestMarker::Black: return NSLOCTEXT("DLQuestMarkers", "TypeBlack", "Second Breath");
		}
		return FText::GetEmpty();
	}

	FText QuestMarkerStateLabel(const FDLNPCMarkerState& State)
	{
		switch (State.Glyph)
		{
		case EDLMarkerGlyph::Available: return NSLOCTEXT("DLQuestMarkers", "StateAvailable", "quest available");
		case EDLMarkerGlyph::TurnIn: return NSLOCTEXT("DLQuestMarkers", "StateTurnIn", "talk to continue");
		case EDLMarkerGlyph::InProgress: return NSLOCTEXT("DLQuestMarkers", "StateInProgress", "in progress");
		case EDLMarkerGlyph::Locked: return FText::Format(NSLOCTEXT("DLQuestMarkers", "StateLocked", "from level {0}"), State.LockedLevel);
		default: return FText::GetEmpty();
		}
	}
}

void UDLQuestControlsComponent::DrawNPCMarkers(UCanvas* Canvas, APawn* Hero, float S)
{
	using namespace DLQuestControlsPrivate;
	UWorld* World = GetWorld();
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	const UDLQuestSettings* Set = UDLQuestSettings::Get();
	if (!World || !Hero || !W || !Set || !Canvas) return;

	const float Range = FMath::Max(5.f, Set->NPCMarkerRange_m) * 100.f;
	const float CampaignRange = FMath::Max(Range, Set->CampaignMarkerRange_m * 100.f);
	const float NameRange = FMath::Max(0.f, Set->NPCMarkerNameRange_m) * 100.f;
	const float BaseSize = FMath::Max(16.f, Set->NPCMarkerSizePx) * S;
	const bool bAnimate = !Set->bReduceMarkerMotion;
	const float Time = World->GetTimeSeconds();
	const double Now = World->GetRealTimeSeconds();
	const float Dt = FMath::Min(World->GetDeltaSeconds(), 0.1f);
	const FVector Here = Hero->GetActorLocation();
	const APlayerController* PC = GetPC();
	const FVector Cam = (PC && PC->PlayerCameraManager) ? PC->PlayerCameraManager->GetCameraLocation() : Here;

	struct FItem { const UDLQuestNPCComponent* NPC = nullptr; const AActor* Owner = nullptr; FDLNPCMarkerState State; FVector Head; float Dist = 0.f; float MaxRange = 0.f; };
	TArray<FItem> Items;
	TArray<UDLQuestNPCComponent*> NPCs;
	W->GetAllNPCs(NPCs);
	for (const UDLQuestNPCComponent* NPC : NPCs)
	{
		const AActor* Owner = NPC ? NPC->GetOwner() : nullptr;
		if (!Owner || Owner->IsHidden()) continue;
		const float DistSq = FVector::DistSquared(Owner->GetActorLocation(), Here);
		if (DistSq > FMath::Square(CampaignRange)) continue;
		const FDLNPCMarkerState State = NPC->GetMarkerStateForLocalHero();
		if (State.Glyph == EDLMarkerGlyph::None) continue;
		// Campaign givers and campaign turn-ins are seen from farther away: they are the next step of the story.
		const bool bCampaign = State.Type == EQuestMarker::Yellow && (State.Glyph == EDLMarkerGlyph::Available || State.Glyph == EDLMarkerGlyph::TurnIn);
		const float MaxRange = bCampaign ? CampaignRange : Range;
		if (DistSq > FMath::Square(MaxRange)) continue;
		FItem& It = Items.AddDefaulted_GetRef();
		It.NPC = NPC;
		It.Owner = Owner;
		It.State = State;
		It.Dist = FMath::Sqrt(DistSq);
		It.MaxRange = MaxRange;
		const UCapsuleComponent* Capsule = Owner->FindComponentByClass<UCapsuleComponent>();
		const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.f;
		It.Head = (Capsule ? Capsule->GetComponentLocation() : Owner->GetActorLocation()) + FVector(0.f, 0.f, HalfHeight + 30.f);
	}
	// Far ones first, so the nearest marker is drawn on top.
	Items.Sort([](const FItem& A, const FItem& B) { return A.Dist > B.Dist; });

	for (const FItem& It : Items)
	{
		// Faded (not hidden) when a wall is between the camera and the NPC's head. Traced at most ~4x a second per NPC.
		FMarkerVis& Vis = MarkerVis.FindOrAdd(TWeakObjectPtr<const AActor>(It.Owner));
		if (Now >= Vis.NextTrace)
		{
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(DLQuestMarkerLOS), false);
			Params.AddIgnoredActor(It.Owner);
			Params.AddIgnoredActor(Hero);
			Vis.bBlocked = World->LineTraceSingleByChannel(Hit, Cam, It.Head, ECC_Visibility, Params);
			Vis.NextTrace = Now + 0.22 + FMath::FRand() * 0.1;
		}
		Vis.Alpha = FMath::FInterpTo(Vis.Alpha, Vis.bBlocked ? 0.35f : 1.f, Dt, 8.f);

		FVector2D P;
		if (!QuestControlsProject(Canvas, It.Head, P)) continue;
		const float Far = FMath::Clamp(It.Dist / It.MaxRange, 0.f, 1.f);
		const float EdgeFade = 1.f - FMath::Clamp((Far - 0.85f) / 0.15f, 0.f, 1.f);
		const float Size = BaseSize * FMath::Lerp(1.f, 0.6f, Far);
		const bool bShowName = NameRange > 0.f && It.Dist <= NameRange;

		DLQuestMarkerDraw::FMarkerStyle Style;
		Style.Type = It.State.Type;
		Style.Glyph = It.State.Glyph;
		Style.LockedLevel = It.State.LockedLevel;
		Style.Alpha = Vis.Alpha * EdgeFade;
		Style.bAnimate = bAnimate;
		// Room for the name lines between the icon and the head when they are shown.
		const float Lift = Size * 0.8f + (bShowName ? 34.f * S : 0.f);
		const float Bottom = DLQuestMarkerDraw::DrawMarker(Canvas, FVector2D(P.X, P.Y - Lift), Size, Style, Time);

		if (bShowName)
		{
			// Town NPCs have no nameplate: their name + "Campaign · quest available" under the marker (mockup 06).
			const float NameA = Style.Alpha;
			const FLinearColor NameCol(0.55f, 0.92f, 0.58f, NameA);
			const FText Name = It.NPC->GetDisplayName();
			QuestMarkerText(Canvas, Name, P.X, Bottom + 6.f * S, NameCol, 0.8f * S);
			FLinearColor SubCol = It.State.Type == EQuestMarker::Black ? FLinearColor(0.8f, 0.8f, 0.85f) : UDLQuestUILibrary::GetMarkerColour(It.State.Type);
			if (It.State.Glyph == EDLMarkerGlyph::InProgress || It.State.Glyph == EDLMarkerGlyph::Locked) SubCol = QuestControlsDim;
			SubCol.A = NameA;
			const FText Sub = FText::Format(NSLOCTEXT("DLQuestMarkers", "Sub", "{0} · {1}"), QuestMarkerTypeLabel(It.State.Type), QuestMarkerStateLabel(It.State));
			QuestMarkerText(Canvas, Sub, P.X, Bottom + 22.f * S, SubCol, 0.66f * S);
		}
	}

	// Forget NPCs that streamed out.
	if (Now >= NextMarkerVisCleanup)
	{
		NextMarkerVisCleanup = Now + 5.0;
		for (auto It = MarkerVis.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}
}

void UDLQuestControlsComponent::DrawStartedBanner(UCanvas* Canvas, float S)
{
	using namespace DLQuestControlsPrivate;
	UWorld* World = GetWorld();
	if (!World || !Canvas) return;
	if (UDLQuestComponent* Quests = UDLQuestComponent::GetLocal(this))
	{
		TArray<UDLQuestComponent::FStartedBanner> New;
		Quests->PopStartedBanners(New);
		for (const UDLQuestComponent::FStartedBanner& B : New)
		{
			if (!StartedBanners.ContainsByPredicate([&B](const FStartedBannerView& V) { return V.QuestId == B.QuestId; }))
			{
				StartedBanners.Add({ B.QuestId, B.bAuto, -1.0 });
			}
		}
	}
	if (StartedBanners.Num() == 0) return;
	const UDLQuestSettings* Set = UDLQuestSettings::Get();
	if (!Set || !Set->bQuestStartedBanner) { StartedBanners.Reset(); return; }

	const double Now = World->GetRealTimeSeconds();
	FStartedBannerView& B = StartedBanners[0];
	if (B.Start < 0.0) B.Start = Now;
	const float Duration = B.bAuto ? 7.f : 4.5f;
	const float T = float(Now - B.Start);
	if (T >= Duration) { StartedBanners.RemoveAt(0); return; }
	const float A = FMath::Clamp(T / 0.35f, 0.f, 1.f) * FMath::Clamp((Duration - T) / 0.8f, 0.f, 1.f);

	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FQuestRow* Row = DB ? DB->FindQuest(B.QuestId) : nullptr;
	if (!DB || !Row) { StartedBanners.RemoveAt(0); return; }
	const EQuestMarker Type = Row->Marker;
	FLinearColor TypeCol = Type == EQuestMarker::Black ? FLinearColor(0.82f, 0.84f, 0.9f) : UDLQuestUILibrary::GetMarkerColour(Type);

	FText Header;
	if (B.bAuto && Type == EQuestMarker::Yellow) Header = NSLOCTEXT("DLQuestMarkers", "BannerNewCampaign", "NEW CAMPAIGN QUEST");
	else if (B.bAuto) Header = NSLOCTEXT("DLQuestMarkers", "BannerNew", "NEW QUEST");
	else Header = NSLOCTEXT("DLQuestMarkers", "BannerAccepted", "QUEST ACCEPTED");
	const FText QuestName = DB->GetQuestName(B.QuestId);
	FText Objective;
	if (const UDLQuestComponent* Quests = UDLQuestComponent::GetLocal(this))
	{
		FDLQuestProgress Prog;
		if (Quests->GetProgress(B.QuestId, Prog))
		{
			if (const FQuestObjective* O = DB->FindObjective(B.QuestId, Prog.Step))
			{
				Objective = UDLQuestUILibrary::DescribeObjective(this, *O, Prog.Count);
			}
		}
	}

	// Dark band that fades out to the sides and a thin purple line above and below (no hard rectangle, Royal style).
	const float CX = Canvas->ClipX * 0.5f;
	const float Top = Canvas->ClipY * 0.15f;
	const float BandW = 820.f * S, BandH = (Objective.IsEmpty() ? 96.f : 122.f) * S + (B.bAuto ? 18.f * S : 0.f);
	const int32 Strips = 32;
	for (int32 i = 0; i < Strips; ++i)
	{
		const float U = (i + 0.5f) / Strips * 2.f - 1.f;   // -1..1
		const float Edge = 1.f - U * U;
		const float X = CX - BandW * 0.5f + BandW * i / Strips;
		QuestControlsRect(Canvas, FLinearColor(0.02f, 0.008f, 0.03f, 0.78f * Edge * A), X, Top, BandW / Strips + 1.f, BandH);
		const FLinearColor Line(0.55f, 0.32f, 0.85f, 0.85f * Edge * A);
		QuestControlsRect(Canvas, Line, X, Top, BandW / Strips + 1.f, FMath::Max(1.f, 2.f * S));
		QuestControlsRect(Canvas, Line, X, Top + BandH - FMath::Max(1.f, 2.f * S), BandW / Strips + 1.f, FMath::Max(1.f, 2.f * S));
	}

	UFont* Big = GEngine ? GEngine->GetLargeFont() : nullptr;
	const FLinearColor HeaderCol(0.95f, 0.78f, 0.35f, A);
	QuestMarkerText(Canvas, Header, CX, Top + 10.f * S, HeaderCol, 0.8f * S);

	// Quest icon left of the name, the name in its quest colour.
	float NameW = 0.f, NameH = 0.f;
	if (Big) Canvas->StrLen(Big, QuestName.ToString(), NameW, NameH);
	NameW *= 1.25f * S;
	FLinearColor NameCol = TypeCol;
	NameCol.A = A;
	QuestMarkerText(Canvas, QuestName, CX, Top + 32.f * S, NameCol, 1.25f * S, Big);
	DLQuestMarkerDraw::FMarkerStyle Style;
	Style.Type = Type;
	Style.Glyph = EDLMarkerGlyph::Available;
	Style.Alpha = A;
	Style.bAnimate = !Set->bReduceMarkerMotion;
	DLQuestMarkerDraw::DrawMarker(Canvas, FVector2D(CX - NameW * 0.5f - 30.f * S, Top + 32.f * S + NameH * 0.625f * S), 34.f * S, Style, World->GetTimeSeconds());

	float LineY = Top + 32.f * S + NameH * 1.25f * S + 6.f * S;
	if (!Objective.IsEmpty())
	{
		QuestMarkerText(Canvas, FText::Format(NSLOCTEXT("DLQuestMarkers", "BannerObjective", "> {0}"), Objective), CX, LineY, FLinearColor(0.86f, 0.80f, 0.66f, A), 0.9f * S);
		LineY += 22.f * S;
	}
	if (B.bAuto)
	{
		QuestMarkerText(Canvas, NSLOCTEXT("DLQuestMarkers", "BannerHint", "Follow the marker. J opens the quest journal."), CX, LineY, FLinearColor(0.6f, 0.56f, 0.5f, A), 0.7f * S);
	}
}
