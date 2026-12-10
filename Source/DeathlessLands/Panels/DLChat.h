// DeathlessLands - ui_panels pack (7 Dec 2026): the chat. Before this pack the game had chat commands (/duel, /hud,
// /invite ...) but no chat box and no way to send a message to another player.
//
// UDLChatComponent (on every player controller, added by DLHosts::AddPlayerControllerComponents):
//   client: SubmitLine parses what the player typed, runs commands locally, sends messages with Server_Say.
//   server: rate limit + length cap, picks the receivers, Client_Receive on each of them, LogDLChat line.
// UDLChatBoxWidget: the rounded Royal chat box at the HUD layout's "Chat" spot (bottom left by default; it moves with
// the HUD edit mode). Enter (UI.Chat) types a message, / (UI.ChatCommand) types a command.
//
// What you can type:
//   text                     everyone on the server
//   /s /say /all text        everyone
//   /p /party text           your party
//   /a /alliance text        your alliance
//   /w /whisper /t /tell Name text   one hero (quotes for names with spaces: /w "Ash Vale" hi)
//   /r /reply text           answer the last whisper
//   /help                    the list
//   anything else with "/"   the existing commands (/duel, /yield, /hud, /invite, /accept, /leave, /kick ...)
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ActorComponent.h"
#include "DLChat.generated.h"

class APlayerController;
class APlayerState;
class UBorder;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UDLRoyalTextInput;

DECLARE_LOG_CATEGORY_EXTERN(LogDLChat, Log, All);

UENUM()
enum class EDLChatChannel : uint8
{
	All,
	Party,
	Alliance,
	Whisper,
	System
};

/** One line in the local history. To is set only on the sender's own whisper echo ("To Name: ..."). */
struct FDLChatLine
{
	FString From;
	FString To;
	EDLChatChannel Channel = EDLChatChannel::All;
	FString Text;
};

/** Result of parsing one typed line (pure; covered by DeathlessLands.UI.ChatParse). */
struct DEATHLESSLANDS_API FDLChatParsed
{
	enum class EKind : uint8 { Empty, Say, Reply, Help, Command, Usage };
	EKind Kind = EKind::Empty;
	EDLChatChannel Channel = EDLChatChannel::All;
	FString Target;   // whisper target
	FString Text;     // message, or the whole line for Command, or the usage hint for Usage

	static FDLChatParsed Parse(const FString& Line);
};

UCLASS(ClassGroup = (DL), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLChatComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLChatComponent();

	/** Client: what the player typed (Enter in the chat box, or DL.Say in the console). */
	void SubmitLine(const FString& Line);
	/** Local only: a gold line in the chat box (screenshots, errors, command answers). */
	void AddSystemLine(const FString& Text);

	const TArray<FDLChatLine>& GetLines() const { return Lines; }
	/** Changes whenever a line is added. */
	int32 GetSerial() const { return Serial; }

	UFUNCTION(Server, Reliable) void Server_Say(EDLChatChannel Channel, const FString& Target, const FString& Text);
	UFUNCTION(Client, Reliable) void Client_Receive(const FString& From, const FString& To, EDLChatChannel Channel, const FString& Text);

	/** Hero name (pawn display name), else the player name. */
	static FString NameOf(const APlayerState* PS);
	/** Server: online player whose hero or player name matches (case ignored). */
	static APlayerState* FindPlayerByName(const UObject* WorldContext, const FString& Name);

private:
	void AddLine(const FString& From, const FString& To, EDLChatChannel Channel, const FString& Text);
	void ShowHelp();
	APlayerController* GetPC() const;

	TArray<FDLChatLine> Lines;
	int32 Serial = 0;
	FString LastWhisperFrom;
	TArray<double> RecentSays;   // server: send times for the rate limit
};

/** The chat box on the HUD. Created by UDLPanelsSubsystem. */
UCLASS()
class DEATHLESSLANDS_API UDLChatBoxWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Shows the input and puts the keyboard in it. bCommand: a "/" is shown in front (the slash key). */
	void BeginTyping(APlayerController* PC, bool bCommand);
	void EndTyping();
	bool IsTyping() const { return bTyping; }
	/** Position, anchor, scale, opacity and visibility from the HUD layout's Chat element. */
	void ApplyHUDLayout();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void Build();
	void RefreshLines(UDLChatComponent* Chat);
	void Commit(const FString& Text, bool bEnter);
	void UpdateLook();

	UPROPERTY(Transient) TObjectPtr<UBorder> Panel;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> Scroll;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> List;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SlashLabel;
	UPROPERTY(Transient) TObjectPtr<UDLRoyalTextInput> Input;

	bool bTyping = false;
	bool bCommandMode = false;
	bool bLayoutVisible = true;
	int32 ShownSerial = -1;
	double LastLineAt = -100.0;
	float LayoutCheck = 0.f;
	FString LayoutKey;
};
