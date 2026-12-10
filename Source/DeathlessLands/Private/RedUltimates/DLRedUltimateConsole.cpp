// DeathlessLands - red ultimate console commands (local player; Learn / UpgradeDraft / Fill need authority:
// standalone or listen server, never in Shipping).
//   DL.RedUlt.Omen                 toggle the Red Omen panel
//   DL.RedUlt.Effects              log the hero's red rows and the running windows
//   DL.RedUlt.Learn ULT_Ember_Phoenix   learn a red ultimate now (slot 12)
//   DL.RedUlt.UpgradeDraft Wolf    open the 1-of-3 upgrade draft of that red boss
//   DL.RedUlt.Fill                 fill the ultimate meter and its cooldown
#include "RedUltimates/DLRedUltimateComponent.h"
#include "RedUltimates/DLRedUltimateRuntime.h"
#include "Abilities/DLSkillComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLRedUltCmd, Log, All);

namespace DLRedUltConsole
{
	APlayerState* LocalPS(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? PC->PlayerState : nullptr;
	}

	void Omen(const TArray<FString>& Args, UWorld* World)
	{
		if (UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(LocalPS(World))) { C->ToggleOmenPanel(); }
		else { UE_LOG(LogDLRedUltCmd, Warning, TEXT("DL.RedUlt.Omen: no red ultimate component on the local PlayerState")); }
	}

	void Effects(const TArray<FString>& Args, UWorld* World)
	{
		UDLRedUltimateComponent* C = UDLRedUltimateComponent::FindFor(LocalPS(World));
		TArray<FName> BuiltIn;
		FDLRedUltRuntime::GetBuiltInRowNames(BuiltIn);
		UE_LOG(LogDLRedUltCmd, Display, TEXT("Red ultimate rows known: %d"), BuiltIn.Num());
		if (!C) { return; }
		const UEnum* Enum = StaticEnum<EDLRedUltEffect>();
		UE_LOG(LogDLRedUltCmd, Display, TEXT("Ultimate: %s"), *C->GetUltimate().ToString());
		for (const FName& Row : C->GetOwnedEffectRows())
		{
			const FDLRedUltEffectRow* R = FDLRedUltRuntime::FindEffect(Row);
			UE_LOG(LogDLRedUltCmd, Display, TEXT("  %s  %s  %s"), *Row.ToString(), R ? *Enum->GetNameStringByValue(int64(R->Effect)) : TEXT("?"), R ? *R->Note : TEXT(""));
		}
		for (const FDLRedUltWindow& W : C->GetWindows())
		{
			UE_LOG(LogDLRedUltCmd, Display, TEXT("  running %s (%s) ends at %.1f"), *W.Source.ToString(), *Enum->GetNameStringByValue(int64(W.Effect)), W.EndServerTime);
		}
	}

#if !UE_BUILD_SHIPPING
	UDLSkillComponent* AuthSkills(UWorld* World, const TCHAR* Cmd)
	{
		APlayerState* PS = LocalPS(World);
		UDLSkillComponent* S = PS && PS->HasAuthority() ? UDLSkillComponent::FindFor(PS) : nullptr;
		if (!S) { UE_LOG(LogDLRedUltCmd, Warning, TEXT("%s: needs authority (standalone or listen server) and a hero"), Cmd); }
		return S;
	}

	void Learn(const TArray<FString>& Args, UWorld* World)
	{
		UDLSkillComponent* S = AuthSkills(World, TEXT("DL.RedUlt.Learn"));
		if (!S || Args.Num() < 1) { return; }
		const FName Skill(*Args[0]);
		UE_LOG(LogDLRedUltCmd, Display, TEXT("Learn %s: %s"), *Skill.ToString(), S->LearnUltimateNow(Skill) ? TEXT("ok") : TEXT("failed (no tuning row?)"));
	}

	void UpgradeDraft(const TArray<FString>& Args, UWorld* World)
	{
		UDLSkillComponent* S = AuthSkills(World, TEXT("DL.RedUlt.UpgradeDraft"));
		if (S && Args.Num() >= 1) { S->OpenUltimateUpgradeDraft(FName(*Args[0])); }
	}

	void Fill(const TArray<FString>& Args, UWorld* World)
	{
		UDLSkillComponent* S = AuthSkills(World, TEXT("DL.RedUlt.Fill"));
		if (!S) { return; }
		S->AddUltimateCharge(100.f);
		const FName Ult = S->GetSkillInSlot(UDLSkillComponent::UltimateInput);
		if (!Ult.IsNone()) { S->ResetCooldown(Ult); }
	}
#endif

	static FAutoConsoleCommandWithWorldAndArgs OmenCmd(TEXT("DL.RedUlt.Omen"), TEXT("Toggle the Red Omen panel."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Omen));
	static FAutoConsoleCommandWithWorldAndArgs EffectsCmd(TEXT("DL.RedUlt.Effects"), TEXT("Log the hero's red ultimate rows and running windows."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Effects));
#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs LearnCmd(TEXT("DL.RedUlt.Learn"), TEXT("DL.RedUlt.Learn ULT_<Theme>_<Name>: learn a red ultimate now."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Learn));
	static FAutoConsoleCommandWithWorldAndArgs DraftCmd(TEXT("DL.RedUlt.UpgradeDraft"), TEXT("DL.RedUlt.UpgradeDraft <Theme>: open that boss's upgrade draft."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&UpgradeDraft));
	static FAutoConsoleCommandWithWorldAndArgs FillCmd(TEXT("DL.RedUlt.Fill"), TEXT("Fill the ultimate meter and reset its cooldown."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Fill));
#endif
}
