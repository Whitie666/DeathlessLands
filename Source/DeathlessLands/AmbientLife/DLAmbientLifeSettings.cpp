#include "AmbientLife/DLAmbientLifeSettings.h"

#include "Animation/AnimSequenceBase.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"

DEFINE_LOG_CATEGORY(LogDLAmbientLife);

namespace DLAmbientLifeDefaults
{
	const TCHAR* Crow = TEXT("/Game/AnimalVarietyPack/Crow/");
	const TCHAR* BirdMat = TEXT("/Game/DL/AmbientLife/Birds/");

	template <typename T>
	TSoftObjectPtr<T> Asset(const FString& PackagePath)
	{
		const FString Name = FPaths::GetBaseFilename(PackagePath);
		return TSoftObjectPtr<T>(FSoftObjectPath(PackagePath + TEXT(".") + Name));
	}

	TSoftObjectPtr<UAnimSequenceBase> Clip(const TCHAR* Name)
	{
		return Asset<UAnimSequenceBase>(FString(Crow) + TEXT("Animations/ANIM_Crow_") + Name);
	}

	FDLBirdSpecies Bird(const TCHAR* Name, float SMin, float SMax, float Flap, float Glide, float Speed, float CMin, float CMax,
		float CircleChance, float Spacing, float Flutter, float Flee, bool bFloats = false)
	{
		FDLBirdSpecies S;
		S.Name = Name;
		S.Material = Asset<UMaterialInterface>(FString(BirdMat) + TEXT("MI_Bird_") + Name);
		S.ScaleMin = SMin;
		S.ScaleMax = SMax;
		S.FlapRate = Flap;
		S.GlideShare = Glide;
		S.Speed_cms = Speed;
		S.CircleMin_m = CMin;
		S.CircleMax_m = CMax;
		S.CircleChance = CircleChance;
		S.Spacing_m = Spacing;
		S.Flutter = Flutter;
		S.FleeDistance_m = Flee;
		S.bFloats = bFloats;
		return S;
	}

	FDLAmbientSwarm Swarm(const TCHAR* Name, const TCHAR* Path, float Lift, float Scale, float Life)
	{
		FDLAmbientSwarm S;
		S.Name = Name;
		S.Effect = Asset<UFXSystemAsset>(Path);
		S.Lift_m = Lift;
		S.Scale = Scale;
		S.Lifetime_s = Life;
		return S;
	}

	FDLAmbientSpawnKeyword Key(const TCHAR* Word, EDLAmbientKind Kind, const TCHAR* Species, EDLAmbientTime Time = EDLAmbientTime::Always)
	{
		FDLAmbientSpawnKeyword K;
		K.Keyword = Word;
		K.Kind = Kind;
		K.Species = Species;
		K.Time = Time;
		return K;
	}
}

UDLAmbientLifeSettings::UDLAmbientLifeSettings()
{
	using namespace DLAmbientLifeDefaults;

	AmbientLifeTable = Asset<UDataTable>(TEXT("/Game/Data/World/DT_AmbientLife"));

	QualityScale = { 0.35f, 0.6f, 0.85f, 1.f };
	MaxFlocks = { 3, 5, 7, 8 };
	MaxFlockBirds = { 24, 45, 70, 90 };
	MaxPerchedBirds = { 6, 12, 16, 24 };
	MaxSwarms = { 10, 20, 32, 40 };
	MaxPuddles = { 8, 14, 20, 24 };

	BirdMesh = Asset<USkeletalMesh>(FString(Crow) + TEXT("Meshes/SK_Crow"));
	FlyClip = Clip(TEXT("Fly"));
	GlideClip = Clip(TEXT("Glide"));
	TakeOffClip = Clip(TEXT("TakeOff"));
	LandingClip = Clip(TEXT("Landing"));
	HopClip = Clip(TEXT("Hop"));
	IdleClips = { Clip(TEXT("IdleLookAround")), Clip(TEXT("EatSomething")), Clip(TEXT("IdleScratchWing")), Clip(TEXT("IdleStretchWings")) };

	//                 name          scale      flap  glide speed  circle m    circ%  space flutter flee
	Species = {
		Bird(TEXT("Crow"),     0.9f, 1.1f,  1.0f, 0.30f,  900.f, 20.f, 50.f, 0.6f, 2.5f, 0.05f, 9.f),
		Bird(TEXT("Raven"),    1.15f, 1.35f, 0.9f, 0.45f,  950.f, 25.f, 60.f, 0.8f, 3.5f, 0.0f, 11.f),
		Bird(TEXT("Gull"),     1.15f, 1.35f, 0.85f, 0.70f, 1000.f, 30.f, 80.f, 0.7f, 5.f, 0.0f, 10.f, true),
		Bird(TEXT("Songbird"), 0.35f, 0.45f, 2.2f, 0.10f,  800.f, 0.f, 0.f, 0.0f, 1.2f, 0.35f, 6.f),
		Bird(TEXT("Pigeon"),   0.65f, 0.75f, 1.6f, 0.20f,  850.f, 15.f, 35.f, 0.7f, 1.6f, 0.10f, 6.f),
		Bird(TEXT("Owl"),      1.05f, 1.2f,  0.7f, 0.75f,  650.f, 0.f, 0.f, 0.0f, 6.f, 0.0f, 12.f),
		Bird(TEXT("Vulture"),  1.7f, 2.0f,  0.6f, 0.90f,  700.f, 45.f, 90.f, 1.0f, 9.f, 0.0f, 16.f),
		Bird(TEXT("Heron"),    1.5f, 1.7f,  0.6f, 0.50f,  650.f, 0.f, 0.f, 0.0f, 6.f, 0.0f, 14.f),
		Bird(TEXT("Duck"),     0.75f, 0.85f, 1.8f, 0.05f, 1100.f, 0.f, 0.f, 0.0f, 2.f, 0.05f, 8.f, true),
		Bird(TEXT("Parrot"),   0.6f, 0.7f,  1.7f, 0.15f,  900.f, 12.f, 30.f, 0.5f, 1.5f, 0.15f, 7.f),
		Bird(TEXT("Gamebird"), 0.8f, 0.95f, 2.0f, 0.10f,  950.f, 0.f, 0.f, 0.0f, 2.f, 0.10f, 7.f),
		Bird(TEXT("Bat"),      0.3f, 0.4f,  2.6f, 0.0f,   900.f, 10.f, 25.f, 0.9f, 1.5f, 0.6f, 6.f),
	};

	const TCHAR* RSV = TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/");
	const TCHAR* AVP = TEXT("/Game/AdvancedVillagePack/Effects/");
	Swarms = {
		Swarm(TEXT("Butterflies"),   *(FString(RSV) + TEXT("Environment/P_Butterfly")), 0.6f, 1.f, 60.f),
		Swarm(TEXT("Dandelion"),     *(FString(RSV) + TEXT("Environment/P_Dandelion")), 1.0f, 1.f, 60.f),
		Swarm(TEXT("Fireflies"),     *(FString(RSV) + TEXT("Environment/P_Fireflies")), 1.0f, 1.f, 90.f),
		Swarm(TEXT("FishA"),         *(FString(RSV) + TEXT("Environment/P_Fish_A")), 0.f, 1.f, 25.f),
		Swarm(TEXT("FishB"),         *(FString(RSV) + TEXT("Environment/P_Fish_B")), 0.f, 1.f, 25.f),
		Swarm(TEXT("LeafVortex"),    *(FString(RSV) + TEXT("Environment/P_Leaves_Vortex")), 0.2f, 1.f, 30.f),
		Swarm(TEXT("Embers"),        *(FString(RSV) + TEXT("Sparks/P_Embers_A")), 0.5f, 1.f, 60.f),
		Swarm(TEXT("FallingLeaves"), *(FString(AVP) + TEXT("Pfx_FallingLeafs")), 6.f, 1.f, 90.f),
		Swarm(TEXT("Insects"),       *(FString(AVP) + TEXT("Pfx_LightInsects")), 1.2f, 1.f, 60.f),
		Swarm(TEXT("Dust"),          *(FString(AVP) + TEXT("Pfx_DustParticles")), 1.0f, 1.f, 60.f),
		Swarm(TEXT("Mist"),          *(FString(AVP) + TEXT("Pfx_Mist")), 0.3f, 1.f, 120.f),
	};

	const TCHAR* Puddles = TEXT("/Game/JVAD3D_SimpleWaterPuddles/Materials/MI_JVAD3D_SimpleWaterPuddles_");
	for (const TCHAR* L : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D"), TEXT("E"), TEXT("F"), TEXT("G"), TEXT("H") })
	{
		PuddleMaterials.Add(Asset<UMaterialInterface>(FString(Puddles) + L));
	}

	using K = EDLAmbientKind;
	using T = EDLAmbientTime;
	// Longest/most specific words first: the first match wins.
	SpawnKeywords = {
		// Animals that stay walking agents of the spawner (Species empty) come first, so "Ember lizards" stay lizards.
		Key(TEXT("lizard*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("salamander*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("crab*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("turtle*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("snake*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("monkey*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("squirrel*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("frog*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("goat*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("chicken*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("hen"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("cat"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("dog"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("pig"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("hare*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("fox*"), K::Perched, TEXT("")),   // stays a walking agent
		Key(TEXT("vulture"), K::Flock, TEXT("Vulture"), T::Day),
		Key(TEXT("carrion"), K::Flock, TEXT("Vulture"), T::Day),
		Key(TEXT("raven"), K::Perched, TEXT("Raven")),
		Key(TEXT("crow"), K::Perched, TEXT("Crow")),
		Key(TEXT("gull"), K::Flock, TEXT("Gull"), T::DayAndDusk),
		Key(TEXT("puffin"), K::Perched, TEXT("Gull"), T::Day),
		Key(TEXT("pigeon"), K::Perched, TEXT("Pigeon"), T::DayAndDusk),
		Key(TEXT("owl"), K::Perched, TEXT("Owl"), T::NightAndDusk),
		Key(TEXT("heron"), K::Perched, TEXT("Heron"), T::DayAndDusk),
		Key(TEXT("crane"), K::Perched, TEXT("Heron"), T::DayAndDusk),
		Key(TEXT("duck"), K::Perched, TEXT("Duck"), T::DayAndDusk),
		Key(TEXT("geese"), K::Perched, TEXT("Duck"), T::DayAndDusk),
		Key(TEXT("goose"), K::Perched, TEXT("Duck"), T::DayAndDusk),
		Key(TEXT("parrot"), K::Flock, TEXT("Parrot"), T::Day),
		Key(TEXT("pheasant"), K::Perched, TEXT("Gamebird"), T::Day),
		Key(TEXT("grouse"), K::Perched, TEXT("Gamebird"), T::Day),
		Key(TEXT("ptarmigan"), K::Perched, TEXT("Gamebird"), T::Day),
		Key(TEXT("bat"), K::Flock, TEXT("Bat"), T::NightAndDusk),
		Key(TEXT("butterfl*"), K::Swarm, TEXT("Butterflies"), T::Day),
		Key(TEXT("bee"), K::Swarm, TEXT("Insects"), T::Day),
		Key(TEXT("dragonfl*"), K::Swarm, TEXT("Insects"), T::Day),
		Key(TEXT("beetle"), K::Swarm, TEXT("Embers"), T::NightAndDusk),
		Key(TEXT("firefl*"), K::Swarm, TEXT("Fireflies"), T::NightAndDusk),
		Key(TEXT("moth"), K::Swarm, TEXT("Insects"), T::NightAndDusk),
		Key(TEXT("ember"), K::Swarm, TEXT("Embers")),
		Key(TEXT("petal"), K::Swarm, TEXT("Dandelion"), T::Day),
		Key(TEXT("koi"), K::Swarm, TEXT("FishB")),
		Key(TEXT("trout"), K::Swarm, TEXT("FishA"), T::Day),
		Key(TEXT("fish"), K::Swarm, TEXT("FishA"), T::Day),
		Key(TEXT("eel"), K::Swarm, TEXT("FishB"), T::NightAndDusk),
		Key(TEXT("carp"), K::Swarm, TEXT("FishA"), T::Day),
		Key(TEXT("bird*"), K::Perched, TEXT("Songbird"), T::Day),
	};
}

const FDLBirdSpecies* UDLAmbientLifeSettings::FindSpecies(FName Name) const
{
	return Species.FindByPredicate([Name](const FDLBirdSpecies& S) { return S.Name == Name; });
}

const FDLAmbientSwarm* UDLAmbientLifeSettings::FindSwarm(FName Name) const
{
	return Swarms.FindByPredicate([Name](const FDLAmbientSwarm& S) { return S.Name == Name; });
}

const FDLAmbientSpawnKeyword* UDLAmbientLifeSettings::MatchSpawnText(const FString& LowerText) const
{
	// Whole words only: "fish" must not take the "Fisher" crowd, "crow" not "Crowd", "eel" not "Steelworkers".
	// A keyword ending in * matches the start of a word ("butterfl*" = butterfly, butterflies); otherwise the word must
	// be the keyword or its plural (+s / +es).
	TArray<FString> Words;
	FString Word;
	for (const TCHAR C : LowerText)
	{
		if (FChar::IsAlpha(C))
		{
			Word.AppendChar(C);
		}
		else if (!Word.IsEmpty())
		{
			Words.Add(MoveTemp(Word));
			Word.Reset();
		}
	}
	if (!Word.IsEmpty())
	{
		Words.Add(MoveTemp(Word));
	}
	for (const FDLAmbientSpawnKeyword& K : SpawnKeywords)
	{
		if (K.Keyword.IsEmpty())
		{
			continue;
		}
		const bool bPrefix = K.Keyword.EndsWith(TEXT("*"));
		const FString Key = bPrefix ? K.Keyword.LeftChop(1) : K.Keyword;
		for (const FString& W : Words)
		{
			if (bPrefix ? W.StartsWith(Key) : (W == Key || W == Key + TEXT("s") || W == Key + TEXT("es")))
			{
				return &K;
			}
		}
	}
	return nullptr;
}
