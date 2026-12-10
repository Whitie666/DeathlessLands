#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioUserSettings.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"

void UDLSoundLibrary::PlaySlot(const UObject* WorldContext, FName Slot, FVector Location, float VolumeMult)
{
	if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext)) { A->PlaySlotAtLocation(WorldContext, Slot, Location, VolumeMult); }
}

void UDLSoundLibrary::PlaySlot2D(const UObject* WorldContext, FName Slot, float VolumeMult)
{
	if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext)) { A->PlaySlot2D(WorldContext, Slot, VolumeMult); }
}

UAudioComponent* UDLSoundLibrary::SpawnSlotAttached(FName Slot, USceneComponent* AttachTo, FName Socket, float FadeIn)
{
	UDLAudioSubsystem* A = AttachTo ? UDLAudioSubsystem::Get(AttachTo) : nullptr;
	return A ? A->SpawnSlotAttached(Slot, AttachTo, Socket, 1.f, FadeIn) : nullptr;
}

UAudioComponent* UDLSoundLibrary::SpawnSlot2D(const UObject* WorldContext, FName Slot, float FadeIn)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext);
	return A ? A->SpawnSlot2D(WorldContext, Slot, 1.f, FadeIn) : nullptr;
}

void UDLSoundLibrary::StopWithFade(UAudioComponent* Component, float FadeOut)
{
	if (!Component) { return; }
	Component->bAutoDestroy = true;
	if (FadeOut > 0.f) { Component->FadeOut(FadeOut, 0.f); } else { Component->Stop(); }
}

// ---------------------------------------------------------------------------
// Skills
// ---------------------------------------------------------------------------
FName UDLSoundLibrary::GetSkillSlot(const UObject* WorldContext, FName Skill, FName Category, FName Element)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext);
	if (!A) { return NAME_None; }
	if (!Skill.IsNone())
	{
		// Skill names come as "Skill.Fireball" (tag) or "Fireball".
		FString S = Skill.ToString();
		S.RemoveFromStart(TEXT("Skill."));
		const FName Override(*FString::Printf(TEXT("Skill.%s.%s"), *S, *Category.ToString()));
		if (A->HasSlot(Override)) { return Override; }
	}
	const FString El = Element.IsNone() ? TEXT("phys") : Element.ToString().ToLower();
	return FName(*FString::Printf(TEXT("Skill.%s.%s"), *Category.ToString(), *El));
}

void UDLSoundLibrary::PlaySkillSound(const UObject* WorldContext, FName Skill, FName Category, FName Element, FVector Location)
{
	PlaySlot(WorldContext, GetSkillSlot(WorldContext, Skill, Category, Element), Location);
}

UAudioComponent* UDLSoundLibrary::SpawnSkillLoop(FName Skill, FName Category, FName Element, USceneComponent* AttachTo)
{
	return AttachTo ? SpawnSlotAttached(GetSkillSlot(AttachTo, Skill, Category, Element), AttachTo, NAME_None, 0.15f) : nullptr;
}

void UDLSoundLibrary::PlayStatusSound(const UObject* WorldContext, FName Status, FVector Location)
{
	FString S = Status.ToString();
	if (!S.StartsWith(TEXT("Status."))) { S = TEXT("Status.") + S; }
	PlaySlot(WorldContext, FName(*S), Location);
}

// ---------------------------------------------------------------------------
// Weapons
// ---------------------------------------------------------------------------
FName UDLSoundLibrary::GetWeaponFamily(const UObject* WorldContext, FName WeaponType)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext);
	const UDataTable* T = A ? A->GetWeaponAudio() : nullptr;
	if (T && !WeaponType.IsNone())
	{
		if (const FDLWeaponAudioRow* Row = T->FindRow<FDLWeaponAudioRow>(WeaponType, TEXT(""), false)) { return Row->Family; }
	}
	return TEXT("Unarmed");
}

void UDLSoundLibrary::PlayWeaponSound(const UObject* WorldContext, FName WeaponType, FName Kind, FVector Location)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext);
	if (!A) { return; }
	if (Kind == TEXT("Swing") && A->GetWeaponAudio() && !WeaponType.IsNone())
	{
		const FDLWeaponAudioRow* Row = A->GetWeaponAudio()->FindRow<FDLWeaponAudioRow>(WeaponType, TEXT(""), false);
		if (Row && !Row->SwingOverride.IsNone() && A->HasSlot(Row->SwingOverride))
		{
			A->PlaySlotAtLocation(WorldContext, Row->SwingOverride, Location);
			return;
		}
	}
	const FName Family = GetWeaponFamily(WorldContext, WeaponType);
	A->PlaySlotAtLocation(WorldContext, FName(*FString::Printf(TEXT("Weapon.%s.%s"), *Family.ToString(), *Kind.ToString())), Location);
}

void UDLSoundLibrary::PlayWeaponHit(const UObject* WorldContext, FName WeaponType, FName HitMaterial, FVector Location, bool bCrit, bool bLocalInstigator)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(WorldContext);
	if (!A) { return; }
	const FName Family = GetWeaponFamily(WorldContext, WeaponType);
	const FName Mat = HitMaterial.IsNone() ? FName(TEXT("Flesh")) : HitMaterial;
	A->PlaySlotAtLocation(WorldContext, FName(*FString::Printf(TEXT("Impact.%s.%s"), *Family.ToString(), *Mat.ToString())), Location);
	if (bCrit) { A->PlaySlotAtLocation(WorldContext, TEXT("Impact.Crit"), Location); }

	const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
	if (bLocalInstigator && U && U->bHitConfirm)
	{
		A->PlaySlot2D(WorldContext, bCrit ? FName(TEXT("Combat.HitConfirm.Crit")) : FName(TEXT("Combat.HitConfirm")));
	}
}

FName UDLSoundLibrary::GetHitMaterial(const AActor* Target)
{
	if (!Target) { return TEXT("Flesh"); }
	const FString Prefix = TEXT("Audio.Material.");
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target))
	{
		FGameplayTagContainer Owned;
		ASC->GetOwnedGameplayTags(Owned);
		for (const FGameplayTag& T : Owned)
		{
			const FString S = T.ToString();
			if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len())); }
		}
	}
	for (const FName& Tag : Target->Tags)
	{
		const FString S = Tag.ToString();
		if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len())); }
	}
	return TEXT("Flesh");
}

FName UDLSoundLibrary::WeaponTypeFromTags(const FGameplayTagContainer& Tags)
{
	const FString Prefix = TEXT("Weapon.Type.");
	for (const FGameplayTag& T : Tags)
	{
		const FString S = T.ToString();
		if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len())); }
	}
	return NAME_None;
}

// ---------------------------------------------------------------------------
// Hero voice
// ---------------------------------------------------------------------------
void UDLSoundLibrary::PlayHeroVoice(AActor* Hero, FName VoiceSet, EDLHeroVoice Event)
{
	if (!Hero || VoiceSet == TEXT("None")) { return; }
	const FString EventName = StaticEnum<EDLHeroVoice>()->GetNameStringByValue(static_cast<int64>(Event));
	const FName Slot(*FString::Printf(TEXT("Hero.%s.%s"), *(VoiceSet.IsNone() ? FString(TEXT("Female")) : VoiceSet.ToString()), *EventName));
	SpawnSlotAttached(Slot, Hero->GetRootComponent());
}
