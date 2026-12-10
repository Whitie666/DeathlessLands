// DeathlessLands - ui_panels pack (7 Dec 2026): the four windows behind the Interface keybind rows.
//   UDLCharacterWindow   (C) name, title, level, XP, gold and every hero attribute in four tabs + lifetime stats
//   UDLPartyWindow       (O) party + alliance members, invites (by name / target), leave, kick, promote
//   UDLTitlesWindow      (Y) all titles with achievement, condition, equip bonus and progress; equip / remove
//   UDLLeaderboardWindow (L) every board of DT_Leaderboards by tab, paging, your rank; Hall of the Fallen
// All read the existing social / party / attribute systems; nothing new is replicated.
#pragma once

#include "CoreMinimal.h"
#include "Panels/DLPanelBase.h"
#include "Social/DLSocialTypes.h"
#include "DLPanelWindows.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLCharacterWindow : public UDLPanelWindow
{
	GENERATED_BODY()
protected:
	virtual FText GetWindowTitle() const override;
	virtual FVector2D GetPanelSize() const override { return FVector2D(760.f, 740.f); }
	virtual void BuildTabs() override;
	virtual void Rebuild() override;
	virtual FString GetSignature() const override;
public:
	virtual void OnShown(bool bShown) override;   // hud_round2: portrait capture only while the profile is open
private:
	/** hud_round2 (P = profile): live portrait of the hero at the top of the Overview tab. */
	UPROPERTY(Transient) TObjectPtr<class UDLHeroPortrait> Portrait;
};

UCLASS()
class DEATHLESSLANDS_API UDLPartyWindow : public UDLPanelWindow
{
	GENERATED_BODY()
protected:
	virtual FText GetWindowTitle() const override;
	virtual FVector2D GetPanelSize() const override { return FVector2D(860.f, 640.f); }
	virtual void BuildTabs() override;
	virtual void Rebuild() override;
	virtual FString GetSignature() const override;
	void AddMemberRow(class APlayerState* PS, bool bLeader, bool bIAmLeader, bool bSelf);

	/** Kept across rebuilds so typing is not lost when the party changes. */
	UPROPERTY(Transient) TObjectPtr<UDLRoyalTextInput> NameInput;
};

UCLASS()
class DEATHLESSLANDS_API UDLTitlesWindow : public UDLPanelWindow
{
	GENERATED_BODY()
public:
	virtual void OnShown(bool bShown) override;
protected:
	virtual FText GetWindowTitle() const override;
	virtual void BuildTabs() override;
	virtual void Rebuild() override;
	virtual FString GetSignature() const override;
	UFUNCTION() void HandleEquipFailed(FName TitleId, FText Reason);
	FText Status;
	bool bBound = false;
};

UCLASS()
class DEATHLESSLANDS_API UDLLeaderboardWindow : public UDLPanelWindow
{
	GENERATED_BODY()
public:
	virtual void OnShown(bool bShown) override;
protected:
	virtual FText GetWindowTitle() const override;
	virtual FVector2D GetPanelSize() const override { return FVector2D(1040.f, 700.f); }
	virtual void BuildTabs() override;
	virtual void Rebuild() override;
	virtual FString GetSignature() const override;

	UFUNCTION() void HandleBoardPage(const FDLLeaderboardPage& Page);
	UFUNCTION() void HandleFallenPage(const FDLFallenPage& Page);
	void SelectBoard(FName BoardId, int32 Offset);
	void SelectFallen(EDLFallenSort Sort, int32 Offset);
	bool IsFallenTab() const;
	FName TabName(int32 Index) const;

	TArray<FName> TabIds;
	FName Board;
	int32 Offset = 0;
	EDLFallenSort FallenSort = EDLFallenSort::Newest;
	FDLLeaderboardPage BoardPage;
	FDLFallenPage FallenPage;
	int32 Serial = 0;
	int32 LastTab = -1;
	bool bBound = false;
	static constexpr int32 PageSize = 25;
};
