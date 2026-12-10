#include "Gear/DLGearOptions.h"
#include "Gear/DLGearInventoryBridge.h"
#include "Gear/DLGearVisualComponent.h"
#include "Inventory/DLInventoryComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

namespace DLGearOptionsPrivate
{
	UDLInventoryComponent* GearOptionsInventoryOf(const APlayerController* PC)
	{
		const APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
		return PS ? UDLInventoryComponent::FindFor(PS) : nullptr;
	}

	APlayerController* GearOptionsLocalPC(UWorld* World)
	{
		if (!World) { return nullptr; }
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get(); PC && PC->IsLocalController()) { return PC; }
		}
		return nullptr;
	}

	void GearOptionsShowHelmetCommand(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = GearOptionsLocalPC(World);
		if (!PC) { return; }
		const bool bShown = Args.Num() > 0 ? FCString::Atoi(*Args[0]) != 0 : !DLGearOptions::IsHelmetShown(PC);
		const bool bSent = DLGearOptions::SetHelmetShown(PC, bShown);
		UE_LOG(LogTemp, Display, TEXT("DL.ShowHelmet: helmet %s%s"), bShown ? TEXT("shown") : TEXT("hidden"), bSent ? TEXT("") : TEXT(" (no hero inventory yet, nothing sent)"));
	}

	FAutoConsoleCommandWithWorldAndArgs GearOptionsShowHelmetCmd(
		TEXT("DL.ShowHelmet"),
		TEXT("DL.ShowHelmet [0|1]: show or hide your hero's helmet (no argument toggles). Saved with the hero."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GearOptionsShowHelmetCommand));
}

bool DLGearOptions::IsHelmetShown(const APlayerController* PC)
{
	const UDLInventoryComponent* Inv = DLGearOptionsPrivate::GearOptionsInventoryOf(PC);
	return !Inv || !Inv->IsHelmetHidden();
}

bool DLGearOptions::SetHelmetShown(APlayerController* PC, bool bShown)
{
	UDLInventoryComponent* Inv = DLGearOptionsPrivate::GearOptionsInventoryOf(PC);
	if (!Inv) { return false; }
	if (Inv->IsHelmetHidden() == !bShown) { return true; }
	Inv->Server_SetHideFlags(!bShown, Inv->IsCoatHidden());
	return true;
}

UDLGearVisualComponent* DLGearOptions::AttachPreviewGear(AActor* PreviewActor, const APlayerController* PC)
{
	if (!PreviewActor) { return nullptr; }
	UDLGearVisualComponent* Gear = PreviewActor->FindComponentByClass<UDLGearVisualComponent>();
	if (!Gear)
	{
		USkeletalMeshComponent* Body = nullptr;
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(PreviewActor);
		for (USkeletalMeshComponent* M : Meshes)
		{
			if (M && M->GetFName() == TEXT("Body")) { Body = M; break; }
		}
		if (!Body && Meshes.Num() > 0) { Body = Meshes[0]; }
		if (!Body) { return nullptr; }
		Gear = NewObject<UDLGearVisualComponent>(PreviewActor, TEXT("DLPreviewGear"));
		Gear->SetPreviewMode(true);
		Gear->SetBodyMesh(Body);
		Gear->RegisterComponent();
	}
	if (const UDLInventoryComponent* Inv = DLGearOptionsPrivate::GearOptionsInventoryOf(PC))
	{
		DLGear::SyncFromInventory(Gear, Inv);
	}
	return Gear;
}
