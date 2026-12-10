#include "CoreSystems/DLServerWorldSaveSubsystem.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

UDLServerWorldSaveSubsystem* UDLServerWorldSaveSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLServerWorldSaveSubsystem>() : nullptr;
}

bool UDLServerWorldSaveSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer);
}

void UDLServerWorldSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

bool UDLServerWorldSaveSubsystem::IsServerWorld() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

void UDLServerWorldSaveSubsystem::LoadIfNeeded()
{
	if (bTriedLoad || !IsServerWorld()) return;
	bTriedLoad = true;
	const FString Slot = DLSave::WorldSlot(UDLCoreSystemsSettings::Get()->ServerWorldSaveSlot);
	if (UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		Loaded = Cast<UDLServerWorldSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
		UE_LOG(LogDLCore, Log, TEXT("Server world save '%s' loaded (%d story states)."), *Slot, Loaded ? Loaded->StoryStates.Num() : 0);
	}
}

const FDLEnvironmentSaveData* UDLServerWorldSaveSubsystem::GetLoadedEnvironment() const
{
	const_cast<UDLServerWorldSaveSubsystem*>(this)->LoadIfNeeded();
	return (Loaded && Loaded->bHasEnvironment) ? &Loaded->Environment : nullptr;
}

const TArray<FDLStoryStateRecord>* UDLServerWorldSaveSubsystem::GetLoadedStoryStates() const
{
	const_cast<UDLServerWorldSaveSubsystem*>(this)->LoadIfNeeded();
	return Loaded ? &Loaded->StoryStates : nullptr;
}

void UDLServerWorldSaveSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!IsServerWorld()) return;
	LoadIfNeeded();
	InWorld.GetTimerManager().SetTimer(AutoSaveTimer, this, &UDLServerWorldSaveSubsystem::OnAutoSave,
		UDLCoreSystemsSettings::Get()->AutoSaveIntervalSeconds, true);
}

void UDLServerWorldSaveSubsystem::OnAutoSave()
{
	SaveNow(true);
}

void UDLServerWorldSaveSubsystem::RequestSave()
{
	UWorld* World = GetWorld();
	if (!World || !IsServerWorld()) return;
	if (!World->GetTimerManager().IsTimerActive(PendingSaveTimer))
	{
		World->GetTimerManager().SetTimer(PendingSaveTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { SaveNow(true); }), 1.f, false);
	}
}

void UDLServerWorldSaveSubsystem::SaveNow(bool bAsync)
{
	UWorld* World = GetWorld();
	if (!World || !IsServerWorld()) return;

	UDLServerWorldSave* Save = NewObject<UDLServerWorldSave>(this);
	bool bAnything = false;
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World))
	{
		Env->ExportSave(Save->Environment);
		Save->bHasEnvironment = true;
		bAnything = true;
	}
	if (const UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(World))
	{
		Story->ExportSave(Save->StoryStates);
		bAnything = true;
	}
	else if (Loaded)
	{
		Save->StoryStates = Loaded->StoryStates; // never lose story history because a component was missing
	}
	if (!bAnything) return;

	Loaded = Save; // the latest snapshot becomes the in-memory copy
	const FString Slot = DLSave::WorldSlot(UDLCoreSystemsSettings::Get()->ServerWorldSaveSlot);
	if (bAsync && !bSaving)
	{
		bSaving = true;
		TWeakObjectPtr<UDLServerWorldSaveSubsystem> WeakThis(this);
		UGameplayStatics::AsyncSaveGameToSlot(Save, Slot, 0, FAsyncSaveGameToSlotDelegate::CreateLambda(
			[WeakThis](const FString&, int32, bool bOk)
			{
				if (UDLServerWorldSaveSubsystem* Self = WeakThis.Get()) Self->bSaving = false;
				if (!bOk) UE_LOG(LogDLCore, Error, TEXT("Server world save failed."));
			}));
	}
	else
	{
		if (!UGameplayStatics::SaveGameToSlot(Save, Slot, 0))
		{
			UE_LOG(LogDLCore, Error, TEXT("Server world save failed (sync)."));
		}
	}
}

void UDLServerWorldSaveSubsystem::Deinitialize()
{
	// Shutdown / map change: final synchronous save while the GameState still exists if possible.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoSaveTimer);
		World->GetTimerManager().ClearTimer(PendingSaveTimer);
	}
	Loaded = nullptr;
	Super::Deinitialize();
}
