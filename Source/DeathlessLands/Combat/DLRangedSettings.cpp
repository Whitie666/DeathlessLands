#include "Combat/DLRangedSettings.h"
#include "Engine/StaticMesh.h"
#include "NiagaraSystem.h"

UDLRangedSettings::UDLRangedSettings()
{
	auto AddWeapon = [this](EDLWeaponType Type, EDLArrowWeaponKind Kind, float Speed, float Gravity, int32 Pierce, float Scale)
	{
		FDLArrowWeaponTuning& T = Weapons.AddDefaulted_GetRef();
		T.Weapon = Type;
		T.Kind = Kind;
		T.Speed = Speed;
		T.GravityScale = Gravity;
		T.PowerShotPierce = Pierce;
		T.ArrowScale = Scale;
	};
	AddWeapon(EDLWeaponType::Shortbow,     EDLArrowWeaponKind::Bow,      4400.f, 0.55f, 1, 0.9f);
	AddWeapon(EDLWeaponType::Longbow,      EDLArrowWeaponKind::Bow,      6200.f, 0.45f, 3, 1.1f);
	AddWeapon(EDLWeaponType::Crossbow,     EDLArrowWeaponKind::Crossbow, 6800.f, 0.35f, 2, 0.6f);
	AddWeapon(EDLWeaponType::HandCrossbow, EDLArrowWeaponKind::Crossbow, 5000.f, 0.4f,  0, 0.45f);

	auto AddSkill = [this](const TCHAR* Id, int32 Pierce, float SpeedMult, float GravityMult, float SpreadDeg)
	{
		FDLSkillArrowTuning& T = SkillArrows.AddDefaulted_GetRef();
		T.SkillId = FName(Id);
		T.Pierce = Pierce;
		T.SpeedMult = SpeedMult;
		T.GravityMult = GravityMult;
		T.SpreadDeg = SpreadDeg;
	};
	AddSkill(TEXT("RapidFire"),    0, 1.f,   1.f,  6.f);
	AddSkill(TEXT("PiercingShot"), 5, 1.25f, 0.5f, -1.f);
	AddSkill(TEXT("SnipersMark"),  0, 1.5f,  0.2f, -1.f);
	AddSkill(TEXT("Volley"),       0, 1.f,   1.f,  28.f);
	AddSkill(TEXT("SiegeBolt"),    1, 0.9f,  1.2f, -1.f);
	AddSkill(TEXT("QuickDraw"),    0, 1.1f,  1.f,  4.f);
	AddSkill(TEXT("BounceBolt"),   1, 1.f,   1.f,  24.f);
	AddSkill(TEXT("ExplosiveBolt"), 0, 1.f,  1.f,  -1.f);
	AddSkill(TEXT("PinningShot"),  0, 1.f,   1.f,  -1.f);
	AddSkill(TEXT("SmokeBolt"),    0, 1.f,   1.f,  -1.f);

	// Fix pack "bows_effects": what each bow spell does besides damage (DT_StatusEffects rows; durations from the table).
	auto SetEffect = [this](const TCHAR* Id, const TCHAR* Status, float Chance, float Sequence)
	{
		for (FDLSkillArrowTuning& T : SkillArrows)
		{
			if (T.SkillId == FName(Id))
			{
				T.Status = Status ? FName(Status) : NAME_None;
				T.StatusChance = Chance;
				T.SequenceInterval = Sequence;
			}
		}
	};
	SetEffect(TEXT("RapidFire"),     nullptr,          100.f, 0.12f);  // 3 arrows one after another
	SetEffect(TEXT("PinningShot"),   TEXT("Root"),     100.f, 0.f);    // pinned to the ground, 2 s
	SetEffect(TEXT("SmokeBolt"),     TEXT("Blind"),    100.f, 0.f);    // everyone in the smoke misses 30%, 3 s
	SetEffect(TEXT("SnipersMark"),   TEXT("Vulnerable"),100.f, 0.f);   // marked: takes +15% damage, 4 s
	SetEffect(TEXT("ExplosiveBolt"), TEXT("Burn"),     100.f, 0.f);    // fire burst sets them burning
	SetEffect(TEXT("SiegeBolt"),     TEXT("Stagger"),  100.f, 0.f);    // interrupts, then the knockback
	SetEffect(TEXT("BounceBolt"),    TEXT("Slow"),      35.f, 0.f);

	ArrowMesh = FSoftObjectPath(TEXT("/Game/ParagonSparrow/FX/Meshes/Heroes/Sparrow/Abilities/SM_Sparrow_Arrow.SM_Sparrow_Arrow"));

	auto AddTrail = [this](EDLElement Element, const TCHAR* Name)
	{
		FDLArrowTrail& T = Trails.AddDefaulted_GetRef();
		T.Element = Element;
		T.Trail = FSoftObjectPath(FString::Printf(TEXT("/Game/ArrowTrail/FX/%s.%s"), Name, Name));
	};
	AddTrail(EDLElement::Physical,  TEXT("NS_ArrowTrail_Basic"));
	AddTrail(EDLElement::Fire,      TEXT("NS_ArrowTrail_Fire"));
	AddTrail(EDLElement::Cold,      TEXT("NS_ArrowTrail_Ice"));
	AddTrail(EDLElement::Lightning, TEXT("NS_ArrowTrail_Magic_2"));
	AddTrail(EDLElement::Poison,    TEXT("NS_ArrowTrail_Nature"));
	AddTrail(EDLElement::Shadow,    TEXT("NS_ArrowTrail_Magic"));
	AddTrail(EDLElement::Holy,      TEXT("NS_ArrowTrail_Holy"));

	// Sparrow's aimed shot, retargeted to the hero by Tools/bows/Run_BowAnims.bat.
	DrawClip  = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/RMB_Drawback.RMB_Drawback"));
	LooseClip = FSoftObjectPath(TEXT("/Game/Hero/Animations/Sparrow/RMB_Fire.RMB_Fire"));

	// Fix pack "crossbow_aim": Wraith (rifle) and Belica (pistol), retargeted by Tools/bows/Run_CrossbowAnims.bat.
	CrossbowAimClip           = FSoftObjectPath(TEXT("/Game/Hero/Animations/Wraith/Ability_RMB_Start.Ability_RMB_Start"));
	CrossbowFireClip          = FSoftObjectPath(TEXT("/Game/Hero/Animations/Wraith/Fire_A_Slow.Fire_A_Slow"));
	CrossbowPowerFireClip     = FSoftObjectPath(TEXT("/Game/Hero/Animations/Wraith/Fire_Snipe_A_Slow.Fire_Snipe_A_Slow"));
	HandCrossbowFireClip      = FSoftObjectPath(TEXT("/Game/Hero/Animations/Belica/Primary_Fire_Med.Primary_Fire_Med"));
	HandCrossbowPowerFireClip = FSoftObjectPath(TEXT("/Game/Hero/Animations/Belica/Primary_Fire_Slow.Primary_Fire_Slow"));
}

const FDLArrowWeaponTuning* UDLRangedSettings::FindWeapon(EDLWeaponType Type) const
{
	if (Type == EDLWeaponType::None)
	{
		return nullptr;
	}
	return Weapons.FindByPredicate([Type](const FDLArrowWeaponTuning& T) { return T.Weapon == Type; });
}

const FDLSkillArrowTuning* UDLRangedSettings::FindSkillArrow(FName SkillId) const
{
	if (SkillId.IsNone())
	{
		return nullptr;
	}
	return SkillArrows.FindByPredicate([SkillId](const FDLSkillArrowTuning& T) { return T.SkillId == SkillId; });
}

FSoftObjectPath UDLRangedSettings::FindTrail(EDLElement Element) const
{
	const FDLArrowTrail* Found = Trails.FindByPredicate([Element](const FDLArrowTrail& T) { return T.Element == Element; });
	if (!Found)
	{
		Found = Trails.FindByPredicate([](const FDLArrowTrail& T) { return T.Element == EDLElement::Physical; });
	}
	return Found ? Found->Trail : FSoftObjectPath();
}

namespace DLRangedPrivate
{
	/** Loads once; a path that does not load is remembered so the miss is not repeated every shot. */
	UObject* LoadCached(const FSoftObjectPath& Path)
	{
		if (Path.IsNull())
		{
			return nullptr;
		}
		static TMap<FSoftObjectPath, TWeakObjectPtr<UObject>> Loaded;
		static TSet<FSoftObjectPath> Missing;
		if (const TWeakObjectPtr<UObject>* Found = Loaded.Find(Path))
		{
			if (Found->IsValid())
			{
				return Found->Get();
			}
		}
		if (Missing.Contains(Path))
		{
			return nullptr;
		}
		UObject* Object = Path.TryLoad();
		if (Object)
		{
			Loaded.Add(Path, Object);
		}
		else
		{
			Missing.Add(Path);
			UE_LOG(LogTemp, Warning, TEXT("[DLRanged] asset not found: %s"), *Path.ToString());
		}
		return Object;
	}
}

UStaticMesh* UDLRangedSettings::LoadArrowMesh()
{
	return Cast<UStaticMesh>(DLRangedPrivate::LoadCached(Get()->ArrowMesh));
}

UNiagaraSystem* UDLRangedSettings::LoadTrail(EDLElement Element)
{
	return Cast<UNiagaraSystem>(DLRangedPrivate::LoadCached(Get()->FindTrail(Element)));
}

namespace DLRanged
{
	EDLArrowWeaponKind KindOf(EDLWeaponType Type)
	{
		const FDLArrowWeaponTuning* Tuning = UDLRangedSettings::Get()->FindWeapon(Type);
		return Tuning ? Tuning->Kind : EDLArrowWeaponKind::None;
	}

	FVector SolveLaunchDirection(const FVector& From, const FVector& To, float Speed, float GravityZ)
	{
		const FVector Delta = To - From;
		const FVector Straight = Delta.GetSafeNormal();
		const float G = FMath::Abs(GravityZ);
		const float X = Delta.Size2D();
		if (Straight.IsNearlyZero())
		{
			return FVector::ForwardVector;
		}
		if (G < 1.f || X < 10.f || Speed < 1.f)
		{
			return Straight;
		}
		const float V2 = Speed * Speed;
		const float Y = Delta.Z;
		const float Disc = V2 * V2 - G * (G * X * X + 2.f * Y * V2);
		const FVector Flat = FVector(Delta.X, Delta.Y, 0.f).GetSafeNormal();
		// Out of reach: the 45 degree lob gets closest.
		const float Tan = Disc >= 0.f ? (V2 - FMath::Sqrt(Disc)) / (G * X) : 1.f;
		const float Angle = FMath::Atan(Tan);
		return (Flat * FMath::Cos(Angle) + FVector::UpVector * FMath::Sin(Angle)).GetSafeNormal();
	}
}
