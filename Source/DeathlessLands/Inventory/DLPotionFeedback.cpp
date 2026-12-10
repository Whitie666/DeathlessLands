// DeathlessLands - fix pack "potion_feedback". See header.
#include "Inventory/DLPotionFeedback.h"

#include "Animation/DLHeroAnimInstance.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioTypes.h"
#include "Characters/DLCharacterBase.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundClass.h"
#include "TimerManager.h"

namespace DLPotionFeedbackPrivate
{
	static TAutoConsoleVariable<int32> CVarPotionFeedback(TEXT("dl.Potion.Feedback"), 1,
		TEXT("potion_feedback: 1 = drink clip, sounds and sparkle when a potion is drunk; 0 = off (the +numbers stay)."), ECVF_Default);

	/** Loaded assets stay referenced for the session (a handful of small assets, used again and again). */
	struct FCache : public FGCObject
	{
		TMap<FSoftObjectPath, TObjectPtr<UObject>> Loaded;
		TSet<FSoftObjectPath> Missing;
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override { Collector.AddReferencedObjects(Loaded); }
		virtual FString GetReferencerName() const override { return TEXT("DLPotionFeedbackCache"); }
	};
	static FCache& Cache() { static FCache C; return C; }

	template <typename T>
	static T* FirstLoaded(const TArray<FSoftObjectPath>& Paths)
	{
		FCache& C = Cache();
		for (const FSoftObjectPath& P : Paths)
		{
			if (P.IsNull() || C.Missing.Contains(P)) continue;
			if (const TObjectPtr<UObject>* Found = C.Loaded.Find(P))
			{
				if (T* Typed = Cast<T>(Found->Get())) return Typed;
				continue;
			}
			UObject* Obj = P.TryLoad();
			if (T* Typed = Cast<T>(Obj))
			{
				C.Loaded.Add(P, Typed);
				return Typed;
			}
			C.Missing.Add(P);   // logged once below, then skipped
			UE_LOG(LogTemp, Log, TEXT("[DLPotion] not in project (skipped): %s"), *P.ToString());
		}
		return nullptr;
	}

	static void PlaySoundAt(APawn* Hero, USoundBase* Sound, float Volume)
	{
		if (!Hero || !Sound) return;
		const UDLPotionFeedbackSettings* S = UDLPotionFeedbackSettings::Get();
		UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(Hero);
		USoundAttenuation* Att = Audio ? Audio->GetAttenuation(S->Attenuation) : nullptr;
		USceneComponent* Root = Hero->GetRootComponent();
		if (!Root) return;
		// Attached so it follows a running hero; the SFX bus so the Settings volume sliders apply.
		UAudioComponent* AC = UGameplayStatics::SpawnSoundAttached(Sound, Root, NAME_None, FVector(0.f, 0.f, 60.f),
			EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ true, Volume, FMath::FRandRange(0.96f, 1.04f), 0.f, Att);
		if (AC && Audio)
		{
			if (USoundClass* Bus = Audio->GetBusClass(EDLAudioBus::SFX)) AC->SoundClassOverride = Bus;
		}
	}

	static void PlaySparkle(APawn* Hero, bool bHeal, bool bMana)
	{
		const UDLPotionFeedbackSettings* S = UDLPotionFeedbackSettings::Get();
		USkeletalMeshComponent* Mesh = Hero->FindComponentByClass<USkeletalMeshComponent>();
		USceneComponent* AttachTo = Mesh ? static_cast<USceneComponent*>(Mesh) : Hero->GetRootComponent();
		if (!AttachTo) return;
		auto SpawnOne = [&](const TArray<FSoftObjectPath>& Paths)
		{
			UNiagaraSystem* System = FirstLoaded<UNiagaraSystem>(Paths);
			if (!System) return;
			UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(System, AttachTo, NAME_None,
				FVector::ZeroVector, FRotator::ZeroRotator, FVector(FMath::Max(0.05f, S->VFXScale)),
				EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true, ENCPoolMethod::AutoRelease);
			if (!Comp) return;
			// The buff systems loop: let them fade on their own after a moment (Deactivate lets live particles finish).
			TWeakObjectPtr<UNiagaraComponent> Weak(Comp);
			FTimerHandle H;
			Hero->GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([Weak]()
			{
				if (Weak.IsValid()) Weak->Deactivate();
			}), FMath::Max(0.2f, S->VFXSeconds), false);
		};
		if (bHeal) SpawnOne(S->HealVFX);
		if (bMana) SpawnOne(S->ManaVFX);
	}

	/** Drink clip on the upper body; stopped early when the hero attacks (a new montage), dies or leaves the ground. */
	static void PlayDrinkClip(APawn* Hero)
	{
		const UDLPotionFeedbackSettings* S = UDLPotionFeedbackSettings::Get();
		USkeletalMeshComponent* Mesh = Hero->FindComponentByClass<USkeletalMeshComponent>();
		UDLHeroAnimInstance* Anim = Mesh ? Cast<UDLHeroAnimInstance>(Mesh->GetAnimInstance()) : nullptr;
		if (!Anim) return;
		const FDLHeroAnimState& St = Anim->GameState;
		if (St.bGliding || St.bClimbing || St.bDowned || St.bUnderwater) return;   // the pose would fight the body
		if (Anim->IsUpperBodyOneShotPlaying()) return;   // a drawn bow / draw-sheathe keeps its own clip
		UAnimSequenceBase* Clip = FirstLoaded<UAnimSequenceBase>(S->DrinkClips);
		if (!Clip) return;

		const float Rate = FMath::Clamp(S->DrinkRate, 0.25f, 4.f);
		Anim->PlayUpperBodyOneShot(Clip, Rate);
		const UAnimMontage* MontageAtStart = Anim->GetCurrentActiveMontage();
		const float EndAt = Hero->GetWorld()->GetTimeSeconds() + FMath::Min(Clip->GetPlayLength() / Rate, FMath::Max(0.3f, S->DrinkMaxSec));

		// Watch it at 20 Hz: no hero file is touched, so attacks never wait for the drink.
		TWeakObjectPtr<APawn> WeakHero(Hero);
		TWeakObjectPtr<UDLHeroAnimInstance> WeakAnim(Anim);
		TWeakObjectPtr<UAnimSequenceBase> WeakClip(Clip);
		TWeakObjectPtr<const UAnimMontage> WeakStartMontage(MontageAtStart);
		TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
		Hero->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateLambda([WeakHero, WeakAnim, WeakClip, WeakStartMontage, EndAt, Handle]()
		{
			APawn* H = WeakHero.Get();
			UDLHeroAnimInstance* A = WeakAnim.Get();
			if (!H || !A)
			{
				if (H) H->GetWorldTimerManager().ClearTimer(*Handle);
				return;
			}
			if (A->UpperClip != WeakClip.Get())   // something else took the upper body: leave it alone
			{
				H->GetWorldTimerManager().ClearTimer(*Handle);
				return;
			}
			const UAnimMontage* Now = A->GetCurrentActiveMontage();
			const bool bNewMontage = Now && Now != WeakStartMontage.Get();
			const ADLCharacterBase* C = Cast<ADLCharacterBase>(H);
			const UCharacterMovementComponent* Move = H->FindComponentByClass<UCharacterMovementComponent>();
			const bool bAirborne = (Move && Move->IsFalling()) || A->GameState.bGliding || A->GameState.bClimbing;
			const bool bDone = H->GetWorld()->GetTimeSeconds() >= EndAt;
			if (bNewMontage || bAirborne || bDone || (C && C->IsDead()) || A->GameState.bDowned)
			{
				A->StopUpperBodyOneShot();
				H->GetWorldTimerManager().ClearTimer(*Handle);
			}
		}), 0.05f, true);
	}
}

UDLPotionFeedbackSettings::UDLPotionFeedbackSettings()
{
	CategoryName = TEXT("Game");
	// Made by Tools/anims/potion/Run_DrinkAnim.bat (free Mixamo "Drinking", retargeted to the hero like the swim clips).
	DrinkClips.Add(FSoftObjectPath(TEXT("/Game/Hero/Animations/Mixamo/Drinking.Drinking")));
	// Owned sounds already in the project (FreeModularMagicSFX + the GDC 2026 bundle).
	DrinkSounds.Add(FSoftObjectPath(TEXT("/Game/FreeModularMagicSFX/C_Cast/Mono/SW_MagicCast_Liquid_Water_3.SW_MagicCast_Liquid_Water_3")));
	DrinkSounds.Add(FSoftObjectPath(TEXT("/Game/Audio/SFX_GDC2026/Magic/GDC_Water_Liquid_Impact_Bubble_Sci_Fi_Hit_04.GDC_Water_Liquid_Impact_Bubble_Sci_Fi_Hit_04")));
	HealSounds.Add(FSoftObjectPath(TEXT("/Game/FreeModularMagicSFX/C_Cast/Mono/SW_MagicCast_Healing_1.SW_MagicCast_Healing_1")));
	HealSounds.Add(FSoftObjectPath(TEXT("/Game/Audio/SFX_GDC2026/Magic/GDC_Magic_Light_Spell_Enchantment_Potion_Effect_Tonal_Bright_03.GDC_Magic_Light_Spell_Enchantment_Potion_Effect_Tonal_Bright_03")));
	ManaSounds.Add(FSoftObjectPath(TEXT("/Game/Audio/SFX_GDC2026/Magic/GDC_Magic_Light_Spell_Enchantment_Potion_Effect_Tonal_Bright_03.GDC_Magic_Light_Spell_Enchantment_Potion_Effect_Tonal_Bright_03")));
	ManaSounds.Add(FSoftObjectPath(TEXT("/Game/FreeModularMagicSFX/C_Cast/Mono/SW_MagicCast_Healing_2.SW_MagicCast_Healing_2")));
	// Owned Niagara buffs (Free Spells pack).
	HealVFX.Add(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Buff_Healing.NS_Free_Spells_Buff_Healing")));
	HealVFX.Add(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Healing.NS_Free_Spells_Aura_Healing")));
	ManaVFX.Add(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Buff_Mana.NS_Free_Spells_Buff_Mana")));
	ManaVFX.Add(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana")));
}

bool DLPotionFeedback::IsPotionEffect(FName Effect)
{
	static const FName HealPct(TEXT("HealPct")), ManaPct(TEXT("ManaPct")), HealManaPct(TEXT("HealManaPct"));
	return Effect == HealPct || Effect == ManaPct || Effect == HealManaPct;
}

void DLPotionFeedback::ShowNumbers(APawn* Hero, float HealthRestored, float ManaRestored)
{
	ADLCharacterBase* C = Cast<ADLCharacterBase>(Hero);
	if (!C || !C->HasAuthority()) return;
	const UDLPotionFeedbackSettings* S = UDLPotionFeedbackSettings::Get();
	const int32 Hp = FMath::RoundToInt(HealthRestored);
	const int32 Mp = FMath::RoundToInt(ManaRestored);
	// Plain numbers (no text to translate), same look and float-up as the damage numbers; colour says what it was.
	if (Hp > 0) C->ShowFloatingText(FString::Printf(TEXT("+%d"), Hp), S->HealColor);
	if (Mp > 0) C->ShowFloatingText(FString::Printf(TEXT("+%d"), Mp), S->ManaColor);
}

void DLPotionFeedback::PlayLocal(APawn* Hero, bool bHeal, bool bMana)
{
	using namespace DLPotionFeedbackPrivate;
	if (!Hero || !Hero->GetWorld() || Hero->GetNetMode() == NM_DedicatedServer) return;
	if (CVarPotionFeedback.GetValueOnGameThread() == 0) return;
	const UDLPotionFeedbackSettings* S = UDLPotionFeedbackSettings::Get();

	PlayDrinkClip(Hero);
	PlaySoundAt(Hero, FirstLoaded<USoundBase>(S->DrinkSounds), S->DrinkVolume);

	// The restore chime and sparkle land just after the gulp.
	TWeakObjectPtr<APawn> WeakHero(Hero);
	FTimerHandle H;
	Hero->GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WeakHero, bHeal, bMana]()
	{
		APawn* P = WeakHero.Get();
		if (!P) return;
		const UDLPotionFeedbackSettings* S2 = UDLPotionFeedbackSettings::Get();
		if (bHeal) PlaySoundAt(P, FirstLoaded<USoundBase>(S2->HealSounds), S2->RestoreVolume);
		if (bMana) PlaySoundAt(P, FirstLoaded<USoundBase>(S2->ManaSounds), bHeal ? S2->RestoreVolume * 0.6f : S2->RestoreVolume);
		PlaySparkle(P, bHeal, bMana);
	}), FMath::Max(0.01f, S->RestoreSoundDelay), false);
}

// DL.Potion.TestDrink [heal|mana|both]: the look on the local hero, no potion used, no numbers.
static FAutoConsoleCommandWithWorldAndArgs GDLPotionTestDrink(
	TEXT("DL.Potion.TestDrink"),
	TEXT("potion_feedback: play the drink clip, sounds and sparkle on the local hero. Args: heal (default) | mana | both."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Hero = PC ? PC->GetPawn() : nullptr;
		const FString Kind = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("heal"));
		DLPotionFeedback::PlayLocal(Hero, Kind != TEXT("mana"), Kind == TEXT("mana") || Kind == TEXT("both"));
	}));
