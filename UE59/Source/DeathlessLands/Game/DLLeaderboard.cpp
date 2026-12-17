#include "Game/DLLeaderboard.h"
#include "Game/DLPlayerNaming.h"
#include "Characters/DLHeroCharacter.h"
#include "Save/DLHeroProgressSubsystem.h"
#include "Save/DLHeroSaveSettings.h"
#include "Online/DLLauncherHandoff.h"
#include "Online/DLOnlineSettings.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlineUserInterface.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace DLStandings
{
	constexpr int32 Limit = 100;
	constexpr int64 MaxXP = 9007199254740991LL;

	static FString Label(const FString& Raw, const TCHAR* Fallback, int32 Length=24)
	{
		const FString Name = Raw.TrimStartAndEnd();
		FGuid Guid;
		if (DLPlayerNaming::IsPlaceholder(Name) || FGuid::Parse(Name,Guid) || Name.Contains(TEXT("@"))
			|| Name.Contains(TEXT("|")) || Name.Contains(TEXT("://"))) { return Fallback; }
		FString Value;
		for (TCHAR C : Name)
		{
			if (FChar::IsAlnum(C) || C=='-' || C==' ' || C=='_' || C=='.' || C=='\'') { Value.AppendChar(C); }
			if (Value.Len() == Length) { break; }
		}
		return DLPlayerNaming::IsPlaceholder(Value) ? FString(Fallback) : Value;
	}

	// Do not use a raw net id, a Windows username, or the client-supplied hero name as the account.
	static FString AccountFor(APlayerController* PC)
	{
		if (!PC) { return {}; }
		const APlayerState* PS = PC->PlayerState;
		const FUniqueNetIdRepl Id = PS ? PS->GetUniqueId() : FUniqueNetIdRepl();
		if (Id.IsValid() && Id.GetType()!=NAME_None && Id.GetType()!=FName(TEXT("NULL")))
		{
			if (IOnlineSubsystem* Provider = Online::GetSubsystem(PC->GetWorld()))
			{
				const auto Identity = Provider->GetIdentityInterface();
				const auto Users = Provider->GetUserInterface();
				const auto NetId = Id.GetUniqueNetId();
				FString Account;
				if (Users.IsValid() && NetId)
				{
					if (const auto User = Users->GetUserInfo(0,*NetId)) { Account = User->GetDisplayName(); }
				}
				if (Account.IsEmpty() && Identity.IsValid() && NetId) { Account = Identity->GetPlayerNickname(*NetId); }
				if (!Account.IsEmpty() && !Id.ToString().Contains(Account,ESearchCase::CaseSensitive))
				{
					return Label(Account,TEXT(""));
				}
			}
		}
		if (PC->IsLocalController())
		{
			const auto* Launcher = UDLLauncherHandoff::Get(PC);
			if (Launcher && Launcher->GetEpicState()==EDLEpicHandoff::SignedIn)
			{
				return Label(Launcher->GetEpicDisplayName(),TEXT(""));
			}
		}
		return {};
	}

	static FString WeaponFor(const APawn* Body)
	{
		if (const auto* Hero = Cast<ADLHeroCharacter>(Body))
		{
			const FDLLoadout& Held = Hero->GetLoadout();
			FString Name;
			for (EDLWeaponType Type : {Held.MainType,Held.OffType})
			{
				if (Type==EDLWeaponType::None || Type==EDLWeaponType::Count) { continue; }
				if (!Name.IsEmpty()) { Name += TEXT(" + "); }
				Name += DLLoot::WeaponTypeName(Type).ToString();
			}
			return Name.IsEmpty() ? FString(TEXT("Unarmed")) : Name;
		}
		return {};
	}

	static FString LifeKey(const UDLHeroProgressSave& Hero, const FString& Slot)
	{
		// Death can retain the creator hero id. Creation time and death count distinguish restarts.
		const FString Seed = FString::Printf(TEXT("%s/%lld/%d"),*Slot,Hero.CreatedUtc.GetTicks(),Hero.Deaths);
		return FGuid::NewDeterministicGuid(Seed).ToString(EGuidFormats::Digits);
	}

	static bool Ahead(const FDLLeaderboardRow& A,const FDLLeaderboardRow& B)
	{
		if (A.Level!=B.Level) { return A.Level>B.Level; }
		if (A.XP!=B.XP) { return A.XP>B.XP; }
		return A.Character.Compare(B.Character,ESearchCase::IgnoreCase)<0;
	}

	static bool Put(TArray<FDLLeaderboardRow>& Scores,TArray<FString>& Keys,const FString& Key,FDLLeaderboardRow Row)
	{
		const int32 Old = Keys.IndexOfByKey(Key);
		if (Old!=INDEX_NONE)
		{
			FDLLeaderboardRow& Prior = Scores[Old];
			if (Prior.bFallen) { return false; }
			if (Row.Level<Prior.Level || (Row.Level==Prior.Level && Row.XP<Prior.XP))
			{
				if (!Row.bFallen) { return false; }
				Prior.bFallen=true;
				return true;
			}
			if (Row.Account.IsEmpty()) { Row.Account=Prior.Account; }
			if (Row.Weapon.IsEmpty()) { Row.Weapon=Prior.Weapon; }
			if (Row.Level==Prior.Level && Row.XP==Prior.XP && Row.Character.Equals(Prior.Character,ESearchCase::CaseSensitive))
			{
				if (Row.Weapon==Prior.Weapon && Row.Account==Prior.Account && !Row.bFallen) { return false; }
				Prior=MoveTemp(Row);
				return true;
			}
			Keys.RemoveAt(Old,1,EAllowShrinking::No);
			Scores.RemoveAt(Old,1,EAllowShrinking::No);
		}
		if (Row.Account.IsEmpty()) { Row.Account=TEXT("Guest"); }
		if (Row.Weapon.IsEmpty()) { Row.Weapon=TEXT("Unarmed"); }
		const int32 Index=Scores.IndexOfByPredicate([&Row](const FDLLeaderboardRow& Item){return Ahead(Row,Item);});
		if (Index==INDEX_NONE && Scores.Num()==Limit) { return false; }
		const int32 At=Index==INDEX_NONE ? Scores.Num() : Index;
		Keys.Insert(Key,At);
		Scores.Insert(MoveTemp(Row),At);
		if (Scores.Num()>Limit) { Keys.Pop(EAllowShrinking::No); Scores.Pop(EAllowShrinking::No); }
		return true;
	}

	static FString Encode(const FString& Server,const TArray<FDLLeaderboardRow>& Scores,const TArray<FString>* PrivateKeys)
	{
		auto Root=MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("version"),1);
		Root->SetStringField(TEXT("server"),Server);
		Root->SetStringField(TEXT("updatedUtc"),FDateTime::UtcNow().ToIso8601());
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (const FDLLeaderboardRow& Row : Scores)
		{
			auto Item=MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("character"),Row.Character);
			Item->SetStringField(TEXT("account"),Row.Account);
			Item->SetStringField(TEXT("weapon"),Row.Weapon);
			Item->SetNumberField(TEXT("level"),Row.Level);
			Item->SetNumberField(TEXT("xp"),static_cast<double>(Row.XP));
			Item->SetBoolField(TEXT("fallen"),Row.bFallen);
			if (PrivateKeys) { Item->SetStringField(TEXT("run"),(*PrivateKeys)[Rows.Num()]); }
			Rows.Add(MakeShared<FJsonValueObject>(Item));
		}
		Root->SetArrayField(TEXT("rows"),Rows);
		FString Json;
		FJsonSerializer::Serialize(Root,TJsonWriterFactory<>::Create(&Json));
		return Json;
	}

	static bool Decode(const FString& Json,TArray<FDLLeaderboardRow>& Scores,TArray<FString>& Keys)
	{
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Items=nullptr;
		int32 Version=0;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Root) || !Root ||
			!Root->TryGetNumberField(TEXT("version"),Version) || Version!=1 ||
			!Root->TryGetArrayField(TEXT("rows"),Items) || Items->Num()>Limit) { return false; }
		TArray<FDLLeaderboardRow> Temp;
		TArray<FString> Ids;
		for (const auto& Value : *Items)
		{
			const TSharedPtr<FJsonObject>* Object=nullptr;
			FDLLeaderboardRow Row;
			FString Key;
			FGuid Guid;
			if (!Value->TryGetObject(Object) || !Object || !Object->IsValid()) { return false; }
			const auto& O=**Object;
			if (!O.TryGetStringField(TEXT("run"),Key) || !FGuid::ParseExact(Key,EGuidFormats::Digits,Guid) || Ids.Contains(Key)
				|| !O.TryGetStringField(TEXT("character"),Row.Character) || Row.Character.Len()>24
				|| !O.TryGetStringField(TEXT("account"),Row.Account) || Row.Account.Len()>24
				|| !O.TryGetStringField(TEXT("weapon"),Row.Weapon) || Row.Weapon.Len()>48
				|| !O.TryGetNumberField(TEXT("level"),Row.Level) || Row.Level<1
				|| !O.TryGetNumberField(TEXT("xp"),Row.XP) || Row.XP<0 || Row.XP>MaxXP
				|| !O.TryGetBoolField(TEXT("fallen"),Row.bFallen)) { return false; }
			Put(Temp,Ids,Key,Row);
		}
		Scores=MoveTemp(Temp);
		Keys=MoveTemp(Ids);
		return true;
	}

	static bool Store(const FString& Path,const FString& Json,bool bBackup)
	{
		auto& Files=IFileManager::Get();
		Files.MakeDirectory(*FPaths::GetPath(Path),true);
		const FString Tmp=Path+TEXT(".tmp");
		if (!FFileHelper::SaveStringToFile(Json,*Tmp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) { return false; }
		if (bBackup && Files.FileExists(*Path) && Files.Copy(*(Path+TEXT(".prev")),*Path)!=COPY_OK) { return false; }
		return Files.Move(*Path,*Tmp,true,true);
	}
}

void ADLLeaderboardState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLLeaderboardState,Rankings);
}

void ADLLeaderboardState::OnRep_Rankings() { ++Revision; }

void ADLLeaderboardState::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority() && UDLHeroProgressSubsystem::Get(this) && UDLHeroSaveSettings::Get()->bEnabled)
	{
		LoadStandings();
		GetWorldTimerManager().SetTimer(SaveTimer,this,&ADLLeaderboardState::FlushStandings,10.f,true);
	}
}

void ADLLeaderboardState::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(SaveTimer);
	FlushStandings();
	Super::EndPlay(Reason);
}

void ADLLeaderboardState::LoadStandings()
{
	if (bInitialized) { return; }
	bInitialized=true;
	Realm=UDLOnlineSettings::Get()->ServerDisplayName;
	FString OverrideName;
	if (FParse::Value(FCommandLine::Get(),TEXT("DLServerName="),OverrideName)) { Realm=OverrideName; }
	Realm=DLStandings::Label(Realm,TEXT("Hearthspine"),48);
	File=UDLHeroProgressSubsystem::SaveFolder()/TEXT("Leaderboard.json");
	auto& Files=IFileManager::Get();
	const bool bPrimary=Files.FileExists(*File);
	const FString Previous=File+TEXT(".prev");
	bExportPending=true;
	if (!bPrimary && !Files.FileExists(*Previous)) { return; }
	for (const FString& Path : {File,Previous})
	{
		FString Json;
		if (Files.FileSize(*Path)>0 && Files.FileSize(*Path)<1024*1024 && FFileHelper::LoadFileToString(Json,*Path)
			&& DLStandings::Decode(Json,Rankings,Runs))
		{
			if (Path!=File)
			{
				if (bPrimary && !Files.Move(*(File+TEXT(".bad")),*File,true,true)) { bReadOnly=true; }
				bDirty=true;
			}
			++Revision;
			UE_LOG(LogTemp,Display,TEXT("Leaderboard loaded %d saved rankings"),Rankings.Num());
			return;
		}
	}
	bReadOnly=true;
	UE_LOG(LogTemp,Warning,TEXT("Leaderboard unreadable. Preserving existing files."));
}

void ADLLeaderboardState::RecordHero(const UDLHeroProgressSave& Hero,const FString& Slot,APlayerController* PC,const APawn* Body,bool bFinalDeath)
{
	if (!HasAuthority() || !Hero.bHasCombat || Hero.Combat.Level<1 || Slot.IsEmpty()) { return; }
	LoadStandings();
	FDLLeaderboardRow Row;
	Row.Character=DLStandings::Label(Hero.HeroName,TEXT("Hero"));
	if (Row.Character==Hero.PlayerKey) { Row.Character=TEXT("Hero"); }
	Row.Account=DLStandings::AccountFor(PC);
	Row.Weapon=DLStandings::WeaponFor(Body);
	Row.Level=Hero.Combat.Level;
	Row.XP=FMath::Clamp<int64>(Hero.Combat.XP,0,DLStandings::MaxXP);
	Row.bFallen=bFinalDeath;
	if (DLStandings::Put(Rankings,Runs,DLStandings::LifeKey(Hero,Slot),MoveTemp(Row)))
	{
		bDirty=true;
		++Revision;
		ForceNetUpdate();
	}
}

void ADLLeaderboardState::FlushStandings()
{
	if (!HasAuthority() || !bInitialized || bReadOnly) { return; }
	if (bDirty)
	{
		if (!DLStandings::Store(File,DLStandings::Encode(Realm,Rankings,&Runs),true))
		{
			UE_LOG(LogTemp,Warning,TEXT("Could not save server rankings"));
			return;
		}
		bDirty=false;
		bExportPending=true;
	}
	// Only the server operator can enable export. This process never has a GitHub credential.
	if (bExportPending && FParse::Param(FCommandLine::Get(),TEXT("DLLeaderboardExport")))
	{
		const FString Path=FPaths::ProjectSavedDir()/TEXT("Leaderboards/leaderboard.json");
		bExportPending=!DLStandings::Store(Path,DLStandings::Encode(Realm,Rankings,nullptr),false);
		if (bExportPending) { UE_LOG(LogTemp,Warning,TEXT("Could not update leaderboard export")); }
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLStandingsTest,"DeathlessLands.Online.Standings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLStandingsTest::RunTest(const FString&)
{
	using namespace DLStandings;
	TArray<FDLLeaderboardRow> Rows;
	TArray<FString> Keys;
	UDLHeroProgressSave* Hero=NewObject<UDLHeroProgressSave>();
	DLHeroSaveRules::MakeFresh(*Hero,TEXT("key"),0,FGuid::NewGuid(),TEXT("Moss"));
	const FString First=LifeKey(*Hero,TEXT("slot"));
	DLHeroSaveRules::ResetAfterDeath(*Hero);
	const FString Second=LifeKey(*Hero,TEXT("slot"));
	TestNotEqual(TEXT("New life has a fresh ranking"),First,Second);
	FDLLeaderboardRow Row;
	Row.Character=TEXT("Moss");
	Row.Level=12;
	Row.XP=143;
	Row.Account=TEXT("Orchard");
	Row.Weapon=TEXT("Staff");
	Put(Rows,Keys,First,Row);
	TestFalse(TEXT("Rejoin is idempotent"),Put(Rows,Keys,First,Row));
	Row.Weapon=TEXT("Dagger + Sword");
	TestTrue(TEXT("Swap updates a single row"),Put(Rows,Keys,First,Row) && Rows.Num()==1 && Rows[0].Weapon==Row.Weapon);
	Row.bFallen=true;
	Put(Rows,Keys,First,Row);
	Row.bFallen=false;
	Row.XP=144;
	TestFalse(TEXT("A fallen life cannot be overwritten"),Put(Rows,Keys,First,Row));
	Put(Rows,Keys,Second,Row);
	TestTrue(TEXT("XP tiebreak"),Keys.Num()==2 && Keys[0]==Second && Rows[1].bFallen);
	Row.Level=11;
	Row.XP=999;
	TestFalse(TEXT("No regression on stale progress"),Put(Rows,Keys,Second,Row));
	TestEqual(TEXT("Hide emails"),Label(TEXT("player@example.invalid"),TEXT("Guest")),FString(TEXT("Guest")));
	TestEqual(TEXT("Hide ids"),Label(First,TEXT("Guest")),FString(TEXT("Guest")));
	const FString Feed=Encode(TEXT("Realm"),Rows,nullptr);
	TestFalse(TEXT("No private keys in feed"),Feed.Contains(First) || Feed.Contains(Second) || Feed.Contains(TEXT("\"run\"")));
	TArray<FDLLeaderboardRow> Restored;
	TArray<FString> Ids;
	TestTrue(TEXT("Persistence round trip"),Decode(Encode(TEXT("Realm"),Rows,&Keys),Restored,Ids)
		&& Keys==Ids && Restored.Num()==2 && Restored[1].bFallen && Restored[0].XP==144);
	TestFalse(TEXT("Cannot ingest public data as a score"),Decode(Feed,Restored,Ids));
	TestEqual(TEXT("Invalid data preserves source"),Restored.Num(),2);
	for (int32 L=1;L<=125;++L)
	{
		Row.Level=L;
		Put(Rows,Keys,FGuid::NewGuid().ToString(EGuidFormats::Digits),Row);
	}
	TestTrue(TEXT("Best 100 by level"),Rows.Num()==Limit && Keys.Num()==Limit && Rows[0].Level==125 && Rows.Last().Level==26);
	return true;
}
#endif
