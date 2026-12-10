#include "Voiceover/DLVoiceoverSubsystem.h"
#include "Voiceover/DLVoiceJawComponent.h"
#include "Voiceover/DLSubtitleWidget.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioTypes.h"
#include "Quests/DLQuestDatabase.h"
#include "Localization/DLLoc.h"   // localization_sk

#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLVoiceover, Log, All);

namespace DLVoiceoverPrivate
{
	static TAutoConsoleVariable<int32> CVarVOEnabled(TEXT("dl.VO.Enabled"), 1, TEXT("NPC voice lines on/off (text always shows)."));
	static TAutoConsoleVariable<int32> CVarVOSubtitles(TEXT("dl.VO.Subtitles"), 1, TEXT("Bottom-screen subtitles for NPC barks."));
	static TAutoConsoleVariable<int32> CVarVOAutoAdvance(TEXT("dl.VO.AutoAdvance"), 1, TEXT("Dialogue window moves to the next line when the voice ends."));

	static FString NormaliseVOText(const FString& In)
	{
		// Same text as generate_vo.py writes into Subtitle: trimmed, single spaces.
		FString S = In.TrimStartAndEnd();
		S.ReplaceInline(TEXT("\r"), TEXT(" "));
		S.ReplaceInline(TEXT("\n"), TEXT(" "));
		while (S.ReplaceInline(TEXT("  "), TEXT(" ")) > 0) {}
		return S;
	}

	static FAutoConsoleCommandWithWorldAndArgs CmdPlay(TEXT("DL.VO.Play"), TEXT("DL.VO.Play <LineId>: play a voice line 2D."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(World); VO && Args.Num() > 0)
			{
				const float Len = VO->PlayDialogueLineById(FName(*Args[0]), nullptr);
				UE_LOG(LogDLVoiceover, Display, TEXT("DL.VO.Play %s -> %.2f s"), *Args[0], Len);
			}
		}));
	static FAutoConsoleCommandWithWorld CmdStop(TEXT("DL.VO.Stop"), TEXT("Stop the dialogue voice line."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { if (UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(World)) VO->StopDialogueLine(); }));
	static FAutoConsoleCommandWithWorld CmdStats(TEXT("DL.VO.Stats"), TEXT("Voice line table stats."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const UDLVoiceoverSubsystem* VO = UDLVoiceoverSubsystem::Get(World);
			UE_LOG(LogDLVoiceover, Display, TEXT("DL.VO: %d lines loaded, enabled %d"), VO ? VO->NumLines() : -1, UDLVoiceoverSubsystem::IsVoiceEnabled() ? 1 : 0);
		}));
}

UDLVoiceoverSettings::UDLVoiceoverSettings()
{
	VoiceLinesTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Audio/VO/DT_VoiceLines.DT_VoiceLines")));
	JawMorphTargets = { TEXT("CTRL_expressions_jawOpen"), TEXT("jawOpen"), TEXT("JawOpen"), TEXT("Jaw_Open"), TEXT("MouthOpen"), TEXT("mouthOpen") };
}

UDLVoiceoverSubsystem* UDLVoiceoverSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLVoiceoverSubsystem>() : nullptr;
}

bool UDLVoiceoverSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLVoiceoverSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadTable();
}

void UDLVoiceoverSubsystem::Deinitialize()
{
	StopDialogueLine();
	if (Subtitles) { Subtitles->RemoveFromParent(); Subtitles = nullptr; }
	Lines.Reset();
	ByKey.Reset();
	Table = nullptr;
	Super::Deinitialize();
}

bool UDLVoiceoverSubsystem::IsVoiceEnabled() { return DLVoiceoverPrivate::CVarVOEnabled.GetValueOnGameThread() != 0; }
bool UDLVoiceoverSubsystem::AreSubtitlesEnabled() { return DLVoiceoverPrivate::CVarVOSubtitles.GetValueOnGameThread() != 0; }
bool UDLVoiceoverSubsystem::IsAutoAdvanceEnabled() { return DLVoiceoverPrivate::CVarVOAutoAdvance.GetValueOnGameThread() != 0; }

FString UDLVoiceoverSubsystem::MakeKey(FName SpeakerId, const FString& Text)
{
	return SpeakerId.ToString() + TEXT("|") + DLVoiceoverPrivate::NormaliseVOText(Text);
}

void UDLVoiceoverSubsystem::LoadTable()
{
	const UDLVoiceoverSettings* S = UDLVoiceoverSettings::Get();
	Table = S->VoiceLinesTable.IsNull() ? nullptr : S->VoiceLinesTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FDLVoiceLineRow::StaticStruct())
	{
		UE_LOG(LogDLVoiceover, Log, TEXT("No DT_VoiceLines (%s): NPC lines stay text only."), *S->VoiceLinesTable.ToString());
		Table = nullptr;
		return;
	}
	Table->ForeachRow<FDLVoiceLineRow>(TEXT("DLVoiceover"), [this](const FName& Key, const FDLVoiceLineRow& Row)
	{
		Lines.Add(Key, &Row);
		ByKey.Add(MakeKey(Row.Speaker, Row.Subtitle), Key);
	});
	UE_LOG(LogDLVoiceover, Log, TEXT("DT_VoiceLines: %d voice lines."), Lines.Num());
}

FName UDLVoiceoverSubsystem::FindLineId(FName SpeakerId, const FText& Text) const
{
	if (SpeakerId.IsNone() || Text.IsEmpty()) return NAME_None;
	const FName* Id = ByKey.Find(MakeKey(SpeakerId, Text.ToString()));
	if (!Id)
	{
		// localization_sk: the line is shown translated; the voice files are keyed by the English text.
		if (const FString* Source = FTextInspector::GetSourceString(Text)) { Id = ByKey.Find(MakeKey(SpeakerId, *Source)); }
		if (!Id) { Id = ByKey.Find(MakeKey(SpeakerId, DLLoc::English(Text.ToString()))); }
	}
	return Id ? *Id : NAME_None;
}

const FDLVoiceLineRow* UDLVoiceoverSubsystem::FindLine(FName LineId) const
{
	const FDLVoiceLineRow* const* R = Lines.Find(LineId);
	return R ? *R : nullptr;
}

UAudioComponent* UDLVoiceoverSubsystem::Spawn(const FDLVoiceLineRow& Row, AActor* Speaker, bool b3D, float Volume)
{
	USoundBase* Sound = Row.Sound.LoadSynchronous();   // one short mono wave, ~50-300 KB
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!Sound || !World) return nullptr;

	UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(World);
	UAudioComponent* AC = nullptr;
	if (b3D && Speaker)
	{
		USceneComponent* AttachTo = Speaker->GetRootComponent();
		FName Socket = NAME_None;
		if (USkeletalMeshComponent* Mesh = Speaker->FindComponentByClass<USkeletalMeshComponent>())
		{
			AttachTo = Mesh;
			if (Mesh->DoesSocketExist(UDLVoiceoverSettings::Get()->HeadSocket)) Socket = UDLVoiceoverSettings::Get()->HeadSocket;
		}
		USoundAttenuation* Att = Audio ? Audio->GetAttenuation(UDLVoiceoverSettings::Get()->BarkAttenuation) : nullptr;
		AC = UGameplayStatics::SpawnSoundAttached(Sound, AttachTo, Socket, FVector(0, 0, Socket.IsNone() ? 160.f : 0.f),
			EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ true, Volume, 1.f, 0.f, Att, nullptr, /*bAutoDestroy*/ true);
	}
	else
	{
		AC = UGameplayStatics::CreateSound2D(World, Sound, Volume, 1.f, 0.f, nullptr, /*bPersistAcrossLevelTransition*/ false, /*bAutoDestroy*/ true);
		if (AC) AC->Play();
	}
	if (AC && Audio) AC->SoundClassOverride = Audio->GetBusClass(EDLAudioBus::Voice);   // Voice volume slider
	return AC;
}

void UDLVoiceoverSubsystem::AttachJaw(AActor* Speaker, UAudioComponent* AC)
{
	if (!Speaker || !AC) return;
	if (UDLVoiceJawComponent* Jaw = UDLVoiceJawComponent::FindOrAdd(Speaker)) Jaw->Follow(AC);
}

float UDLVoiceoverSubsystem::PlayDialogueLine(FName SpeakerId, const FText& Text, AActor* Speaker)
{
	return PlayDialogueLineById(FindLineId(SpeakerId, Text), Speaker);
}

float UDLVoiceoverSubsystem::PlayDialogueLineById(FName LineId, AActor* Speaker)
{
	StopDialogueLine();
	const FDLVoiceLineRow* Row = LineId.IsNone() ? nullptr : FindLine(LineId);
	if (!Row || !IsVoiceEnabled()) return 0.f;
	DialogueAudio = Spawn(*Row, Speaker, /*b3D*/ false, UDLVoiceoverSettings::Get()->DialogueVolume);
	if (!DialogueAudio) return 0.f;
	AttachJaw(Speaker, DialogueAudio);
	const float Len = Row->Duration > 0.f ? Row->Duration : (DialogueAudio->Sound ? DialogueAudio->Sound->GetDuration() : 0.f);
	if (const UWorld* World = GetGameInstance()->GetWorld()) DialogueEndsAt = World->GetTimeSeconds() + Len;
	OnVoiceLineStarted.Broadcast(LineId, Speaker);
	return Len;
}

void UDLVoiceoverSubsystem::StopDialogueLine()
{
	if (DialogueAudio && IsValid(DialogueAudio)) DialogueAudio->Stop();
	DialogueAudio = nullptr;
	DialogueEndsAt = 0.0;
}

bool UDLVoiceoverSubsystem::IsDialogueLinePlaying() const
{
	return DialogueAudio && IsValid(DialogueAudio) && DialogueAudio->IsPlaying();
}

void UDLVoiceoverSubsystem::PlayBark(FName SpeakerId, const FText& Text, AActor* Speaker)
{
	if (Text.IsEmpty()) return;
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World) return;

	if (IsVoiceEnabled())
	{
		if (const FDLVoiceLineRow* Row = FindLine(FindLineId(SpeakerId, Text)))
		{
			UAudioComponent* AC = Spawn(*Row, Speaker, /*b3D*/ true, UDLVoiceoverSettings::Get()->BarkVolume);
			AttachJaw(Speaker, AC);
		}
	}
	if (AreSubtitlesEnabled() && Speaker)
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		const APawn* Hero = PC ? PC->GetPawn() : nullptr;
		const float Range = UDLVoiceoverSettings::Get()->BarkSubtitleRange_m * 100.f;
		if (Hero && FVector::DistSquared(Hero->GetActorLocation(), Speaker->GetActorLocation()) <= Range * Range)
		{
			const UDLQuestDatabase* DB = UDLQuestDatabase::Get(World);
			const FText Name = DB ? DB->GetNPCName(SpeakerId) : FText::FromName(SpeakerId);
			ShowSubtitle(Name, Text, UDLVoiceoverSettings::Get()->BarkSubtitleSeconds);
		}
	}
}

void UDLVoiceoverSubsystem::ShowSubtitle(const FText& SpeakerName, const FText& Text, float Seconds)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController() || !PC->GetLocalPlayer()) return;
	if (!Subtitles || Subtitles->GetOwningPlayer() != PC)
	{
		if (Subtitles) Subtitles->RemoveFromParent();
		Subtitles = CreateWidget<UDLSubtitleWidget>(PC, UDLSubtitleWidget::StaticClass());
		if (!Subtitles) return;
		Subtitles->AddToViewport(12);
	}
	Subtitles->ShowLine(SpeakerName, Text, Seconds);
}
