#include "VFX/DLSpellFX.h"
#include "Characters/DLCharacterBase.h"
#include "Core/DLGameData.h"
#include "DrawDebugHelpers.h"
#include "VFX/DLGroundShapes.h"   // target_aggro: rings/cones visible in Shipping
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Animation/AnimMontage.h"
#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "Abilities/DLSkillCueLibrary.h"
#include "Particles/ParticleSystemComponent.h"

namespace
{
	// Element -> lower-case sound slot element ("Skill.Cast.frost"), same names as the audio pack.
	FName SpellFXSoundElement(EDLElement Element)
	{
		switch (Element)
		{
		case EDLElement::Fire:      return TEXT("fire");
		case EDLElement::Cold:      return TEXT("frost");
		case EDLElement::Lightning: return TEXT("storm");
		case EDLElement::Poison:    return TEXT("poison");
		case EDLElement::Shadow:    return TEXT("shadow");
		case EDLElement::Holy:      return TEXT("holy");
		default:                    return TEXT("phys");
		}
	}

	// Main-hand weapon type for weapon sounds (heroes implement IDLAudioActorInterface; enemies swing "Unarmed").
	FName SpellFXWeaponTypeOf(const AActor* Caster)
	{
		if (Caster && Caster->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
		{
			return IDLAudioActorInterface::Execute_GetMainWeaponType(Caster);
		}
		return NAME_None;
	}

	// Sound for a cue: weapon swing for melee arcs, skill cast / area sound for the rest. Runs on every client and
	// the listen server (Multicast_SpellCue already skips the dedicated server).
	void SpellFXPlayCueSound(ADLCharacterBase* Caster, const FDLSpellCue& Cue)
	{
		if (Cue.bTelegraph || !Caster)
		{
			return;
		}
		const FName Element = SpellFXSoundElement(Cue.Element);
		switch (Cue.Shape)
		{
		case EDLSkillShape::MeleeArc:
			UDLSoundLibrary::PlayWeaponSound(Caster, SpellFXWeaponTypeOf(Caster),
				Cue.SkillId == FName(TEXT("HeavyAttack")) ? FName(TEXT("SwingHeavy")) : FName(TEXT("Swing")), FVector(Cue.Start));
			break;
		case EDLSkillShape::SelfAoE:
		case EDLSkillShape::GroundAoE:
			UDLSoundLibrary::PlaySkillSound(Caster, Cue.SkillId, TEXT("Area"), Element, FVector(Cue.End));
			break;
		default:
			UDLSoundLibrary::PlaySkillSound(Caster, Cue.SkillId, TEXT("Cast"), Element, FVector(Cue.Start));
			break;
		}
	}

	const TCHAR* ShapeName(EDLSkillShape Shape)
	{
		switch (Shape)
		{
		case EDLSkillShape::MeleeArc:   return TEXT("MeleeArc");
		case EDLSkillShape::SelfAoE:    return TEXT("SelfAoE");
		case EDLSkillShape::GroundAoE:  return TEXT("GroundAoE");
		case EDLSkillShape::Projectile: return TEXT("Projectile");
		case EDLSkillShape::Dash:       return TEXT("Dash");
		}
		return TEXT("Unknown");
	}

	// Loads an asset by path once; remembers misses so we don't hit the disk every cast.
	template <typename T>
	T* LoadCachedFX(const FString& Path)
	{
		static TMap<FString, TWeakObjectPtr<UObject>> Found;
		static TSet<FString> Missing;

		if (Missing.Contains(Path))
		{
			return nullptr;
		}
		if (TWeakObjectPtr<UObject>* Existing = Found.Find(Path))
		{
			if (Existing->IsValid())
			{
				return Cast<T>(Existing->Get());
			}
		}
		T* Loaded = Cast<T>(StaticLoadObject(T::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
		if (Loaded)
		{
			Found.Add(Path, Loaded);
		}
		else
		{
			Missing.Add(Path);
		}
		return Loaded;
	}

	UNiagaraSystem* FindSystemFor(const FDLSpellCue& Cue)
	{
		const FString Unique = FString::Printf(TEXT("/Game/VFX/Spells/NS_%s.NS_%s"), *Cue.SkillId.ToString(), *Cue.SkillId.ToString());
		if (UNiagaraSystem* S = LoadCachedFX<UNiagaraSystem>(Unique))
		{
			return S;
		}
		const FString Elem = DLUtil::ElementName(Cue.Element);
		const FString Shared = FString::Printf(TEXT("/Game/VFX/Elements/NS_%s_%s.NS_%s_%s"), *Elem, ShapeName(Cue.Shape), *Elem, ShapeName(Cue.Shape));
		return LoadCachedFX<UNiagaraSystem>(Shared);
	}

	// Fix pack "melee_vfx" (8 Dec): the /Game/VFX/Spells and /Game/VFX/Elements folders above were never made, so every
	// old weapon spell (Fire Breath, Flame Wave, Meteor ...) and every enemy spell showed nothing. Route them to the
	// spell VFX kit library instead: the per-spell look in DT_SkillVFXOverrides (row = the name without spaces,
	// FireBreath), else the element slot in DT_VFXSlots (Area.fire, Trail.frost ...).
	FName SpellFXKitElement(EDLElement Element)
	{
		switch (Element)
		{
		case EDLElement::Fire:      return TEXT("fire");
		case EDLElement::Cold:      return TEXT("frost");
		case EDLElement::Lightning: return TEXT("storm");
		case EDLElement::Poison:    return TEXT("poison");
		case EDLElement::Shadow:    return TEXT("shadow");
		case EDLElement::Holy:      return TEXT("holy");
		default:                    return TEXT("phys");
		}
	}

	FName SpellFXKitSkillId(FName SkillId)
	{
		FString S = SkillId.ToString();
		FString Out;
		Out.Reserve(S.Len());
		for (const TCHAR C : S) { if (FChar::IsAlnum(C)) { Out.AppendChar(C); } }
		return FName(*Out);
	}

	bool SpellFXIsBasicAttack(FName SkillId)
	{
		return SkillId == FName(TEXT("LightAttack")) || SkillId == FName(TEXT("HeavyAttack"));
	}

	// Returns true when the kit had an effect for this cue.
	bool SpellFXPlayKitCue(ADLCharacterBase* Caster, const FDLSpellCue& Cue, const FVector& Forward)
	{
		const FName Skill = SpellFXKitSkillId(Cue.SkillId);
		const FName Element = SpellFXKitElement(Cue.Element);
		const float Scale = FMath::Clamp(Cue.Radius > 1.f ? Cue.Radius / 300.f : 1.f, 0.4f, 3.f);
		const FRotator Facing = Forward.Rotation();
		bool bAny = false;
		auto Spawn = [&](FName Category, const FVector& At, const FRotator& Rot, float S)
		{
			if (UDLSkillCueLibrary::SpawnSlotAtLocation(Caster, Skill, Category, Element, At, Rot, S)) { bAny = true; }
		};
		switch (Cue.Shape)
		{
		case EDLSkillShape::MeleeArc:
			// Basic swings only get the weapon trail (it follows the animation); skills also get their slash arc.
			if (SpellFXIsBasicAttack(Cue.SkillId)) { return true; }
			Spawn(TEXT("Trail"), FVector(Cue.Start) + Forward * 60.f + FVector(0.f, 0.f, 40.f), Facing, Scale);
			break;
		case EDLSkillShape::SelfAoE:
		case EDLSkillShape::GroundAoE:
			Spawn(TEXT("Area"), FVector(Cue.End), FRotator::ZeroRotator, Scale);
			break;
		case EDLSkillShape::Projectile:
			// The projectile actor carries its own Projectile look (DLProjectile.cpp); this is the muzzle flash.
			Spawn(TEXT("Cast"), FVector(Cue.Start), Facing, 1.f);
			break;
		case EDLSkillShape::Dash:
			Spawn(TEXT("Dash"), FVector(Cue.Start), Facing, 1.f);
			Spawn(TEXT("Impact"), FVector(Cue.End), Facing, Scale);
			break;
		}
		return bAny;
	}

	void DrawFallback(const UWorld* World, const FDLSpellCue& Cue, const FVector& Forward)
	{
		const FLinearColor Lin = Cue.bTelegraph ? FLinearColor(1.f, 0.1f, 0.05f) : DLUtil::ElementColor(Cue.Element);
		const FColor Color = Lin.ToFColor(true);
		const float Dur = FMath::Max(0.15f, Cue.Duration);

		switch (Cue.Shape)
		{
		case EDLSkillShape::MeleeArc:
		{
			// Fan of lines showing the swing.
			const int32 Steps = 10;
			const float HalfAngle = 60.f;
			FVector Prev = Cue.Start;
			for (int32 i = 0; i <= Steps; ++i)
			{
				const float Angle = -HalfAngle + (2.f * HalfAngle) * i / Steps;
				const FVector Dir = Forward.RotateAngleAxis(Angle, FVector::UpVector);
				const FVector P = Cue.Start + Dir * Cue.Radius;
				if (i > 0)
				{
					DrawDebugLine(World, Prev, P, Color, false, Dur, 0, 4.f);
				}
				Prev = P;
			}
			break;
		}
		case EDLSkillShape::SelfAoE:
		case EDLSkillShape::GroundAoE:
		{
			const FVector C = Cue.End;
			DLSpellFX::DrawGroundRing(World, C, Cue.Radius, Color, Dur, 5.f);
			DLSpellFX::DrawGroundRing(World, C, Cue.Radius * 0.66f, Color, Dur, 3.f);
			DLSpellFX::DrawGroundRing(World, C, Cue.Radius * 0.33f, Color, Dur, 2.f);
			if (Cue.Shape == EDLSkillShape::GroundAoE && !Cue.bTelegraph)
			{
				for (int32 i = 0; i < 6; ++i)
				{
					const FVector Off = FVector(FMath::Cos(i * PI / 3.f), FMath::Sin(i * PI / 3.f), 0.f) * Cue.Radius * 0.5f;
					DrawDebugLine(World, C + Off, C + Off + FVector(0.f, 0.f, 300.f), Color, false, Dur, 0, 3.f);
				}
			}
			break;
		}
		case EDLSkillShape::Dash:
			DrawDebugLine(World, Cue.Start, Cue.End, Color, false, Dur, 0, 8.f);
			DLSpellFX::DrawGroundRing(World, Cue.End, Cue.Radius, Color, Dur, 4.f);
			break;
		case EDLSkillShape::Projectile:
			// The projectile actor is visible on its own; just flash the muzzle.
			DLSpellFX::DrawGroundRing(World, Cue.Start, 60.f, Color, 0.2f, 3.f, 16);
			break;
		}
	}
}

namespace DLSpellFX
{
	void DrawGroundRing(const UWorld* World, const FVector& Center, float Radius, const FColor& Color, float Duration, float Thickness, int32 Segments)
	{
		if (!World || Radius <= 1.f)
		{
			return;
		}
		// target_aggro (8 Dec): DrawDebugLine is compiled out of Shipping (the packaged game), so no ring ever showed
		// for players. The HUD canvas draws the queued shape instead (dl.HUD.CanvasGroundShapes).
		if (DLGroundShapes::UseCanvas())
		{
			DLGroundShapes::QueueRing(World, Center, Radius, Color, Duration, Thickness, Segments);
			return;
		}
		const FVector Lift(0.f, 0.f, 5.f);
		FVector Prev = Center + FVector(Radius, 0.f, 0.f) + Lift;
		for (int32 i = 1; i <= Segments; ++i)
		{
			const float A = 2.f * PI * i / Segments;
			const FVector P = Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f) + Lift;
			DrawDebugLine(World, Prev, P, Color, false, Duration, 0, Thickness);
			Prev = P;
		}
	}

	void DrawGroundCone(const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FColor& Color, float Duration, float Thickness)
	{
		if (!World || Radius <= 1.f)
		{
			return;
		}
		if (DLGroundShapes::UseCanvas())   // target_aggro: see DrawGroundRing
		{
			DLGroundShapes::QueueCone(World, Center, Forward, Radius, HalfAngleDeg, Color, Duration, Thickness);
			return;
		}
		const FVector Lift(0.f, 0.f, 5.f);
		const FVector Dir = Forward.GetSafeNormal2D();
		const int32 Segments = 24;
		FVector Prev = Center + Lift;
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float Angle = -HalfAngleDeg + (2.f * HalfAngleDeg) * i / Segments;
			const FVector P = Center + Dir.RotateAngleAxis(Angle, FVector::UpVector) * Radius + Lift;
			// First segment is the left edge from the centre; the rest trace the arc.
			DrawDebugLine(World, Prev, P, Color, false, Duration, 0, Thickness);
			Prev = P;
		}
		DrawDebugLine(World, Prev, Center + Lift, Color, false, Duration, 0, Thickness);
	}

	void PlayCue(ADLCharacterBase* Caster, const FDLSpellCue& Cue)
	{
		if (!Caster)
		{
			return;
		}
		UWorld* World = Caster->GetWorld();
		if (!World)
		{
			return;
		}

		// 1. The spell's own animation.
		if (const FDLSkillDef* Def = DLGameData::FindSkill(Cue.SkillId))
		{
			if (Def->Montage.IsValid())
			{
				if (UAnimMontage* Montage = LoadCachedFX<UAnimMontage>(Def->Montage.ToString()))
				{
					Caster->PlayAnimMontage(Montage);
				}
			}
		}

		const FVector Forward = Caster->GetActorForwardVector().GetSafeNormal2D();

		// 1b. Sound (weapon swing or skill cast); silent when DT_SoundSlots has no such slot.
		SpellFXPlayCueSound(Caster, Cue);

		// 2. Niagara effect, sized by the final radius and coloured by the final element.
		if (!Cue.bTelegraph)
		{
			if (UNiagaraSystem* System = FindSystemFor(Cue))
			{
				const FVector Location = (Cue.Shape == EDLSkillShape::GroundAoE || Cue.Shape == EDLSkillShape::SelfAoE || Cue.Shape == EDLSkillShape::Dash) ? FVector(Cue.End) : FVector(Cue.Start);
				if (UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Location, Forward.Rotation()))
				{
					Comp->SetVariableFloat(TEXT("Radius"), Cue.Radius);
					Comp->SetVariableLinearColor(TEXT("Color"), DLUtil::ElementColor(Cue.Element));
					Comp->SetVariableInt(TEXT("Element"), (int32)Cue.Element);
					Comp->SetVariableVec3(TEXT("EndPoint"), Cue.End);
					Comp->SetVariableFloat(TEXT("Duration"), Cue.Duration);
				}
				return;
			}
		}

		// 2b. Fix pack "melee_vfx": the spell VFX kit library (per-spell look, else the element slot).
		if (!Cue.bTelegraph && Caster->GetNetMode() != NM_DedicatedServer && SpellFXPlayKitCue(Caster, Cue, Forward))
		{
			return;
		}

		// 3. Readable fallback until the VFX assets exist (telegraphs keep their red ground shape).
		DrawFallback(World, Cue, Forward);
	}
}
