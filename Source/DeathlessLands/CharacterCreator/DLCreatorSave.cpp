#include "CharacterCreator/DLCreatorSave.h"
#include "Game/DLPlayerController.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "DeathlessLands.h"

namespace
{
	// -DLMirrorShots plays, dies and makes heroes: it gets its own slot so the player's hero is left alone.
	const TCHAR* GetSlotName()
	{
		static const bool bTestSlot = FParse::Param(FCommandLine::Get(), TEXT("DLMirrorShots"));
		return bTestSlot ? TEXT("DLCreator_MirrorTest") : TEXT("DLCreator");
	}
	TWeakObjectPtr<UDLCreatorSave> GCachedSave;
}

namespace DLCreator
{
	UDLCreatorSave* GetSave()
	{
		if (UDLCreatorSave* Cached = GCachedSave.Get())
		{
			return Cached;
		}
		UDLCreatorSave* Save = nullptr;
		if (UGameplayStatics::DoesSaveGameExist(GetSlotName(), 0))
		{
			Save = Cast<UDLCreatorSave>(UGameplayStatics::LoadGameFromSlot(GetSlotName(), 0));
		}
		if (!Save)
		{
			Save = NewObject<UDLCreatorSave>(GetTransientPackage());
		}
		// One small object for the whole session; rooted so level travel does not collect it.
		Save->AddToRoot();
		GCachedSave = Save;
		return Save;
	}

	void WriteSave()
	{
		if (UDLCreatorSave* Save = GetSave())
		{
			UGameplayStatics::SaveGameToSlot(Save, GetSlotName(), 0);
		}
	}

	bool GetCurrentHero(FDLAppearance& Out)
	{
		const UDLCreatorSave* Save = GetSave();
		return Save && Save->bCurrentAlive && FDLAppearance::Decode(Save->CurrentEncoded, Out);
	}

	void SetCurrentHero(const FDLAppearance& Hero)
	{
		if (UDLCreatorSave* Save = GetSave())
		{
			Save->CurrentEncoded = Hero.Encode();
			Save->LastEditedEncoded = Save->CurrentEncoded;
			Save->bCurrentAlive = true;
			++Save->HeroesCreated;
			WriteSave();
		}
	}

	void MarkCurrentHeroDead()
	{
		UDLCreatorSave* Save = GetSave();
		if (Save && Save->bCurrentAlive)
		{
			Save->bCurrentAlive = false;
			WriteSave();
		}
	}

	void UpdateCurrentHeroLook(const FDLAppearance& Hero)
	{
		UDLCreatorSave* Save = GetSave();
		if (Save && Save->bCurrentAlive)
		{
			Save->CurrentEncoded = Hero.Encode();
			WriteSave();
		}
	}

	FDLAppearance MergeMirrorLook(const FDLAppearance& Current, const FDLAppearance& Wanted)
	{
		FDLAppearance Out = Current;
		Out.Hair = Wanted.Hair;
		Out.HairStyle = Wanted.HairStyle;
		Out.HairColor = Wanted.HairColor;
		Out.HairPartsHidden = Wanted.HairPartsHidden;
		Out.bBrows = Wanted.bBrows;
		// Accessories are Helmet items, not part of the look the mirror changes.
		Out.HairLength = Wanted.HairLength;
		Out.HairThickness = Wanted.HairThickness;
		for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
		{
			Out.HairPartLength[Part] = Wanted.HairPartLength[Part];
			Out.HairPartColor[Part] = Wanted.HairPartColor[Part];
		}
		Out.HairPartOwnColor = Wanted.HairPartOwnColor;
		Out.FacialOwnColor = Wanted.FacialOwnColor;
		Out.BrowColor = Wanted.BrowColor;
		Out.BeardColor = Wanted.BeardColor;
		Out.CopyEyesFrom(Wanted); // eye colour, iris, pupil, sclera, glow, the other eye
		Out.Makeup = Wanted.Makeup;
		Out.BeardStyle = Wanted.BeardStyle;
		Out.BeardLength = Wanted.BeardLength;
		Out.Sanitize();
		return Out;
	}

	void ApplyPartialPreset(FDLAppearance& Target, const FDLAppearance& Source, uint8 Kind)
	{
		switch (Kind)
		{
		case PresetKindFace:
			Target.Face = Source.Face;
			break;
		case PresetKindEyes:
			Target.CopyEyesFrom(Source);
			break;
		case PresetKindMakeup:
			Target.Makeup = Source.Makeup;
			break;
		default:
		{
			const FString KeepName = Target.Name;
			Target = Source;
			Target.Name = KeepName;
			break;
		}
		}
		Target.Sanitize();
	}

	bool ShouldRespawnNow(float Elapsed, bool bChoiceReady, float MinDelay, float Timeout)
	{
		if (Elapsed < MinDelay)
		{
			return false;
		}
		return bChoiceReady || Elapsed >= FMath::Max(Timeout, MinDelay);
	}

	FString GetTravelOption()
	{
		FDLAppearance Hero;
		if (!GetCurrentHero(Hero))
		{
			return FString();
		}
		return FString::Printf(TEXT("?%s=%s"), UrlOption(), *Hero.Encode());
	}

	bool TakeChoiceForController(AController* Controller, FDLAppearance& Out)
	{
		APlayerController* PC = Cast<APlayerController>(Controller);
		if (!PC)
		{
			return false;
		}

		// A request made after joining (new hero after a death) wins over the join URL.
		ADLPlayerController* DLPC = Cast<ADLPlayerController>(PC);
		if (DLPC && !DLPC->GetRequestedHero().IsEmpty())
		{
			const bool bOk = FDLAppearance::Decode(DLPC->GetRequestedHero(), Out);
			DLPC->ClearRequestedHero();
			if (bOk)
			{
				return true;
			}
		}
		if (DLPC)
		{
			if (DLPC->IsJoinHeroUsed())
			{
				return false;
			}
			DLPC->MarkJoinHeroUsed();
		}

		const FString Key = FString::Printf(TEXT("%s="), UrlOption());
		FString Encoded;
		if (const UNetConnection* Connection = PC->GetNetConnection())
		{
			// Remote player: the option arrived in the login URL.
			const FURL Url(nullptr, *Connection->RequestURL, TRAVEL_Absolute);
			Encoded = Url.GetOption(*Key, TEXT(""));
		}
		else if (const UWorld* World = PC->GetWorld())
		{
			// Solo or listen host: the option is on the map URL.
			Encoded = World->URL.GetOption(*Key, TEXT(""));
		}
		return !Encoded.IsEmpty() && FDLAppearance::Decode(Encoded, Out);
	}
}
