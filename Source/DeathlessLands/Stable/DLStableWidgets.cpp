#include "Stable/DLStableWidgets.h"

#include "Stable/DLMountPortraitSubsystem.h"
#include "Stable/DLStableSettings.h"
#include "Stable/DLStableSubsystem.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Input/DLKeybindSubsystem.h"
#include "Inventory/DLInventoryComponent.h"
#include "Loot/DLItemRarityLibrary.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "Audio/DLSoundLibrary.h"

#define LOCTEXT_NAMESPACE "DLStable"

namespace DLStablePrivate
{
	const FLinearColor Parchment(0.6939f, 0.6240f, 0.5210f, 1.f);   // Royal text colours (linear)
	const FLinearColor Gold(0.8070f, 0.5711f, 0.1946f, 1.f);
	const FLinearColor Dim(0.2747f, 0.2307f, 0.1746f, 1.f);
	const FLinearColor Good(0.32f, 0.75f, 0.36f, 1.f);

	void SetShown(UWidget* W, bool bShown, ESlateVisibility On = ESlateVisibility::SelfHitTestInvisible)
	{
		if (W) W->SetVisibility(bShown ? On : ESlateVisibility::Collapsed);
	}
	void SetText(UTextBlock* T, const FText& Text) { if (T) T->SetText(Text); }

	APlayerController* PCOf(const UUserWidget* W) { return W ? W->GetOwningPlayer() : nullptr; }

	/** Ride / dismount through the server (the toggle ability keeps the summon cast). */
	void RequestRide(UDLMountComponent* M) { if (M) M->ServerRequestToggle(); }
	void RequestPet(UDLMountComponent* M)
	{
		if (!M) return;
		if (M->GetMountState() == EDLMountState::Stowed) M->ServerRequestSummonPet();
		else M->ServerRequestStow();
	}
	FText PetButtonText(EDLMountState S)
	{
		return S == EDLMountState::Stowed ? LOCTEXT("Call", "CALL") : LOCTEXT("Dismiss", "DISMISS");
	}
	FText RideButtonText(EDLMountState S)
	{
		return S == EDLMountState::Mounted ? LOCTEXT("Dismount", "DISMOUNT") : LOCTEXT("Ride", "RIDE  (H)");
	}
	UDLStableSubsystem* StableSub(const UUserWidget* W)
	{
		const APlayerController* PC = PCOf(W);
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		return LP ? LP->GetSubsystem<UDLStableSubsystem>() : nullptr;
	}
}

// ================================================================================================ helpers

TArray<FDLInventoryEntry> DLStableUI::GatherMounts(const UDLInventoryComponent* Inv)
{
	TArray<FDLInventoryEntry> Out;
	if (!Inv) return Out;
	FDLInventoryEntry Worn;
	if (Inv->GetEquipped(EDLEquipSlot::Mount, Worn) && Worn.Kind == EDLEntryKind::Mount) Out.Add(Worn);
	for (const FDLInventoryEntry& E : Inv->GetBag(EDLBag::Stable))
	{
		if (E.Kind == EDLEntryKind::Mount) Out.Add(E);
	}
	return Out;
}

FText DLStableUI::StateText(EDLMountState State)
{
	switch (State)
	{
	case EDLMountState::Mounted: return LOCTEXT("StRiding", "Riding");
	case EDLMountState::Pet:     return LOCTEXT("StFollow", "Following you");
	case EDLMountState::Stowed:  return LOCTEXT("StResting", "Resting (dismissed)");
	default:                     return LOCTEXT("StStable", "In the stable");
	}
}

FText DLStableUI::TypeLine(const FDLMountInstance& Mount)
{
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(Mount.MountId);
	const FText Type = Def ? Def->DisplayName : FText::FromName(Mount.MountId);
	return FText::Format(LOCTEXT("TypeLine", "{0} {1}  ·  +{2}% speed"), FText::FromName(UDLMountLibrary::RarityRowName(Mount.Rarity)), Type,
		FText::AsNumber(FMath::RoundToInt(Mount.SpeedBonus * 100.f)));
}

void DLStableUI::SetPortrait(UImage* Image, const UObject* WorldContext, const FDLMountInstance& Mount)
{
	if (!Image) return;
	UObject* Resource = nullptr;
	if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(WorldContext))
	{
		Resource = P->GetPortrait(Mount.MountId, Mount.LookSeed);
	}
	if (!Resource)
	{
		if (const FDLMountDefRow* Def = UDLMountLibrary::FindMount(Mount.MountId))
		{
			Resource = Def->Icon.IsNull() ? nullptr : Def->Icon.LoadSynchronous();
		}
	}
	if (Resource)
	{
		Image->SetBrushResourceObject(Resource);
		Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Image->SetVisibility(ESlateVisibility::Hidden);
	}
}

UDLMountComponent* DLStableUI::LocalMount(const UUserWidget* W)
{
	const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return Pawn ? UDLMountComponent::FindFor(Pawn) : nullptr;
}

UDLInventoryComponent* DLStableUI::LocalInventory(const UUserWidget* W)
{
	const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
	return PC ? UDLInventoryComponent::FindFor(PC->PlayerState) : nullptr;
}

// ================================================================================================ card

void UDLRoyalStableCard::NativeConstruct()
{
	Super::NativeConstruct();
	if (CardButton) CardButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableCard::HandleClicked);
}

void UDLRoyalStableCard::HandleClicked()
{
	OnPicked.ExecuteIfBound(EntryId);
}

void UDLRoyalStableCard::SetMount(const FDLInventoryEntry& Entry, bool bEquipped, bool bSelected)
{
	EntryId = Entry.EntryId;
	const FLinearColor RC = DLRoyalUI::RarityColor(Entry.Mount.Rarity);
	if (NameText) { NameText->SetText(UDLMountLibrary::GetMountDisplayName(Entry.Mount)); NameText->SetColorAndOpacity(FSlateColor(RC)); }
	if (InfoText)
	{
		const FText Traits = Entry.Mount.Traits.Num() > 0
			? FText::Format(LOCTEXT("CardTraits", "{0} trait(s)"), FText::AsNumber(Entry.Mount.Traits.Num()))
			: LOCTEXT("CardNoTraits", "harmless");
		InfoText->SetText(FText::Format(LOCTEXT("CardInfo", "+{0}% speed  ·  {1}"), FText::AsNumber(FMath::RoundToInt(Entry.Mount.SpeedBonus * 100.f)), Traits));
	}
	if (RarityRim) RarityRim->SetColorAndOpacity(RC);
	DLStablePrivate::SetShown(SelectGlow, bSelected, ESlateVisibility::HitTestInvisible);
	DLStablePrivate::SetShown(EquippedBadge, bEquipped, ESlateVisibility::HitTestInvisible);
	DLStableUI::SetPortrait(Portrait, this, Entry.Mount);
	SetToolTipText(FText::Join(FText::FromString(TEXT("\n")), UDLMountLibrary::GetMountTooltipLines(Entry.Mount)));
}

// ================================================================================================ window

void UDLRoyalStableWindow::NativeConstruct()
{
	Super::NativeConstruct();
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnClose);
	if (EquipButton) EquipButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnEquip);
	if (RideButton) RideButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnRide);
	if (PetButton) PetButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnPet);
	if (GaitButton) GaitButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnGait);
	if (RenameButton) RenameButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnRename);
	if (RenameBox) RenameBox->OnTextCommitted.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnRenameCommitted);
	if (ReleaseButton) ReleaseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnRelease);
	DLStablePrivate::SetText(TitleText, LOCTEXT("Title", "STABLE"));
	BindSources();
	Rebuild();
}

void UDLRoyalStableWindow::NativeDestruct()
{
	UnbindSources();
	if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(this)) P->StopPreview();
	Super::NativeDestruct();
}

void UDLRoyalStableWindow::BindSources()
{
	UDLInventoryComponent* Inv = DLStableUI::LocalInventory(this);
	if (Inv != BoundInv.Get())
	{
		if (UDLInventoryComponent* Old = BoundInv.Get())
		{
			Old->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalStableWindow::OnInvChanged);
			Old->OnResult.RemoveDynamic(this, &UDLRoyalStableWindow::OnInvResult);
		}
		BoundInv = Inv;
		if (Inv)
		{
			Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnInvChanged);
			Inv->OnResult.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnInvResult);
		}
	}
	UDLMountComponent* M = DLStableUI::LocalMount(this);
	if (M != BoundMount.Get())
	{
		if (UDLMountComponent* Old = BoundMount.Get())
		{
			Old->OnMountStateChanged.RemoveDynamic(this, &UDLRoyalStableWindow::OnMountState);
			Old->OnMountFailedClient.RemoveDynamic(this, &UDLRoyalStableWindow::OnMountFailed);
		}
		BoundMount = M;
		if (M)
		{
			M->OnMountStateChanged.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnMountState);
			M->OnMountFailedClient.AddUniqueDynamic(this, &UDLRoyalStableWindow::OnMountFailed);
		}
	}
}

void UDLRoyalStableWindow::UnbindSources()
{
	if (UDLInventoryComponent* Old = BoundInv.Get())
	{
		Old->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalStableWindow::OnInvChanged);
		Old->OnResult.RemoveDynamic(this, &UDLRoyalStableWindow::OnInvResult);
	}
	if (UDLMountComponent* Old = BoundMount.Get())
	{
		Old->OnMountStateChanged.RemoveDynamic(this, &UDLRoyalStableWindow::OnMountState);
		Old->OnMountFailedClient.RemoveDynamic(this, &UDLRoyalStableWindow::OnMountFailed);
	}
	BoundInv = nullptr;
	BoundMount = nullptr;
}

void UDLRoyalStableWindow::OnShown(bool bInShown)
{
	bShown = bInShown;
	ReleaseArmedId.Invalidate();
	if (bShown)
	{
		BindSources();
		Rebuild();
	}
	else if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(this))
	{
		P->StopPreview();   // no capture while the window is closed
	}
}

bool UDLRoyalStableWindow::GetSelected(FDLInventoryEntry& Out) const
{
	const UDLInventoryComponent* Inv = BoundInv.Get();
	return Inv && SelectedId.IsValid() && Inv->FindEntry(SelectedId, Out) && Out.Kind == EDLEntryKind::Mount;
}

bool UDLRoyalStableWindow::IsSelectedEquipped() const
{
	FDLInventoryEntry E;
	return GetSelected(E) && E.IsEquipped();
}

void UDLRoyalStableWindow::Rebuild()
{
	const UDLInventoryComponent* Inv = BoundInv.Get();
	const TArray<FDLInventoryEntry> Mounts = DLStableUI::GatherMounts(Inv);
	if (CountText && Inv)
	{
		CountText->SetText(FText::Format(LOCTEXT("Count", "{0} / {1} stalls"), FText::AsNumber(Inv->GetUsedSlots(EDLBag::Stable)), FText::AsNumber(Inv->GetBagSize(EDLBag::Stable))));
	}
	// keep the selection if it still exists, else the worn mount, else the first
	if (!Mounts.ContainsByPredicate([this](const FDLInventoryEntry& E) { return E.EntryId == SelectedId; }))
	{
		SelectedId = Mounts.Num() > 0 ? Mounts[0].EntryId : FGuid();
	}
	if (MountList)
	{
		const TSoftClassPtr<UUserWidget>& CardSoft = UDLStableSettings::Get()->StableCardClass;
		UClass* CardClass = CardSoft.IsNull() ? nullptr : CardSoft.LoadSynchronous();
		if (!CardClass || !CardClass->IsChildOf(UDLRoyalStableCard::StaticClass())) CardClass = UDLRoyalStableCard::StaticClass();
		while (CardPool.Num() < Mounts.Num())
		{
			UDLRoyalStableCard* Card = CreateWidget<UDLRoyalStableCard>(GetOwningPlayer(), CardClass);
			if (!Card) break;
			Card->OnPicked.BindUObject(this, &UDLRoyalStableWindow::Select);
			MountList->AddChild(Card);
			if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Card->Slot)) VSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
			CardPool.Add(Card);
		}
		for (int32 i = 0; i < CardPool.Num(); ++i)
		{
			if (i < Mounts.Num())
			{
				CardPool[i]->SetMount(Mounts[i], Mounts[i].IsEquipped(), Mounts[i].EntryId == SelectedId);
				CardPool[i]->SetVisibility(ESlateVisibility::Visible);
			}
			else
			{
				CardPool[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
	DLStablePrivate::SetShown(EmptyText, Mounts.Num() == 0);
	DLStablePrivate::SetText(EmptyText, LOCTEXT("Empty", "No mounts yet.\nAny foe can drop one (about 1 in 300), elites and bosses more often.\nEvery mount also walks beside you as a pet."));
	DLStablePrivate::SetShown(DetailPanel, Mounts.Num() > 0);
	RefreshDetail();
}

void UDLRoyalStableWindow::Select(const FGuid& EntryId)
{
	if (SelectedId == EntryId) return;
	SelectedId = EntryId;
	ReleaseArmedId.Invalidate();
	UDLSoundLibrary::PlayUISound(GetOwningPlayer(), TEXT("UI.Click"));
	Rebuild();
}

void UDLRoyalStableWindow::AddLine(UVerticalBox* Box, const FText& Text, const FLinearColor& Color, int32 Size)
{
	if (!Box || !WidgetTree) return;
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(Text);
	T->SetColorAndOpacity(FSlateColor(Color));
	T->SetAutoWrapText(true);
	if (const UTextBlock* Template = TypeText.Get())
	{
		FSlateFontInfo Font = Template->GetFont();   // the layout's Royal font, at the size asked
		Font.Size = Size;
		T->SetFont(Font);
	}
	Box->AddChild(T);
}

void UDLRoyalStableWindow::RefreshDetail()
{
	FDLInventoryEntry E;
	const bool bHas = GetSelected(E);
	UDLMountPortraitSubsystem* Portraits = UDLMountPortraitSubsystem::Get(this);
	if (!bHas)
	{
		if (Portraits) Portraits->StopPreview();
		RefreshButtons();
		return;
	}
	const FDLMountInstance& M = E.Mount;
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(M.MountId);
	if (NameText) { NameText->SetText(UDLMountLibrary::GetMountDisplayName(M)); NameText->SetColorAndOpacity(FSlateColor(DLRoyalUI::RarityColor(M.Rarity))); }
	DLStablePrivate::SetText(TypeText, DLStableUI::TypeLine(M));
	DLStablePrivate::SetText(FlavorText, Def ? Def->Flavor : FText::GetEmpty());
	if (StatsBox)
	{
		StatsBox->ClearChildren();
		for (const FText& Line : UDLMountLibrary::GetMountTooltipLines(M))
		{
			AddLine(StatsBox, Line, DLStablePrivate::Parchment, 13);
		}
	}
	if (TraitsBox)
	{
		TraitsBox->ClearChildren();
		if (M.Traits.Num() == 0)
		{
			AddLine(TraitsBox, LOCTEXT("NoTraits", "No battle trait: a peaceful companion."), DLStablePrivate::Dim, 13);
		}
		for (const FName& TraitId : M.Traits)
		{
			const FDLPetTraitRow* Row = UDLMountLibrary::FindTrait(TraitId);
			AddLine(TraitsBox, Row ? Row->DisplayName : FText::FromName(TraitId), DLStablePrivate::Gold, 14);
			AddLine(TraitsBox, UDLMountLibrary::GetTraitDescription(TraitId), DLStablePrivate::Parchment, 12);
		}
	}
	if (RenameBox) RenameBox->SetHintText(LOCTEXT("RenameHint", "Give it a name..."));
	if (PreviewImage && Portraits && bShown)
	{
		if (UTextureRenderTarget2D* RT = Portraits->StartPreview(M.MountId, M.LookSeed))
		{
			PreviewImage->SetBrushResourceObject(RT);
			PreviewImage->SetVisibility(ESlateVisibility::Visible);   // takes the drag-to-turn clicks
		}
		Portraits->SetPreviewSpeed(GaitIndex == 0 ? 0.f : (Def ? (GaitIndex == 1 ? Def->WalkClipSpeed : Def->RunClipSpeed) : 300.f));
	}
	RefreshButtons();
}

void UDLRoyalStableWindow::RefreshButtons()
{
	FDLInventoryEntry E;
	const bool bHas = GetSelected(E);
	const bool bWorn = bHas && E.IsEquipped();
	const UDLMountComponent* M = BoundMount.Get();
	const EDLMountState State = (bWorn && M) ? M->GetMountState() : EDLMountState::None;
	DLStablePrivate::SetText(StateText, bWorn ? DLStableUI::StateText(State) : DLStableUI::StateText(EDLMountState::None));
	if (StateText) StateText->SetColorAndOpacity(FSlateColor(bWorn ? DLStablePrivate::Good : DLStablePrivate::Dim));

	if (EquipButton) EquipButton->SetIsEnabled(bHas && !E.bTradeLocked);
	DLStablePrivate::SetText(EquipText, bWorn ? LOCTEXT("Unequip", "STABLE IT") : LOCTEXT("Equip", "TAKE OUT"));
	if (RideButton) RideButton->SetIsEnabled(bWorn && M);
	DLStablePrivate::SetText(RideText, DLStablePrivate::RideButtonText(State));
	if (PetButton) PetButton->SetIsEnabled(bWorn && M && State != EDLMountState::None);
	DLStablePrivate::SetText(PetText, DLStablePrivate::PetButtonText(State));
	if (RenameButton) RenameButton->SetIsEnabled(bHas);
	if (ReleaseButton) ReleaseButton->SetIsEnabled(bHas && !E.bTradeLocked);
	const bool bArmed = bHas && ReleaseArmedId == E.EntryId && ReleaseArmedLeft > 0.f;
	DLStablePrivate::SetText(ReleaseText, bArmed ? LOCTEXT("ReleaseSure", "CLICK AGAIN: GONE FOREVER") : LOCTEXT("Release", "RELEASE"));
	static const FText Gaits[] = { LOCTEXT("GaitIdle", "STAND"), LOCTEXT("GaitWalk", "WALK"), LOCTEXT("GaitRun", "RUN") };
	DLStablePrivate::SetText(GaitText, Gaits[FMath::Clamp(GaitIndex, 0, 2)]);
}

void UDLRoyalStableWindow::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if (!bShown) return;
	if (ToastLeft > 0.f && (ToastLeft -= DeltaTime) <= 0.f) DLStablePrivate::SetShown(ToastText, false);
	if (ReleaseArmedLeft > 0.f && (ReleaseArmedLeft -= DeltaTime) <= 0.f) { ReleaseArmedId.Invalidate(); RefreshButtons(); }
	// The pawn changes on respawn / possession: rebind twice a second (cheap pointer compares).
	if ((RebindCheck -= DeltaTime) <= 0.f)
	{
		RebindCheck = 0.5f;
		if (DLStableUI::LocalMount(this) != BoundMount.Get() || DLStableUI::LocalInventory(this) != BoundInv.Get())
		{
			BindSources();
			Rebuild();
		}
		else if (const UDLMountComponent* M = BoundMount.Get())
		{
			const float Left = M->GetResummonCooldownLeft();
			if (Left > 0.f && IsSelectedEquipped() && StateText)
			{
				StateText->SetText(FText::Format(LOCTEXT("StCooldown", "{0}  ·  back in {1} s"), DLStableUI::StateText(M->GetMountState()), FText::AsNumber(FMath::CeilToInt(Left))));
			}
		}
	}
	// Idle turntable when nobody drags it.
	if (!bDraggingPreview)
	{
		if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(this)) P->SetPreviewYaw(P->GetPreviewYaw() + DeltaTime * 12.f);
	}
}

FReply UDLRoyalStableWindow::NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (PreviewImage && Mouse.GetEffectingButton() == EKeys::LeftMouseButton && PreviewImage->GetCachedGeometry().IsUnderLocation(Mouse.GetScreenSpacePosition()))
	{
		bDraggingPreview = true;
		DragLastX = Mouse.GetScreenSpacePosition().X;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(Geo, Mouse);
}

FReply UDLRoyalStableWindow::NativeOnMouseMove(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (bDraggingPreview)
	{
		const float X = Mouse.GetScreenSpacePosition().X;
		if (UDLMountPortraitSubsystem* P = UDLMountPortraitSubsystem::Get(this)) P->SetPreviewYaw(P->GetPreviewYaw() - (X - DragLastX) * 0.6f);
		DragLastX = X;
		return FReply::Handled();
	}
	return Super::NativeOnMouseMove(Geo, Mouse);
}

FReply UDLRoyalStableWindow::NativeOnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (bDraggingPreview)
	{
		bDraggingPreview = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(Geo, Mouse);
}

void UDLRoyalStableWindow::Toast(const FText& Text)
{
	if (!ToastText) return;
	ToastText->SetText(Text);
	ToastText->SetVisibility(ESlateVisibility::HitTestInvisible);
	ToastLeft = 3.f;
}

void UDLRoyalStableWindow::OnInvChanged() { if (bShown) Rebuild(); }
void UDLRoyalStableWindow::OnInvResult(EDLInvResult Result, const FText& Message) { if (bShown && !Message.IsEmpty()) Toast(Message); }
void UDLRoyalStableWindow::OnMountState(EDLMountState NewState, EDLMountState OldState) { if (bShown) RefreshButtons(); }
void UDLRoyalStableWindow::OnMountFailed(const FText& Reason) { if (bShown) Toast(Reason); }

void UDLRoyalStableWindow::OnClose()
{
	if (UDLStableSubsystem* S = DLStablePrivate::StableSub(this)) S->SetStableOpen(false);
}

void UDLRoyalStableWindow::OnEquip()
{
	FDLInventoryEntry E;
	UDLInventoryComponent* Inv = BoundInv.Get();
	if (!Inv || !GetSelected(E)) return;
	if (E.IsEquipped()) Inv->Server_Unequip(EDLEquipSlot::Mount);
	else Inv->Server_Equip(E.EntryId, false);
}

void UDLRoyalStableWindow::OnRide() { DLStablePrivate::RequestRide(BoundMount.Get()); }
void UDLRoyalStableWindow::OnPet() { DLStablePrivate::RequestPet(BoundMount.Get()); }

void UDLRoyalStableWindow::OnGait()
{
	GaitIndex = (GaitIndex + 1) % 3;
	RefreshDetail();
}

void UDLRoyalStableWindow::OnRename()
{
	FDLInventoryEntry E;
	UDLInventoryComponent* Inv = BoundInv.Get();
	if (!Inv || !RenameBox || !GetSelected(E)) return;
	const FString Clean = DLStableNames::CleanName(RenameBox->GetText().ToString());
	Inv->Server_RenameMount(E.EntryId, Clean);
	RenameBox->SetText(FText::GetEmpty());
	Toast(Clean.IsEmpty() ? LOCTEXT("NameCleared", "Name cleared.") : FText::Format(LOCTEXT("Named", "Now called {0}."), FText::FromString(Clean)));
}

void UDLRoyalStableWindow::OnRenameCommitted(const FText& Text, ETextCommit::Type Method)
{
	if (Method == ETextCommit::OnEnter) OnRename();
}

void UDLRoyalStableWindow::OnRelease()
{
	FDLInventoryEntry E;
	UDLInventoryComponent* Inv = BoundInv.Get();
	if (!Inv || !GetSelected(E)) return;
	if (ReleaseArmedId != E.EntryId || ReleaseArmedLeft <= 0.f)
	{
		ReleaseArmedId = E.EntryId;   // two clicks within 4 s: a mount is a 1-in-300 drop
		ReleaseArmedLeft = 4.f;
		RefreshButtons();
		return;
	}
	ReleaseArmedId.Invalidate();
	ReleaseArmedLeft = 0.f;
	Inv->Server_Destroy(E.EntryId, 1);
	Toast(LOCTEXT("Released", "It runs off into the wild."));
}

// ================================================================================================ pet frame

void UDLRoyalPetFrame::NativeConstruct()
{
	Super::NativeConstruct();
	if (RideButton) RideButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalPetFrame::OnRide);
	if (PetButton) PetButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalPetFrame::OnPet);
	if (StableButton) StableButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalPetFrame::OnStable);
	BindSources();
	Refresh();
}

void UDLRoyalPetFrame::NativeDestruct()
{
	if (UDLInventoryComponent* Old = BoundInv.Get()) Old->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalPetFrame::OnInvChanged);
	if (UDLMountComponent* Old = BoundMount.Get()) Old->OnMountStateChanged.RemoveDynamic(this, &UDLRoyalPetFrame::OnMountState);
	BoundInv = nullptr;
	BoundMount = nullptr;
	Super::NativeDestruct();
}

void UDLRoyalPetFrame::BindSources()
{
	UDLInventoryComponent* Inv = DLStableUI::LocalInventory(this);
	if (Inv != BoundInv.Get())
	{
		if (UDLInventoryComponent* Old = BoundInv.Get()) Old->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalPetFrame::OnInvChanged);
		BoundInv = Inv;
		if (Inv) Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLRoyalPetFrame::OnInvChanged);
	}
	UDLMountComponent* M = DLStableUI::LocalMount(this);
	if (M != BoundMount.Get())
	{
		if (UDLMountComponent* Old = BoundMount.Get()) Old->OnMountStateChanged.RemoveDynamic(this, &UDLRoyalPetFrame::OnMountState);
		BoundMount = M;
		if (M) M->OnMountStateChanged.AddUniqueDynamic(this, &UDLRoyalPetFrame::OnMountState);
	}
}

void UDLRoyalPetFrame::Refresh()
{
	FDLInventoryEntry Worn;
	const UDLInventoryComponent* Inv = BoundInv.Get();
	bHasMount = Inv && Inv->GetEquipped(EDLEquipSlot::Mount, Worn) && Worn.Kind == EDLEntryKind::Mount;
	const UDLMountComponent* M = BoundMount.Get();
	const EDLMountState State = (bHasMount && M) ? M->GetMountState() : EDLMountState::None;
	if (!bHasMount)
	{
		DLStablePrivate::SetText(NameText, LOCTEXT("NoCompanion", "No companion"));
		{
			// Current key of the rebindable "UI.Stable" row, else the settings fallback key (F9).
			const UDLStableSettings* SS = UDLStableSettings::Get();
			const ULocalPlayer* LP = GetOwningLocalPlayer();
			const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
			FText KeyText = Keys && !SS->StableMappingName.IsNone() ? Keys->GetPromptText(SS->StableMappingName, false) : FText::GetEmpty();
			if (KeyText.IsEmpty()) KeyText = SS->StableKey.GetDisplayName(false);
			DLStablePrivate::SetText(StateText, FText::Format(LOCTEXT("NoCompanionHint", "{0}: stable"), KeyText));
		}
		DLStablePrivate::SetText(TraitText, FText::GetEmpty());
		if (Portrait) Portrait->SetVisibility(ESlateVisibility::Hidden);
		if (RideButton) RideButton->SetIsEnabled(false);
		if (PetButton) PetButton->SetIsEnabled(false);
		ShownId.Invalidate();
		ShownState = EDLMountState::None;
		return;
	}
	if (NameText) { NameText->SetText(UDLMountLibrary::GetMountDisplayName(Worn.Mount)); NameText->SetColorAndOpacity(FSlateColor(DLRoyalUI::RarityColor(Worn.Mount.Rarity))); }
	if (RarityRim) RarityRim->SetColorAndOpacity(DLRoyalUI::RarityColor(Worn.Mount.Rarity));
	FText StateLine = DLStableUI::StateText(State);
	if (M && M->GetResummonCooldownLeft() > 0.f)
	{
		StateLine = FText::Format(LOCTEXT("PetCd", "{0} · {1} s"), StateLine, FText::AsNumber(FMath::CeilToInt(M->GetResummonCooldownLeft())));
	}
	DLStablePrivate::SetText(StateText, StateLine);
	TArray<FText> TraitNames;
	for (const FName& T : Worn.Mount.Traits)
	{
		const FDLPetTraitRow* Row = UDLMountLibrary::FindTrait(T);
		TraitNames.Add(Row ? Row->DisplayName : FText::FromName(T));
	}
	DLStablePrivate::SetText(TraitText, FText::Join(FText::FromString(TEXT(" · ")), TraitNames));
	if (ShownId != Worn.EntryId) DLStableUI::SetPortrait(Portrait, this, Worn.Mount);
	if (RideButton) RideButton->SetIsEnabled(M != nullptr);
	DLStablePrivate::SetText(RideText, DLStablePrivate::RideButtonText(State));
	if (PetButton) PetButton->SetIsEnabled(M != nullptr && State != EDLMountState::None);
	DLStablePrivate::SetText(PetText, DLStablePrivate::PetButtonText(State));
	ShownId = Worn.EntryId;
	ShownState = State;
}

void UDLRoyalPetFrame::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if ((Poll -= DeltaTime) > 0.f) return;
	Poll = 0.5f;   // cooldown seconds and pawn changes; everything else is event driven
	BindSources();
	Refresh();
}

void UDLRoyalPetFrame::OnRide() { DLStablePrivate::RequestRide(BoundMount.Get()); }
void UDLRoyalPetFrame::OnPet() { DLStablePrivate::RequestPet(BoundMount.Get()); }
void UDLRoyalPetFrame::OnStable() { if (UDLStableSubsystem* S = DLStablePrivate::StableSub(this)) S->ToggleStable(); }
void UDLRoyalPetFrame::OnInvChanged() { Refresh(); if (UDLStableSubsystem* S = DLStablePrivate::StableSub(this)) S->UpdatePetFrameVisibility(); }
void UDLRoyalPetFrame::OnMountState(EDLMountState NewState, EDLMountState OldState) { Refresh(); }

// Alt + drag moves the frame (Whitie: HUD parts are movable); the position is saved per player.
FReply UDLRoyalPetFrame::NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (Mouse.GetEffectingButton() == EKeys::LeftMouseButton && Mouse.IsAltDown())
	{
		bDragging = true;
		DragOffset = Geo.AbsoluteToLocal(Mouse.GetScreenSpacePosition());
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(Geo, Mouse);
}

FReply UDLRoyalPetFrame::NativeOnMouseMove(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (bDragging)
	{
		if (UDLStableSubsystem* S = DLStablePrivate::StableSub(this)) S->MovePetFrameTo(Mouse.GetScreenSpacePosition(), DragOffset);
		return FReply::Handled();
	}
	return Super::NativeOnMouseMove(Geo, Mouse);
}

FReply UDLRoyalPetFrame::NativeOnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (bDragging)
	{
		bDragging = false;
		if (UDLStableSubsystem* S = DLStablePrivate::StableSub(this)) S->SavePetFramePos();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(Geo, Mouse);
}

#undef LOCTEXT_NAMESPACE
