// DeathlessLands - map_journal pack. See header.
#include "Map/DLWorldMap.h"
#include "Map/DLMapData.h"
#include "Map/SDLMapView.h"

#include "Input/DLKeybindSubsystem.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "UI/DLRoyalSlateStyle.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestSystemTypes.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLWorldMap"

namespace DLWorldMapPrivate
{
	TAutoConsoleVariable<int32> CVarDLMap(TEXT("dl.Map"), 1, TEXT("World map key (map_journal pack). 0 = the key does nothing."), ECVF_Default);

	static UTextBlock* MakeText(UWidgetTree* Tree, const FText& T, const FSlateFontInfo& F, const FLinearColor& C, bool bWrap = false)
	{
		UTextBlock* Tb = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Tb->SetText(T);
		Tb->SetFont(F);
		Tb->SetColorAndOpacity(FSlateColor(C));
		Tb->SetAutoWrapText(bWrap);
		return Tb;
	}

	static FAutoConsoleCommandWithWorld CmdOpen(TEXT("DL.Map.Open"), TEXT("Toggles the world map (map_journal pack)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const ULocalPlayer* LP = World ? World->GetFirstLocalPlayerFromController() : nullptr;
			if (UDLWorldMapSubsystem* S = LP ? LP->GetSubsystem<UDLWorldMapSubsystem>() : nullptr) S->ToggleWorldMap();
		}));
}
using namespace DLWorldMapPrivate;

// ================================================================================================ view widget

TSharedRef<SWidget> UDLMapViewWidget::RebuildWidget()
{
	// playtest_8dec_b (Whitie 8 Dec): panned or zoomed tiles drew over the whole screen. SDLMapView clips itself in
	// Construct, but UWidget::SynchronizeProperties then copies this UWidget's Clipping (Inherit) over it, so the map is
	// clipped on the UWidget side too: the map only ever draws inside its own box in the window.
	SetClipping(EWidgetClipping::ClipToBounds);
	View = SNew(SDLMapView)
		.LocalPlayer(GetOwningLocalPlayer())
		.OnWaystone(FDLOnMapWaystone::CreateWeakLambda(this, [this](FName Id, bool bDouble) { OnWaystone.ExecuteIfBound(Id, bDouble); }));
	View->SetClipping(EWidgetClipping::ClipToBounds);
	return View.ToSharedRef();
}

void UDLMapViewWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	if (View.IsValid()) View->ReleaseTiles();
	View.Reset();
}

// ================================================================================================ window

void UDLWorldMapWindow::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!Body) BuildOwnFrame();
	BuildContent();
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnCloseClicked);
	if (TitleText) TitleText->SetText(LOCTEXT("Title", "WORLD MAP"));
}

void UDLWorldMapWindow::NativeDestruct()
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(SideTimer);
	Super::NativeDestruct();
}

UButton* UDLWorldMapWindow::MakeButton(const FText& Label, int32 FontSize)
{
	UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	B->SetStyle(DLRoyalSlate::SmallButton());
	UTextBlock* T = MakeText(WidgetTree, Label, DLRoyalSlate::BodyFont(FontSize, true), DLRoyalSlate::Gold());
	T->SetJustification(ETextJustify::Center);
	B->AddChild(T);
	return B;
}

void UDLWorldMapWindow::BuildOwnFrame()
{
	// Bare C++ window (no WBP_WorldMap with this parent yet): a plum panel with a title row, 50 px from the screen edges.
	UBorder* Outer = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DLMap_Outer"));
	Outer->SetBrushColor(FLinearColor(0, 0, 0, 0));
	Outer->SetPadding(FMargin(50.f));
	Outer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DLMap_Panel"));
	Panel->SetBrush(*DLRoyalSlate::Panel());
	Panel->SetPadding(FMargin(28.f, 20.f));
	Outer->SetContent(Panel);
	if (UBorderSlot* S = Cast<UBorderSlot>(Panel->Slot)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }

	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLMap_V"));
	Panel->SetContent(V);
	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	TitleText = MakeText(WidgetTree, LOCTEXT("Title", "WORLD MAP"), DLRoyalSlate::TitleFont(18, 200), DLRoyalSlate::Gold());
	if (UHorizontalBoxSlot* S = Head->AddChildToHorizontalBox(TitleText)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetVerticalAlignment(VAlign_Center); }
	CloseButton = MakeButton(FText::FromString(TEXT("x")), 13);
	Head->AddChildToHorizontalBox(CloseButton);
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Head)) S->SetPadding(FMargin(0, 0, 0, 10));
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Body"));
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Body)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	WidgetTree->RootWidget = Outer;
}

void UDLWorldMapWindow::BuildContent()
{
	if (bBuilt || !Body) return;
	bBuilt = true;
	Body->ClearChildren();
	if (UVerticalBoxSlot* BS = Cast<UVerticalBoxSlot>(Body->Slot)) { BS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); BS->SetVerticalAlignment(VAlign_Fill); }

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DLMap_Row"));
	if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(Row)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	MapView = WidgetTree->ConstructWidget<UDLMapViewWidget>(UDLMapViewWidget::StaticClass(), TEXT("DLMap_View"));
	MapView->OnWaystone.BindUObject(this, &UDLWorldMapWindow::HandleWaystone);
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(MapView)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(0, 0, 14, 0)); }

	// Side panel
	USizeBox* SideBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	SideBox->SetWidthOverride(280.f);
	Row->AddChildToHorizontalBox(SideBox);
	UVerticalBox* Side = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	SideBox->AddChild(Side);

	ZoneText = MakeText(WidgetTree, FText::GetEmpty(), DLRoyalSlate::TitleFont(15, 80), DLRoyalSlate::GoldBright(), true);
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(ZoneText)) S->SetPadding(FMargin(0, 0, 0, 4));
	ExploredText = MakeText(WidgetTree, FText::GetEmpty(), DLRoyalSlate::BodyFont(13, false), DLRoyalSlate::Parchment(), true);
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(ExploredText)) S->SetPadding(FMargin(0, 0, 0, 12));

	UTextBlock* WsHead = MakeText(WidgetTree, LOCTEXT("Waystones", "WAYSTONES"), DLRoyalSlate::TitleFont(13, 160), DLRoyalSlate::Gold());
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(WsHead)) S->SetPadding(FMargin(0, 0, 0, 6));
	WaystoneList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("DLMap_Waystones"));
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(WaystoneList)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	ReturnButton = MakeButton(LOCTEXT("PickTown", "Pick an attuned Waystone"), 13);
	ReturnText = Cast<UTextBlock>(ReturnButton->GetChildAt(0));
	ReturnButton->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnReturnClicked);
	ReturnButton->SetIsEnabled(false);
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(ReturnButton)) S->SetPadding(FMargin(0, 10, 0, 10));

	UHorizontalBox* Zoom = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UButton* ZOut = MakeButton(FText::FromString(TEXT("-")), 15);
	UButton* ZIn = MakeButton(FText::FromString(TEXT("+")), 15);
	UButton* Me = MakeButton(LOCTEXT("Me", "Me"), 13);
	UButton* World = MakeButton(LOCTEXT("World", "World"), 13);
	ZOut->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnZoomOut);
	ZIn->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnZoomIn);
	Me->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnCentre);
	World->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnWorld);
	for (UButton* B : { ZOut, ZIn, Me, World })
	{
		if (UHorizontalBoxSlot* S = Zoom->AddChildToHorizontalBox(B)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(2, 0)); }
	}
	if (UVerticalBoxSlot* S = Side->AddChildToVerticalBox(Zoom)) S->SetPadding(FMargin(0, 0, 0, 8));

	UTextBlock* Help = MakeText(WidgetTree,
		LOCTEXT("Help", "Wheel: zoom   Drag: move   Right click: you\nDouble click a gold Waystone: Return Spell"),
		DLRoyalSlate::BodyFont(11, false), DLRoyalSlate::Dim() * FLinearColor(1.6f, 1.6f, 1.6f, 1.f), true);
	Side->AddChildToVerticalBox(Help);
}

void UDLWorldMapWindow::OnShown(bool bShown)
{
	UWorld* W = GetWorld();
	if (!W) return;
	if (bShown)
	{
		if (MapView && MapView->GetView().IsValid())
		{
			MapView->GetView()->CenterOnHero(UDLMapSettings::Get()->OpenViewMeters);
		}
		Selected = NAME_None;
		RefreshSide();
		W->GetTimerManager().SetTimer(SideTimer, FTimerDelegate::CreateUObject(this, &UDLWorldMapWindow::RefreshSide), 0.5f, true);
	}
	else
	{
		W->GetTimerManager().ClearTimer(SideTimer);
		if (MapView && MapView->GetView().IsValid()) MapView->GetView()->ReleaseTiles();
	}
}

void UDLWorldMapWindow::RefreshSide()
{
	UDLMapDataSubsystem* D = UDLMapDataSubsystem::Get(this);
	const UDLExplorationComponent* Ex = UDLExplorationComponent::GetLocal(this);
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const APawn* Pawn = GetOwningPlayerPawn();
	if (ZoneText && D && Pawn) ZoneText->SetText(D->GetZoneNameAt(Pawn->GetActorLocation()));
	if (ExploredText && D)
	{
		ExploredText->SetText(FText::Format(LOCTEXT("Explored", "World explored: {0}"), FText::AsPercent(D->GetWorldUncovered())));
	}
	if (!WaystoneList || !DB) return;

	// Rebuild the list (16 rows at most, twice a second while the map is open)
	WaystoneList->ClearChildren();
	RowWaystone.Reset();
	TArray<FName> Ids = DB->GetAllWaystoneIds();
	Ids.Sort([DB, Ex](const FName& A, const FName& B)
	{
		const bool AA = Ex && Ex->IsWaystoneAttuned(A), BA = Ex && Ex->IsWaystoneAttuned(B);
		if (AA != BA) return AA;
		const FDLWaystoneRow* RA = DB->FindWaystone(A);
		const FDLWaystoneRow* RB = DB->FindWaystone(B);
		return (RA ? RA->TownName.ToString() : A.ToString()) < (RB ? RB->TownName.ToString() : B.ToString());
	});
	for (const FName& Id : Ids)
	{
		const FDLWaystoneRow* Row = DB->FindWaystone(Id);
		if (!Row) continue;
		const bool bAttuned = Ex && Ex->IsWaystoneAttuned(Id);
		const bool bKnown = bAttuned || (D && D->IsRevealedAt(Row->GetLocation()));
		const FText Name = bKnown ? Row->TownName : LOCTEXT("Unknown", "Undiscovered town");
		UButton* B = MakeButton(Name, 13);
		if (UTextBlock* T = Cast<UTextBlock>(B->GetChildAt(0)))
		{
			T->SetJustification(ETextJustify::Left);
			T->SetColorAndOpacity(FSlateColor(Id == Selected ? DLRoyalSlate::GoldBright() : (bAttuned ? DLRoyalSlate::Gold() : DLRoyalSlate::Dim() * FLinearColor(1.5f, 1.5f, 1.5f, 1.f))));
		}
		B->SetIsEnabled(bKnown);
		B->OnClicked.AddUniqueDynamic(this, &UDLWorldMapWindow::OnWaystoneRowClicked);
		RowWaystone.Add(B, Id);
		WaystoneList->AddChild(B);
	}

	const bool bCanReturn = !Selected.IsNone() && Ex && Ex->IsWaystoneAttuned(Selected);
	if (ReturnButton) ReturnButton->SetIsEnabled(bCanReturn);
	if (ReturnText)
	{
		const FDLWaystoneRow* Row = Selected.IsNone() ? nullptr : DB->FindWaystone(Selected);
		ReturnText->SetText(bCanReturn && Row
			? FText::Format(LOCTEXT("ReturnTo", "Return Spell: {0}"), Row->TownName)
			: (Row ? LOCTEXT("NotAttuned", "Not attuned yet: visit the town") : LOCTEXT("PickTown", "Pick an attuned Waystone")));
	}
}

void UDLWorldMapWindow::OnWaystoneRowClicked()
{
	// UButton's OnClicked carries no sender: find the hovered row
	for (const TPair<TObjectPtr<UButton>, FName>& P : RowWaystone)
	{
		if (P.Key && P.Key->IsHovered())
		{
			Selected = P.Value;
			if (MapView && MapView->GetView().IsValid())
			{
				const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
				if (const FDLWaystoneRow* Row = DB ? DB->FindWaystone(Selected) : nullptr)
				{
					MapView->GetView()->FocusOn(Row->GetLocation(), 1500.f);
				}
				MapView->GetView()->SetSelectedWaystone(Selected);
			}
			break;
		}
	}
	RefreshSide();
}

void UDLWorldMapWindow::HandleWaystone(FName Id, bool bDoubleClick)
{
	Selected = Id;
	if (bDoubleClick) RequestReturn(Id);
	else RefreshSide();
}

void UDLWorldMapWindow::RequestReturn(FName WaystoneId)
{
	UDLExplorationComponent* Ex = UDLExplorationComponent::GetLocal(this);
	if (!Ex || !Ex->IsWaystoneAttuned(WaystoneId)) { RefreshSide(); return; }
	Ex->RequestReturn(WaystoneId);   // GA_ReturnSpell on the server: cast time, cooldown and cancel rules live there
	const ULocalPlayer* LP = GetOwningLocalPlayer();
	if (UDLWorldMapSubsystem* S = LP ? LP->GetSubsystem<UDLWorldMapSubsystem>() : nullptr) S->SetWorldMapOpen(false);
}

void UDLWorldMapWindow::OnReturnClicked() { if (!Selected.IsNone()) RequestReturn(Selected); }
void UDLWorldMapWindow::OnZoomIn() { if (MapView && MapView->GetView().IsValid()) MapView->GetView()->ZoomBy(1.6f); }
void UDLWorldMapWindow::OnZoomOut() { if (MapView && MapView->GetView().IsValid()) MapView->GetView()->ZoomBy(1.f / 1.6f); }
void UDLWorldMapWindow::OnCentre() { if (MapView && MapView->GetView().IsValid()) MapView->GetView()->CenterOnHero(); }
void UDLWorldMapWindow::OnWorld() { if (MapView && MapView->GetView().IsValid()) MapView->GetView()->ShowWholeWorld(); }

void UDLWorldMapWindow::OnCloseClicked()
{
	const ULocalPlayer* LP = GetOwningLocalPlayer();
	if (UDLWorldMapSubsystem* S = LP ? LP->GetSubsystem<UDLWorldMapSubsystem>() : nullptr) S->SetWorldMapOpen(false);
}

// ================================================================================================ subsystem

void UDLWorldMapSubsystem::Deinitialize()
{
	if (Window) Window->RemoveFromParent();
	Window = nullptr;
	Super::Deinitialize();
}

TStatId UDLWorldMapSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLWorldMapSubsystem, STATGROUP_Tickables); }

UWorld* UDLWorldMapSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLWorldMapSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr;
}

APlayerController* UDLWorldMapSubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

UUserWidget* UDLWorldMapSubsystem::EnsureWindow()
{
	APlayerController* PC = GetPC();
	if (!PC) return nullptr;
	if (BoundPC.Get() != PC)
	{
		if (Window) Window->RemoveFromParent();   // travel: the old widget belongs to the old world
		Window = nullptr;
		BoundPC = PC;
	}
	if (Window) return Window;

	const UDLMapSettings* S = UDLMapSettings::Get();
	UClass* Loaded = S->WorldMapClass.IsNull() ? nullptr : S->WorldMapClass.LoadSynchronous();
	// The Royal shell only counts once its parent is UDLWorldMapWindow; until then the bare C++ window builds its own frame.
	const TSoftClassPtr<UUserWidget> Use = (Loaded && Loaded->IsChildOf(UDLWorldMapWindow::StaticClass()))
		? S->WorldMapClass : TSoftClassPtr<UUserWidget>(UDLWorldMapWindow::StaticClass());

	const ULocalPlayer* LP = GetLocalPlayer();
	if (UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr)
	{
		Window = RW->MakeWindow(Use, S->ZOrder);
	}
	if (!Window)
	{
		Window = CreateWidget<UUserWidget>(PC, Use.LoadSynchronous());
		if (Window) { Window->AddToPlayerScreen(S->ZOrder); Window->SetVisibility(ESlateVisibility::Collapsed); }
	}
	return Window;
}

bool UDLWorldMapSubsystem::IsWorldMapOpen() const
{
	return Window && Window->IsInViewport() && Window->GetVisibility() != ESlateVisibility::Collapsed && Window->GetVisibility() != ESlateVisibility::Hidden;
}

void UDLWorldMapSubsystem::SetWorldMapOpen(bool bOpen)
{
	UUserWidget* W = bOpen ? EnsureWindow() : Window.Get();
	if (!W || IsWorldMapOpen() == bOpen) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	if (RW && RW->IsRoyalUIActive())
	{
		RW->ShowWindow(W, bOpen);   // stack: Escape, cursor, open/close sounds
	}
	else if (APlayerController* PC = GetPC())
	{
		W->SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		PC->SetShowMouseCursor(bOpen);
		if (bOpen) { FInputModeGameAndUI M; M.SetHideCursorDuringCapture(false); PC->SetInputMode(M); }
		else PC->SetInputMode(FInputModeGameOnly());
	}
	if (UDLWorldMapWindow* MW = Cast<UDLWorldMapWindow>(W)) MW->OnShown(bOpen);
	bWasOpen = bOpen;
}

void UDLWorldMapSubsystem::ToggleWorldMap()
{
	SetWorldMapOpen(!IsWorldMapOpen());
}

void UDLWorldMapSubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController() || !PC->GetPawn()) return;
	// Escape (Royal CloseTop) hides the window without telling us: let the window stop its timers then.
	const bool bOpen = IsWorldMapOpen();
	if (bWasOpen && !bOpen)
	{
		if (UDLWorldMapWindow* MW = Cast<UDLWorldMapWindow>(Window)) MW->OnShown(false);
	}
	bWasOpen = bOpen;

	if (CVarDLMap.GetValueOnGameThread() == 0 || PC->IsPaused()) return;
	const UDLMapSettings* S = UDLMapSettings::Get();
	FKey Key, PadKey;
	const ULocalPlayer* LP = GetLocalPlayer();
	if (const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
	{
		if (!S->WorldMapMappingName.IsNone())
		{
			Key = Keys->GetKeyForDevice(S->WorldMapMappingName, false);	// "World map" row (UI.Map)
			PadKey = Keys->GetKeyForDevice(S->WorldMapMappingName, true);	// its controller row (UI.Map.Pad)
		}
	}
	if (!Key.IsValid()) Key = S->WorldMapKey;
	if (!PadKey.IsValid()) PadKey = S->WorldMapGamepadKey;
	const bool bPressed = (Key.IsValid() && PC->WasInputKeyJustPressed(Key))
		|| (PadKey.IsValid() && PadKey != Key && PC->WasInputKeyJustPressed(PadKey));
	if (bPressed) ToggleWorldMap();
}

#undef LOCTEXT_NAMESPACE
