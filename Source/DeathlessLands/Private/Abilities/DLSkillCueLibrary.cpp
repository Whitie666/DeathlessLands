#include "Abilities/DLSkillCueLibrary.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "Audio/DLSoundLibrary.h"
#include "Characters/DLHeroCharacter.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"

namespace
{
	/** A looping system spawned at a location (Nova cue, aura pulse, trap trigger) would never finish and never go
	 *  back to the pool. Let it play for a while, then deactivate it so its particles die out and it is released. */
	float LoopLifetimeFor(FName Category)
	{
		if (Category == TEXT("Aura")) { return 3.0f; }
		if (Category == TEXT("Area")) { return 2.5f; }
		return 1.5f;
	}

	void LimitLifetime(const UObject* WorldContext, UFXSystemComponent* Comp, float Seconds)
	{
		if (!Comp || !GEngine) { return; }
		UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
		if (!World) { return; }
		TWeakObjectPtr<UFXSystemComponent> Weak(Comp);
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]()
		{
			if (UFXSystemComponent* C = Weak.Get()) { C->Deactivate(); }
		}), Seconds, false);
	}

	// Fix pack "melee_vfx2": the 22 "_Recolor" library copies could not be recoloured in the editor (NiagaraToolsets
	// plugin off in R12). Their donors (Free_Magic, Free_Spells, ArrowTrail, StylizedLaserBeam) expose User colour
	// parameters, so recolour at spawn: every User linear-colour parameter takes the element's hue, keeping the donor's
	// brightness and alpha (never brighter than the donor: HDR rule). Element comes from the copy's name
	// VFX_<Category>_<element>__<donor>_Recolor. Colours = data/vfx_rules.json "recolor".
	bool DLCueRecolorTarget(const UFXSystemAsset* Asset, FLinearColor& Out)
	{
		if (!Asset) { return false; }
		const FString Name = Asset->GetName();
		if (!Name.EndsWith(TEXT("_Recolor"))) { return false; }
		FString Head, Tail;
		if (!Name.Split(TEXT("__"), &Head, &Tail)) { return false; }
		FString Cat, El;
		if (!Head.Split(TEXT("_"), &Cat, &El, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) { return false; }
		static const TMap<FString, FLinearColor> Colors = {
			{ TEXT("sand"),   FLinearColor(0.85f, 0.62f, 0.30f) }, { TEXT("love"),   FLinearColor(1.00f, 0.35f, 0.62f) },
			{ TEXT("guard"),  FLinearColor(1.00f, 0.82f, 0.35f) }, { TEXT("earth"),  FLinearColor(0.55f, 0.38f, 0.22f) },
			{ TEXT("blood"),  FLinearColor(0.75f, 0.03f, 0.05f) }, { TEXT("water"),  FLinearColor(0.15f, 0.55f, 1.00f) },
			{ TEXT("frost"),  FLinearColor(0.45f, 0.80f, 1.00f) }, { TEXT("poison"), FLinearColor(0.45f, 0.95f, 0.20f) },
			{ TEXT("nature"), FLinearColor(0.35f, 0.85f, 0.30f) }, { TEXT("fire"),   FLinearColor(1.00f, 0.45f, 0.10f) },
			{ TEXT("storm"),  FLinearColor(0.55f, 0.65f, 1.00f) }, { TEXT("shadow"), FLinearColor(0.45f, 0.20f, 0.70f) },
			{ TEXT("holy"),   FLinearColor(1.00f, 0.90f, 0.55f) }, { TEXT("arcane"), FLinearColor(0.70f, 0.35f, 1.00f) },
			{ TEXT("phys"),   FLinearColor(0.85f, 0.85f, 0.85f) } };
		if (const FLinearColor* C = Colors.Find(El.ToLower())) { Out = *C; return true; }
		return false;
	}

	void DLCueApplyRecolor(UFXSystemComponent* Comp, UFXSystemAsset* Asset)
	{
		FLinearColor Target;
		UNiagaraComponent* NC = Cast<UNiagaraComponent>(Comp);
		UNiagaraSystem* NS = Cast<UNiagaraSystem>(Asset);
		if (!NC || !NS || !DLCueRecolorTarget(Asset, Target)) { return; }
		const float TPeak = FMath::Max3(Target.R, Target.G, Target.B);
		if (TPeak <= KINDA_SMALL_NUMBER) { return; }
		FNiagaraUserRedirectionParameterStore& Exposed = NS->GetExposedParameters();
		TArray<FNiagaraVariable> Vars;
		Exposed.GetUserParameters(Vars);
		for (const FNiagaraVariable& V : Vars)
		{
			if (V.GetType() != FNiagaraTypeDefinition::GetColorDef()) { continue; }
			const FLinearColor Donor = Exposed.GetParameterValue<FLinearColor>(V);
			const float Peak = FMath::Max3(Donor.R, Donor.G, Donor.B);
			if (Peak <= KINDA_SMALL_NUMBER) { continue; }   // a black colour input is a mask, leave it
			const float K = Peak / TPeak;
			NC->SetVariableLinearColor(V.GetName(), FLinearColor(Target.R * K, Target.G * K, Target.B * K, Donor.A));
		}
	}

	const TSoftObjectPtr<UFXSystemAsset>* OverrideFor(const FDLSkillVFXOverrideRow* O, FName Category)
	{
		if (!O) { return nullptr; }
		if (Category == TEXT("Cast")) { return &O->Cast; }
		if (Category == TEXT("Projectile") || Category == TEXT("Beam")) { return &O->Projectile; }
		if (Category == TEXT("Impact")) { return &O->Impact; }
		if (Category == TEXT("Area") || Category == TEXT("Aura")) { return &O->Area; }
		if (Category == TEXT("Trail") || Category == TEXT("Dash")) { return &O->Trail; }
		return nullptr;
	}
}

FName UDLSkillCueLibrary::ElementFromTags(const FGameplayTagContainer& Tags)
{
	static const FString Prefix = TEXT("Element.");
	for (const FGameplayTag& T : Tags)
	{
		FString S = T.ToString();
		if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len()).ToLower()); }
	}
	return TEXT("phys");
}

UFXSystemAsset* UDLSkillCueLibrary::ResolveVFX(const UObject* WorldContext, FName Skill, FName Category, FName Element, float& OutScale)
{
	OutScale = 1.f;
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(WorldContext);
	if (!Data) { return nullptr; }

	// 1) per-skill override (only when the element was not changed by a card, so element cards still restyle it)
	// Fix pack "melee_vfx": spells without a tuning row (old weapon spells, enemy spells) use their override too.
	const FDLSkillTuningRow* Row = Data->GetTuning(Skill);
	if (!Row || Row->Element == Element || Row->Element.IsNone())
	{
		if (const TSoftObjectPtr<UFXSystemAsset>* Soft = OverrideFor(Data->GetVFXOverride(Skill), Category))
		{
			if (!Soft->IsNull()) { if (UFXSystemAsset* A = Soft->LoadSynchronous()) { return A; } }
		}
	}
	// 2) slot chain: Category.element -> its Fallback -> Category.phys
	FName Slot(*FString::Printf(TEXT("%s.%s"), *Category.ToString(), *Element.ToString()));
	for (int32 Guard = 0; Guard < 4 && !Slot.IsNone(); ++Guard)
	{
		const FDLVFXSlotRow* S = Data->GetVFXSlot(Slot);
		if (!S) { break; }
		if (!S->Asset.IsNull())
		{
			if (UFXSystemAsset* A = S->Asset.LoadSynchronous()) { OutScale = S->Scale; return A; }
		}
		Slot = S->Fallback;
	}
	return nullptr;
}

UFXSystemComponent* UDLSkillCueLibrary::SpawnSlotAtLocation(const UObject* WorldContext, FName Skill, FName Category, FName Element,
	FVector Location, FRotator Rotation, float Scale)
{
	float SlotScale = 1.f;
	UFXSystemAsset* Asset = ResolveVFX(WorldContext, Skill, Category, Element, SlotScale);
	if (!Asset || !WorldContext) { return nullptr; }
	const FVector S(FMath::Max(0.05f, Scale * SlotScale));
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(Asset))
	{
		UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, NS, Location, Rotation, S, true, true, ENCPoolMethod::AutoRelease);
		DLCueApplyRecolor(C, NS);
		if (C && NS->IsLooping()) { LimitLifetime(WorldContext, C, LoopLifetimeFor(Category)); }
		return C;
	}
	if (UParticleSystem* PS = Cast<UParticleSystem>(Asset))
	{
		UParticleSystemComponent* C = UGameplayStatics::SpawnEmitterAtLocation(WorldContext, PS, Location, Rotation, S, true, EPSCPoolMethod::AutoRelease);
		if (C && PS->IsLooping()) { LimitLifetime(WorldContext, C, LoopLifetimeFor(Category)); }
		return C;
	}
	return nullptr;
}

UFXSystemComponent* UDLSkillCueLibrary::SpawnSlotAttached(const UObject* WorldContext, FName Skill, FName Category, FName Element,
	USceneComponent* AttachTo, float Scale)
{
	float SlotScale = 1.f;
	UFXSystemAsset* Asset = ResolveVFX(WorldContext, Skill, Category, Element, SlotScale);
	if (!Asset || !AttachTo) { return nullptr; }
	UFXSystemComponent* Comp = nullptr;
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(Asset))
	{
		Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(NS, AttachTo, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, true, true, ENCPoolMethod::None); // dies with the projectile/area actor
	}
	else if (UParticleSystem* PS = Cast<UParticleSystem>(Asset))
	{
		Comp = UGameplayStatics::SpawnEmitterAttached(PS, AttachTo, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			FVector(1.f), EAttachLocation::SnapToTarget, true, EPSCPoolMethod::None);
	}
	if (Comp) { Comp->SetWorldScale3D(FVector(FMath::Max(0.05f, Scale * SlotScale))); DLCueApplyRecolor(Comp, Asset); }
	return Comp;
}

bool UDLGameplayCueNotify_Skill::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& P) const
{
	const UObject* Ctx = MyTarget ? static_cast<const UObject*>(MyTarget) : P.Instigator.Get();
	if (!Ctx) { return false; }
	const FName Skill = UDLSkillCombat::SkillFromTags(P.AggregatedSourceTags);
	const FName Element = UDLSkillCueLibrary::ElementFromTags(P.AggregatedSourceTags);
	const EDLSkillKind Kind = EDLSkillKind(FMath::Clamp(P.AbilityLevel, 0, int32(EDLSkillKind::Form)));

	FName Category = TEXT("Impact");
	const FString Tag = GameplayCueTag.ToString();
	if (Tag.EndsWith(TEXT(".Cast"))) { Category = TEXT("Cast"); }
	else if (Tag.EndsWith(TEXT(".Beam"))) { Category = TEXT("Beam"); }
	else if (Tag.EndsWith(TEXT(".Trail"))) { Category = TEXT("Trail"); }
	else if (Tag.EndsWith(TEXT(".Area")))
	{
		const bool bAura = Kind == EDLSkillKind::SelfBuff || Kind == EDLSkillKind::Form || Kind == EDLSkillKind::Shield
			|| Kind == EDLSkillKind::Guard || Kind == EDLSkillKind::Debuff;
		Category = bAura ? TEXT("Aura") : TEXT("Area");
	}

	const FVector Loc = P.Location.IsNearlyZero() && MyTarget ? MyTarget->GetActorLocation() : FVector(P.Location);
	const FRotator Rot = P.Normal.IsNearlyZero() ? FRotator::ZeroRotator : P.Normal.Rotation();
	const float Scale = P.RawMagnitude > 0.f ? P.RawMagnitude : 1.f;
	if (Category == TEXT("Trail"))
	{
		// Dash / Leap: a body trail (slot Dash.<element>) riding on the hero for the length of the move.
		// Melee strikes and arcs: a one-shot slash arc (slot Trail.<element>) placed in front, facing the swing.
		const bool bMove = Kind == EDLSkillKind::Dash || Kind == EDLSkillKind::Leap;
		AActor* Hero = MyTarget ? MyTarget : Cast<AActor>(P.Instigator.Get());
		if (bMove && Hero && Hero->GetRootComponent())
		{
			if (UFXSystemComponent* C = UDLSkillCueLibrary::SpawnSlotAttached(Ctx, Skill, TEXT("Dash"), Element, Hero->GetRootComponent(), Scale))
			{
				LimitLifetime(Ctx, C, Kind == EDLSkillKind::Leap ? 0.8f : 0.4f);
			}
		}
		else
		{
			UDLSkillCueLibrary::SpawnSlotAtLocation(Ctx, Skill, bMove || Kind == EDLSkillKind::Blink ? TEXT("Dash") : TEXT("Trail"), Element, Loc, Rot, Scale);
		}
		// Fix pack "melee_vfx": melee strikes and arcs also streak the held weapon (the cue comes at the hit, so short).
		if (!bMove && Kind != EDLSkillKind::Blink)
		{
			if (ADLHeroCharacter* HeroChar = Cast<ADLHeroCharacter>(Hero))
			{
				HeroChar->PlayWeaponTrail(0.f, 0.35f);
			}
		}
		UDLSoundLibrary::PlaySkillSound(Ctx, Skill, Category, Element, Loc);
		return true;
	}
	UDLSkillCueLibrary::SpawnSlotAtLocation(Ctx, Skill, Category, Element, Loc, Rot, Scale);
	// Matching sound slot (Skill.<Category>.<element>, per-skill override); silent when DT_SoundSlots has no row.
	UDLSoundLibrary::PlaySkillSound(Ctx, Skill, Category, Element, Loc);
	return true;
}
