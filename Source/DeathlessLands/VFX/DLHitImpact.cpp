// DeathlessLands - fix pack "hit_impacts" (8 Dec 2026). See DLHitImpact.h.
#include "VFX/DLHitImpact.h"

#include "Characters/DLCharacterBase.h"
#include "Characters/DLEnemyCharacter.h"
#include "Audio/DLSoundLibrary.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Scalability.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLHitImpact, Log, All);

namespace
{
	const TCHAR* UserSection = TEXT("DeathlessLands.HitImpactUser");

	FDLHitImpactLook MakeLook(EDLHitImpactKind Kind, const TCHAR* Primary, const TCHAR* Secondary, float PScale, float SScale,
		FLinearColor Flash, float StopAfter = 0.6f)
	{
		FDLHitImpactLook L;
		L.Kind = Kind;
		L.Primary = FSoftObjectPath(Primary ? FString(Primary) : FString());
		L.Secondary = FSoftObjectPath(Secondary ? FString(Secondary) : FString());
		L.PrimaryScale = PScale;
		L.SecondaryScale = SScale;
		L.FlashColor = Flash;
		L.StopAfter = StopAfter;
		return L;
	}

	FDLHitImpactRule MakeRule(const TCHAR* Keywords, EDLHitImpactKind Kind)
	{
		FDLHitImpactRule R;
		R.Keywords = Keywords;
		R.Kind = Kind;
		return R;
	}

	// Words of a name: "Scar Husk" -> scar, husk; "Creature05 (large)" -> creature05, large.
	void SplitWords(const FString& Text, TArray<FString>& Out)
	{
		FString Word;
		for (const TCHAR C : Text)
		{
			if (FChar::IsAlnum(C))
			{
				Word.AppendChar(FChar::ToLower(C));
			}
			else if (!Word.IsEmpty())
			{
				Out.Add(MoveTemp(Word));
				Word.Reset();
			}
		}
		if (!Word.IsEmpty())
		{
			Out.Add(MoveTemp(Word));
		}
	}

	// Pending "stop this pooled system" requests (some pack systems loop). Serial guards against a pooled component that
	// finished early and was handed to a newer impact.
	struct FPendingStop
	{
		TWeakObjectPtr<UFXSystemComponent> Comp;
		double StopAt = 0.0;
		uint32 Serial = 0;
	};
	TArray<FPendingStop> GPendingStops;
	TMap<TWeakObjectPtr<UFXSystemComponent>, uint32> GSerials;
	uint32 GNextSerial = 1;
}

// ------------------------------------------------------------------------------------------------ settings

UDLHitImpactSettings::UDLHitImpactSettings()
{
	using K = EDLHitImpactKind;
	// Owned packs only (Vefects Free Blood, Realistic Starter VFX Pack Vol2, A Surface Footstep, Free Stylized Laser Beam).
	const TCHAR* BloodDir = TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Once/NS_Blood_Splat_Directional_01_Floor_Once.NS_Blood_Splat_Directional_01_Floor_Once");
	const TCHAR* Cone = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Blood/P_Blood_Splat_Cone.P_Blood_Splat_Cone");
	const TCHAR* Black = TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Color_Variations/NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Black.NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Black");
	const TCHAR* Green = TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Color_Variations/NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Green.NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Green");
	const TCHAR* Orange = TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Color_Variations/NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Orange.NS_Blood_Splat_Directional_01_Floor_GS_Pure_02_Orange");
	const TCHAR* Vegetation = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Hit/P_Vegetation.P_Vegetation");
	const TCHAR* Concrete = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Hit/P_Concrete.P_Concrete");
	const TCHAR* IceHit = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Hit/P_Ice.P_Ice");
	const TCHAR* DefaultHit = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Hit/P_Default.P_Default");
	const TCHAR* Sparks = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_Sparks_Surface.PSN_Sparks_Surface");
	const TCHAR* Gravel = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_Gravel_Surface.PSN_Gravel_Surface");
	const TCHAR* IceSurf = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_Ice_Surface.PSN_Ice_Surface");
	const TCHAR* Dust = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_General1_Surface.PSN_General1_Surface");
	const TCHAR* Spirit1 = TEXT("/Game/FreeStylizedLaserBeamVFX/VFX/Hit/NS_Hit_01.NS_Hit_01");
	const TCHAR* Spirit2 = TEXT("/Game/FreeStylizedLaserBeamVFX/VFX/Hit/NS_Hit_02.NS_Hit_02");

	Looks.Add(MakeLook(K::Blood,   BloodDir, Cone,       0.55f, 0.45f, FLinearColor(1.f, 0.32f, 0.28f)));
	Looks.Add(MakeLook(K::Ichor,   Black,    nullptr,    0.55f, 1.f,   FLinearColor(0.6f, 0.8f, 0.5f)));
	Looks.Add(MakeLook(K::Sap,     Green,    Vegetation, 0.5f,  0.6f,  FLinearColor(0.65f, 1.f, 0.5f)));
	Looks.Add(MakeLook(K::Spirit,  Spirit1,  Spirit2,    0.6f,  0.45f, FLinearColor(0.65f, 0.5f, 1.f)));
	Looks.Add(MakeLook(K::Sparks,  Sparks,   DefaultHit, 1.f,   0.5f,  FLinearColor(1.f, 0.85f, 0.5f)));
	Looks.Add(MakeLook(K::Stone,   Concrete, Gravel,     0.6f,  0.8f,  FLinearColor(0.9f, 0.85f, 0.75f)));
	Looks.Add(MakeLook(K::Ice,     IceHit,   IceSurf,    0.6f,  0.8f,  FLinearColor(0.6f, 0.85f, 1.f)));
	Looks.Add(MakeLook(K::Ember,   Sparks,   Orange,     1.f,   0.4f,  FLinearColor(1.f, 0.6f, 0.2f)));
	Looks.Add(MakeLook(K::Neutral, DefaultHit, Dust,     0.6f,  0.8f,  FLinearColor(1.f, 0.9f, 0.85f)));

	// First match wins; a keyword matches the START of a word in "<enemy name> <look name>".
	Rules.Add(MakeRule(TEXT("wisp,spirit,ghost,wraith,phantom,spectre,specter,kitsune,shade,seraph,aetherion,banshee,creature02,creature03,creature04"), K::Spirit));
	Rules.Add(MakeRule(TEXT("frost,ice,snow,glacier,rime,winter,yeti,frozen"), K::Ice));
	Rules.Add(MakeRule(TEXT("ember,cinder,fire,flame,magma,lava,pyre,salamander,infernal,molten,burning,ash"), K::Ember));
	Rules.Add(MakeRule(TEXT("golem,stone,rock,gargoyle,statue,crystal,boulder"), K::Stone));
	Rules.Add(MakeRule(TEXT("knight,armor,armour,iron,steel,construct,automaton,clockwork,brass,cog,sentinel,legion"), K::Sparks));
	Rules.Add(MakeRule(TEXT("treant,tree,bark,thorn,spore,mushroom,fungus,fungal,vine,root,bloom,briar,moss,kapok"), K::Sap));
	Rules.Add(MakeRule(TEXT("husk,zombie,undead,dead,wight,thrall,ghoul,skeleton,bone,barrow,drown,revenant,lich,corpse,grave,possessed,gallows,hollow,restless,choir,organist,bishop,crypt,plague,bloat,mummy,creature05,creature06"), K::Ichor));

	FlashMaterial = FSoftObjectPath(TEXT("/Game/DeathlessLands/VFX/Hit/M_DL_HitFlash.M_DL_HitFlash"));
}

// ------------------------------------------------------------------------------------------------ user choices

int32 FDLHitImpactUser::GetLevel()
{
	int32 V = 2;
	if (GConfig)
	{
		GConfig->GetInt(UserSection, TEXT("Level"), V, GGameUserSettingsIni);
	}
	return FMath::Clamp(V, 0, 2);
}

void FDLHitImpactUser::SetLevel(int32 Level)
{
	if (GConfig)
	{
		GConfig->SetInt(UserSection, TEXT("Level"), FMath::Clamp(Level, 0, 2), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

bool FDLHitImpactUser::GetGore()
{
	bool b = true;
	if (GConfig)
	{
		GConfig->GetBool(UserSection, TEXT("Gore"), b, GGameUserSettingsIni);
	}
	return b;
}

void FDLHitImpactUser::SetGore(bool bOn)
{
	if (GConfig)
	{
		GConfig->SetBool(UserSection, TEXT("Gore"), bOn, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

int32 FDLHitImpactUser::GetEffectiveLevel()
{
	int32 Level = GetLevel();
	if (Level > 1 && Scalability::GetQualityLevels().EffectsQuality <= 0)
	{
		Level = 1;	// Low graphics: small single impacts only
	}
	return Level;
}

// ------------------------------------------------------------------------------------------------ subsystem

UDLHitImpactSubsystem* UDLHitImpactSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLHitImpactSubsystem>() : nullptr;
}

bool UDLHitImpactSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLHitImpactSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	const UDLHitImpactSettings* S = UDLHitImpactSettings::Get();
	if (!S->bEnabled || InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Preload every impact system + the flash material asynchronously: the first hit must not hitch.
	TArray<FSoftObjectPath> Paths;
	for (const FDLHitImpactLook& L : S->Looks)
	{
		if (L.Primary.IsValid()) { Paths.AddUnique(L.Primary); }
		if (L.Secondary.IsValid()) { Paths.AddUnique(L.Secondary); }
	}
	if (S->FlashMaterial.IsValid()) { Paths.AddUnique(S->FlashMaterial); }
	if (Paths.Num() > 0)
	{
		TWeakObjectPtr<UDLHitImpactSubsystem> WeakThis(this);
		PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate::CreateLambda([WeakThis, Paths]()
		{
			if (!WeakThis.IsValid()) { return; }
			int32 Missing = 0;
			for (const FSoftObjectPath& P : Paths)
			{
				if (UObject* O = P.ResolveObject()) { WeakThis->Loaded.Add(O); }
				else { ++Missing; UE_LOG(LogDLHitImpact, Warning, TEXT("Hit impact asset missing (not cooked or renamed): %s"), *P.ToString()); }
			}
			WeakThis->FlashBase = Cast<UMaterialInterface>(UDLHitImpactSettings::Get()->FlashMaterial.ResolveObject());
			UE_LOG(LogDLHitImpact, Log, TEXT("Hit impacts ready: %d assets, %d missing, flash %s"), WeakThis->Loaded.Num(), Missing, WeakThis->FlashBase ? TEXT("on") : TEXT("off (run Tools\\VFXKit\\run_vfx.bat hitflash)"));
		}));
	}

	// One light timer stops looping pack systems after their StopAfter time (pooled components go back to the pool).
	FTimerHandle Handle;
	InWorld.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		const UWorld* W = GetWorld();
		if (!W || GPendingStops.Num() == 0) { return; }
		const double Now = W->GetTimeSeconds();
		for (int32 i = GPendingStops.Num() - 1; i >= 0; --i)
		{
			FPendingStop& P = GPendingStops[i];
			UFXSystemComponent* C = P.Comp.Get();
			if (!C) { GPendingStops.RemoveAtSwap(i); continue; }
			if (Now < P.StopAt) { continue; }
			const uint32* Cur = GSerials.Find(P.Comp);
			if (Cur && *Cur == P.Serial && C->IsActive())
			{
				C->Deactivate();
			}
			GPendingStops.RemoveAtSwap(i);
		}
	}), 0.1f, true);
}

void UDLHitImpactSubsystem::Deinitialize()
{
	if (PreloadHandle.IsValid())
	{
		PreloadHandle->CancelHandle();
		PreloadHandle.Reset();
	}
	GPendingStops.Reset();
	GSerials.Reset();
	LastHitTime.Reset();
	KindCache.Reset();
	Loaded.Reset();
	Super::Deinitialize();
}

const TCHAR* UDLHitImpactSubsystem::KindName(EDLHitImpactKind Kind)
{
	switch (Kind)
	{
	case EDLHitImpactKind::Blood:   return TEXT("Blood");
	case EDLHitImpactKind::Ichor:   return TEXT("Ichor");
	case EDLHitImpactKind::Sap:     return TEXT("Sap");
	case EDLHitImpactKind::Spirit:  return TEXT("Spirit");
	case EDLHitImpactKind::Sparks:  return TEXT("Sparks");
	case EDLHitImpactKind::Stone:   return TEXT("Stone");
	case EDLHitImpactKind::Ice:     return TEXT("Ice");
	case EDLHitImpactKind::Ember:   return TEXT("Ember");
	default:                        return TEXT("Neutral");
	}
}

EDLHitImpactKind UDLHitImpactSubsystem::ResolveKind(const ADLCharacterBase* Victim)
{
	if (!Victim)
	{
		return EDLHitImpactKind::Blood;
	}
	// 1) Explicit actor tag "Impact.<Kind>" (spawners / blueprints can set it).
	for (const FName& Tag : Victim->Tags)
	{
		FString T = Tag.ToString();
		if (T.RemoveFromStart(TEXT("Impact."), ESearchCase::IgnoreCase))
		{
			for (uint8 k = 0; k <= (uint8)EDLHitImpactKind::Neutral; ++k)
			{
				if (T.Equals(KindName((EDLHitImpactKind)k), ESearchCase::IgnoreCase)) { return (EDLHitImpactKind)k; }
			}
		}
	}
	// 2) Heroes bleed red.
	if (Victim->IsHero())
	{
		return EDLHitImpactKind::Blood;
	}
	// 3) Keyword rules on enemy name + look name.
	if (const ADLEnemyCharacter* Enemy = Cast<ADLEnemyCharacter>(Victim))
	{
		TArray<FString> Words;
		SplitWords(Enemy->GetEnemyNameText(), Words);
		SplitWords(Enemy->GetAppliedLookName(), Words);
		for (const FDLHitImpactRule& Rule : UDLHitImpactSettings::Get()->Rules)
		{
			TArray<FString> Keys;
			Rule.Keywords.ParseIntoArray(Keys, TEXT(","), true);
			for (FString& Key : Keys)
			{
				Key.TrimStartAndEndInline();
				if (Key.IsEmpty()) { continue; }
				for (const FString& W : Words)
				{
					if (W.StartsWith(Key, ESearchCase::IgnoreCase)) { return Rule.Kind; }
				}
			}
		}
	}
	// 4) Hit material used by the hit sounds.
	const FName Mat = UDLSoundLibrary::GetHitMaterial(Victim);
	if (Mat == TEXT("Plate") || Mat == TEXT("Mail") || Mat == TEXT("Metal") || Mat == TEXT("Shield")) { return EDLHitImpactKind::Sparks; }
	if (Mat == TEXT("Stone")) { return EDLHitImpactKind::Stone; }
	if (Mat == TEXT("Ethereal")) { return EDLHitImpactKind::Spirit; }
	if (Mat == TEXT("Wood")) { return EDLHitImpactKind::Sap; }
	if (Mat == TEXT("Bone")) { return EDLHitImpactKind::Ichor; }
	return EDLHitImpactKind::Blood;
}

const FDLHitImpactLook* UDLHitImpactSubsystem::FindLook(EDLHitImpactKind Kind) const
{
	for (const FDLHitImpactLook& L : UDLHitImpactSettings::Get()->Looks)
	{
		if (L.Kind == Kind) { return &L; }
	}
	return nullptr;
}

bool UDLHitImpactSubsystem::PassesBudget(const ADLCharacterBase* Victim, int32 Level)
{
	const UWorld* World = GetWorld();
	const UDLHitImpactSettings* S = UDLHitImpactSettings::Get();
	const double Now = World->GetTimeSeconds();
	if (const double* Last = LastHitTime.Find(Victim))
	{
		if (Now - *Last < S->PerTargetInterval) { return false; }
	}
	if (Now - BudgetWindowStart >= 1.0)
	{
		BudgetWindowStart = Now;
		BudgetUsed = 0;
		// Forget dead / old entries now and then.
		for (auto It = LastHitTime.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid() || Now - It->Value > 5.0) { KindCache.Remove(It->Key); It.RemoveCurrent(); }
		}
	}
	const int32 Max = Level >= 2 ? S->MaxPerSecond : FMath::Max(1, S->MaxPerSecond / 2);
	if (BudgetUsed >= Max) { return false; }
	++BudgetUsed;
	LastHitTime.Add(Victim, Now);
	return true;
}

UFXSystemComponent* UDLHitImpactSubsystem::SpawnSystem(const FSoftObjectPath& Path, const FVector& Location, const FRotator& Rotation, float Scale, float StopAfter)
{
	if (!Path.IsValid()) { return nullptr; }
	UObject* Obj = Path.ResolveObject();
	if (!Obj)
	{
		Obj = Path.TryLoad();	// preload not finished yet: load once (later hits find it resident)
		if (Obj) { Loaded.AddUnique(Obj); }
	}
	UWorld* World = GetWorld();
	UFXSystemComponent* Comp = nullptr;
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(Obj))
	{
		Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, NS, Location, Rotation, FVector(Scale), /*bAutoDestroy*/ false,
			/*bAutoActivate*/ true, ENCPoolMethod::AutoRelease, /*bPreCullCheck*/ true);
	}
	else if (UParticleSystem* PS = Cast<UParticleSystem>(Obj))
	{
		Comp = UGameplayStatics::SpawnEmitterAtLocation(World, PS, Location, Rotation, FVector(Scale), /*bAutoDestroy*/ false,
			EPSCPoolMethod::AutoRelease, /*bAutoActivate*/ true);
	}
	if (Comp && StopAfter > 0.f)
	{
		const uint32 Serial = GNextSerial++;
		GSerials.Add(Comp, Serial);
		FPendingStop P;
		P.Comp = Comp;
		P.StopAt = World->GetTimeSeconds() + StopAfter;
		P.Serial = Serial;
		GPendingStops.Add(P);
	}
	return Comp;
}

void UDLHitImpactSubsystem::Flash(ADLCharacterBase* Victim, const FLinearColor& Color, float Alpha)
{
	USkeletalMeshComponent* Mesh = Victim ? Victim->GetMesh() : nullptr;
	if (!Mesh || !FlashBase) { return; }
	UMaterialInterface* Prev = Mesh->GetOverlayMaterial();
	if (Prev && Prev->GetBaseMaterial() == FlashBase->GetBaseMaterial())
	{
		Prev = nullptr;	// a flash is already on: refresh it, restore to "none" afterwards
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FlashBase, Mesh);
	if (!MID) { return; }
	MID->SetVectorParameterValue(TEXT("FlashColor"), Color);
	MID->SetScalarParameterValue(TEXT("FlashAlpha"), Alpha);
	Mesh->SetOverlayMaterial(MID);
	TWeakObjectPtr<USkeletalMeshComponent> WeakMesh(Mesh);
	TWeakObjectPtr<UMaterialInstanceDynamic> WeakMID(MID);
	TWeakObjectPtr<UMaterialInterface> WeakPrev(Prev);
	FTimerHandle H;
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WeakMesh, WeakMID, WeakPrev]()
	{
		if (WeakMesh.IsValid() && WeakMesh->GetOverlayMaterial() == WeakMID.Get())
		{
			WeakMesh->SetOverlayMaterial(WeakPrev.Get());
		}
	}), FMath::Max(0.03f, UDLHitImpactSettings::Get()->FlashSeconds), false);
}

void UDLHitImpactSubsystem::PlayHit(ADLCharacterBase* Victim, const AActor* HitInstigator, bool bCrit)
{
	const UDLHitImpactSettings* S = UDLHitImpactSettings::Get();
	UWorld* World = GetWorld();
	if (!S->bEnabled || !Victim || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const int32 Level = FDLHitImpactUser::GetEffectiveLevel();
	if (Level <= 0)
	{
		return;
	}
	// Distance to the local camera.
	const APlayerController* PC = World->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		if (FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), Victim->GetActorLocation()) > FMath::Square(S->MaxDistanceCm))
		{
			return;
		}
	}
	if (!PassesBudget(Victim, Level))
	{
		return;
	}

	// Kind per target is cached (name/look keyword search is not free); the cache is cleared with the budget map.
	EDLHitImpactKind Kind;
	if (const EDLHitImpactKind* Cached = KindCache.Find(Victim))
	{
		Kind = *Cached;
	}
	else
	{
		Kind = ResolveKind(Victim);
		KindCache.Add(Victim, Kind);
	}
	const bool bLiquid = Kind == EDLHitImpactKind::Blood || Kind == EDLHitImpactKind::Ichor || Kind == EDLHitImpactKind::Sap;
	if (bLiquid && !FDLHitImpactUser::GetGore())
	{
		Kind = EDLHitImpactKind::Neutral;
	}
	const FDLHitImpactLook* Look = FindLook(Kind);
	if (!Look)
	{
		Look = FindLook(EDLHitImpactKind::Blood);
		if (!Look) { return; }
	}

	// Point on the body that faces the attacker, a bit above the capsule centre; spray away from the attacker.
	const UCapsuleComponent* Cap = Victim->GetCapsuleComponent();
	const float Radius = Cap ? Cap->GetScaledCapsuleRadius() : 40.f;
	const float Half = Cap ? Cap->GetScaledCapsuleHalfHeight() : 90.f;
	const FVector Center = Victim->GetActorLocation();
	const AActor* From = HitInstigator;
	if (From && !From->IsA<APawn>() && From->GetOwner() && FVector::DistSquared(From->GetActorLocation(), Center) < FMath::Square(Radius * 1.5f))
	{
		From = From->GetOwner();	// a projectile already inside the target: use its shooter's side
	}
	FVector Dir = From ? (Center - From->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	if (Dir.IsNearlyZero())
	{
		Dir = -Victim->GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector Side = FVector::CrossProduct(Dir, FVector::UpVector);
	const FVector Loc = Center - Dir * Radius * 0.85f
		+ FVector(0.f, 0.f, Half * S->BodyHeightFrac + FMath::FRandRange(-0.08f, 0.08f) * Half)
		+ Side * FMath::FRandRange(-0.25f, 0.25f) * Radius;
	const FRotator Rot = Dir.Rotation();

	// Size follows the target a little (big monsters get bigger splashes), crits are bigger.
	const float BodyScale = FMath::Clamp(Half / 90.f, 0.7f, 2.2f);
	float Scale = BodyScale * (bCrit ? S->CritScale : 1.f) * (Level >= 2 ? 1.f : S->LowScale);

	SpawnSystem(Look->Primary, Loc, Rot, Look->PrimaryScale * Scale, Look->StopAfter);
	if (Level >= 2)
	{
		SpawnSystem(Look->Secondary, Loc, Rot, Look->SecondaryScale * Scale, Look->StopAfter);
		if (!Victim->IsHero())
		{
			Flash(Victim, Look->FlashColor, bCrit ? S->CritFlashAlpha : S->FlashAlpha);
		}
	}
}

// ------------------------------------------------------------------------------------------------ console

static FAutoConsoleCommand GDLHitFXLevel(TEXT("dl.HitFX.Level"), TEXT("Hit effects: 0 = off, 1 = low, 2 = full (saved)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0) { FDLHitImpactUser::SetLevel(FCString::Atoi(*Args[0])); }
		UE_LOG(LogDLHitImpact, Display, TEXT("Hit effects level %d (effective %d), gore %d"), FDLHitImpactUser::GetLevel(), FDLHitImpactUser::GetEffectiveLevel(), FDLHitImpactUser::GetGore() ? 1 : 0);
	}));

static FAutoConsoleCommand GDLHitFXGore(TEXT("dl.HitFX.Gore"), TEXT("Blood and gore: 0 = off (dust instead of blood), 1 = on (saved)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0) { FDLHitImpactUser::SetGore(FCString::Atoi(*Args[0]) != 0); }
		UE_LOG(LogDLHitImpact, Display, TEXT("Blood and gore %d"), FDLHitImpactUser::GetGore() ? 1 : 0);
	}));

// Lists every enemy near the local player with the impact kind it gets, and (with "spawn") plays it on them.
static FAutoConsoleCommandWithWorldAndArgs GDLHitFXTest(TEXT("dl.HitFX.Test"), TEXT("dl.HitFX.Test [spawn]: log the impact kind of enemies within 30 m; 'spawn' plays one hit on each."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World) { return; }
		const APlayerController* PC = World->GetFirstPlayerController();
		const APawn* Me = PC ? PC->GetPawn() : nullptr;
		if (!Me) { return; }
		const bool bSpawn = Args.Num() > 0 && Args[0].Equals(TEXT("spawn"), ESearchCase::IgnoreCase);
		UDLHitImpactSubsystem* Sub = UDLHitImpactSubsystem::Get(World);
		int32 N = 0;
		for (TActorIterator<ADLEnemyCharacter> It(World); It; ++It)
		{
			ADLEnemyCharacter* E = *It;
			if (FVector::Dist(E->GetActorLocation(), Me->GetActorLocation()) > 3000.f) { continue; }
			UE_LOG(LogDLHitImpact, Display, TEXT("  %s (look %s) -> %s"), *E->GetEnemyNameText(), *E->GetAppliedLookName(), UDLHitImpactSubsystem::KindName(UDLHitImpactSubsystem::ResolveKind(E)));
			if (bSpawn && Sub) { Sub->PlayHit(E, Me, (N % 3) == 0); }
			++N;
		}
		UE_LOG(LogDLHitImpact, Display, TEXT("dl.HitFX.Test: %d enemies"), N);
	}));
