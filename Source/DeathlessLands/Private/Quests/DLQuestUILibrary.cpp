#include "Quests/DLQuestUILibrary.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Engine/Engine.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLExplorationComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	struct FGroupInfo { FText Name; int32 Order; };

	FGroupInfo GroupOf(const FQuestRow& Q, const UDLQuestDatabase& DB)
	{
		switch (Q.Marker)
		{
		case EQuestMarker::Yellow: return { NSLOCTEXT("DLQuestUI", "Campaign", "Campaign"), 0 };
		case EQuestMarker::Red: return { NSLOCTEXT("DLQuestUI", "Red", "Ultimate"), 1 };
		case EQuestMarker::Black: return { NSLOCTEXT("DLQuestUI", "Black", "The Second Breath"), 2 };
		case EQuestMarker::Green: return { NSLOCTEXT("DLQuestUI", "Side", "Side"), 3 };
		case EQuestMarker::Blue:
		{
			const FDLQuestNPCRow* N = DB.FindNPC(Q.Giver);
			// The shared board row uses Town '*' (every town): show the quest's own region then.
			const bool bQuestUIRealTown = N && !N->Town.IsNone() && N->Town != FName(TEXT("*"));
			const FText Town = bQuestUIRealTown ? UDLQuestUILibrary::GetDisplayName(nullptr, N->Town) : UDLQuestUILibrary::GetDisplayName(nullptr, Q.Region);
			return { FText::Format(NSLOCTEXT("DLQuestUI", "Board", "Town board · {0}"), Town), 4 };
		}
		}
		return { FText::GetEmpty(), 5 };
	}

	FText VerbFor(FName Type)
	{
		static const TMap<FName, FText> Verbs = {
			{ TEXT("Kill"), NSLOCTEXT("DLQuestUI", "VKill", "Kill") },
			{ TEXT("KillTag"), NSLOCTEXT("DLQuestUI", "VKillTag", "Slay") },
			{ TEXT("DefeatBoss"), NSLOCTEXT("DLQuestUI", "VBoss", "Defeat") },
			{ TEXT("Talk"), NSLOCTEXT("DLQuestUI", "VTalk", "Talk to") },
			{ TEXT("Reach"), NSLOCTEXT("DLQuestUI", "VReach", "Reach") },
			{ TEXT("Discover"), NSLOCTEXT("DLQuestUI", "VDiscover", "Discover") },
			{ TEXT("Attune"), NSLOCTEXT("DLQuestUI", "VAttune", "Attune") },
			{ TEXT("Collect"), NSLOCTEXT("DLQuestUI", "VCollect", "Collect") },
			{ TEXT("Interact"), NSLOCTEXT("DLQuestUI", "VInteract", "Use") },
			{ TEXT("Climb"), NSLOCTEXT("DLQuestUI", "VClimb", "Climb") },
			{ TEXT("Glide"), NSLOCTEXT("DLQuestUI", "VGlide", "Glide to") },
			{ TEXT("Dive"), NSLOCTEXT("DLQuestUI", "VDive", "Dive at") },
			{ TEXT("Break"), NSLOCTEXT("DLQuestUI", "VBreak", "Break") },
			{ TEXT("ClearDungeon"), NSLOCTEXT("DLQuestUI", "VClear", "Clear") },
			{ TEXT("ClearRaid"), NSLOCTEXT("DLQuestUI", "VRaid", "Clear the raid") },
			{ TEXT("CloseBreach"), NSLOCTEXT("DLQuestUI", "VBreach", "Close") },
			{ TEXT("Survive"), NSLOCTEXT("DLQuestUI", "VSurvive", "Survive") },
			{ TEXT("Defend"), NSLOCTEXT("DLQuestUI", "VDefend", "Defend") },
			{ TEXT("Escort"), NSLOCTEXT("DLQuestUI", "VEscort", "Escort") },
			{ TEXT("Use"), NSLOCTEXT("DLQuestUI", "VUse", "Use") },
			{ TEXT("Equip"), NSLOCTEXT("DLQuestUI", "VEquip", "Equip") },
			{ TEXT("CastReturn"), NSLOCTEXT("DLQuestUI", "VReturn", "Cast the Return Spell to") },
			{ TEXT("WaitForNight"), NSLOCTEXT("DLQuestUI", "VNight", "Wait for nightfall") },
			{ TEXT("WaitForWeather"), NSLOCTEXT("DLQuestUI", "VWeather", "Wait for") },
			{ TEXT("Choice"), NSLOCTEXT("DLQuestUI", "VChoice", "Decide") },
			{ TEXT("ReachLevel"), NSLOCTEXT("DLQuestUI", "VLevel", "Reach level") },
			{ TEXT("Emote"), NSLOCTEXT("DLQuestUI", "VEmote", "Emote:") },
		};
		const FText* V = Verbs.Find(Type);
		return V ? *V : FText::FromName(Type);
	}
}

FLinearColor UDLQuestUILibrary::GetMarkerColour(EQuestMarker Type)
{
	switch (Type)
	{
	case EQuestMarker::Yellow: return FLinearColor::FromSRGBColor(FColor(0xF2, 0xD1, 0x4B));
	case EQuestMarker::Green: return FLinearColor::FromSRGBColor(FColor(0x6F, 0xD3, 0x6F));
	case EQuestMarker::Blue: return FLinearColor::FromSRGBColor(FColor(0x5A, 0xA8, 0xFF));
	case EQuestMarker::Red: return FLinearColor::FromSRGBColor(FColor(0xFF, 0x3B, 0x30));
	case EQuestMarker::Black: return FLinearColor::FromSRGBColor(FColor(0x16, 0x14, 0x1A));
	}
	return FLinearColor::White;
}

void UDLQuestUILibrary::GetGlowParams(EQuestMarker Type, bool& bGlow, FLinearColor& Base, FLinearColor& Shine, float& ShinePeriod, float& PulsePeriod, float& Flicker)
{
	Base = GetMarkerColour(Type);
	bGlow = Type == EQuestMarker::Yellow || Type == EQuestMarker::Red;
	Shine = Type == EQuestMarker::Red ? FLinearColor::FromSRGBColor(FColor(0xFF, 0xD0, 0xA0)) : FLinearColor::FromSRGBColor(FColor(0xFF, 0xFB, 0xE6));
	ShinePeriod = Type == EQuestMarker::Red ? 2.6f : 3.2f;
	PulsePeriod = Type == EQuestMarker::Red ? 1.1f : 2.0f;
	Flicker = Type == EQuestMarker::Red ? 1.f : 0.f;
}

FText UDLQuestUILibrary::GetDisplayName(const UObject* WorldContext, FName Id)
{
	if (Id.IsNone()) return FText::GetEmpty();
	const UDLQuestDatabase* DB = WorldContext ? UDLQuestDatabase::Get(WorldContext) : nullptr;
	if (!DB && GEngine)
	{
		// Called without context (group names): use any game world.
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.World() && Ctx.World()->IsGameWorld()) { DB = UDLQuestDatabase::Get(Ctx.World()); break; }
		}
	}
	if (!DB) return FText::FromName(Id);
	if (const FDLQuestNPCRow* N = DB->FindNPC(Id)) return N->NPCName;
	if (const FWorldLocationsRow* L = DB->FindLocation(Id)) return FText::FromString(L->LocationName);
	if (const FDLWaystoneRow* W = DB->FindWaystone(Id)) return W->TownName;
	if (const FDLQuestPOIRow* P = DB->FindPOI(Id)) return P->DisplayName;
	if (DB->FindQuest(Id)) return DB->GetQuestName(Id);
	// Mob_Bandit -> "Bandit", Item_WarHorn -> "War Horn"
	FString S = Id.ToString();
	int32 Under;
	if (S.FindChar(TEXT('_'), Under)) S = S.RightChop(Under + 1);
	S = FName::NameToDisplayString(S, false);
	return DLLoc::T(S);   // localization_sk
}

FText UDLQuestUILibrary::DescribeObjective(const UObject* WorldContext, const FQuestObjective& O, int32 Current)
{
	const FText Target = GetDisplayName(WorldContext, O.Target);
	FText Base;
	if (O.Type == TEXT("WaitForNight")) Base = VerbFor(O.Type);
	else if (O.Type == TEXT("ReachLevel")) Base = FText::Format(NSLOCTEXT("DLQuestUI", "Lvl", "{0} {1}"), VerbFor(O.Type), FText::FromName(O.Target));
	else Base = FText::Format(NSLOCTEXT("DLQuestUI", "Obj", "{0} {1}"), VerbFor(O.Type), Target);
	if (O.Count > 1) return FText::Format(NSLOCTEXT("DLQuestUI", "ObjCount", "{0} {1}/{2}"), Base, Current, O.Count);
	return Base;
}

FDLQuestJournalEntry UDLQuestUILibrary::MakeJournalEntry(const UObject* WorldContext, FName QuestId)
{
	FDLQuestJournalEntry E;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(WorldContext);
	const UDLQuestComponent* QC = UDLQuestComponent::GetLocal(WorldContext);
	const FQuestRow* Q = DB ? DB->FindQuest(QuestId) : nullptr;
	if (!Q) return E;
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(WorldContext);

	FDLQuestProgress P;
	const bool bActive = QC && QC->GetProgress(QuestId, P);
	const int32 HeroLevel = QC ? QC->GetHeroLevel() : 1;

	E.QuestId = QuestId;
	E.Name = Q->QuestName;
	E.Marker = Q->Marker;
	E.State = QC ? QC->GetQuestState(QuestId) : EDLQuestState::Available;
	E.Level = bActive ? P.QuestLevel : (Q->LevelMode == EQuestLevelMode::Synced ? HeroLevel : Q->RecLevel);
	E.UnlockLevel = Q->UnlockLevel;
	E.PartySize = Q->PartySize;
	E.bTracked = bActive && P.bTracked;
	E.bRepeatable = Q->Repeatable;
	E.GiverName = DB->GetNPCName(Q->Giver);
	E.Region = Q->Region;
	E.Summary = Q->Summary;
	E.RewardLevels = Q->Rewards.XPFrac;
	E.RewardXP = DB->GetQuestXP(QuestId, E.Level, HeroLevel);
	E.GoldMin = Q->Rewards.GoldMin;
	E.GoldMax = Q->Rewards.GoldMax;
	E.LootTable = Q->Rewards.LootTable;
	E.Unlocks = DB->GetUnlocks(QuestId);
	E.Colour = GetMarkerColour(Q->Marker);
	E.bGlowText = Q->Marker == EQuestMarker::Yellow || Q->Marker == EQuestMarker::Red;
	E.bCanAbandon = Q->Marker != EQuestMarker::Yellow;
	const FGroupInfo G = GroupOf(*Q, *DB);
	E.Group = G.Name;
	E.GroupOrder = G.Order;

	for (int32 i = 0; i < Q->Objectives.Num(); ++i)
	{
		const FQuestObjective& O = Q->Objectives[i];
		FDLQuestObjectiveView V;
		const bool bDone = bActive ? (i < P.Step || P.State == EDLQuestState::ReadyToTurnIn) : (E.State == EDLQuestState::Completed);
		const bool bCur = bActive && i == P.Step && P.State == EDLQuestState::Active;
		V.Current = bDone ? O.Count : (bCur ? P.Count : 0);
		V.Required = O.Count;
		V.bDone = bDone;
		V.bActive = bCur;
		V.Text = DescribeObjective(WorldContext, O, V.Current);
		float R = 0.f;
		V.bHasLocation = W && (W->ResolveLocation(O.Target, V.Location, R) || W->ResolveLocation(O.Location, V.Location, R));
		E.Objectives.Add(V);
	}
	return E;
}

TArray<FDLQuestJournalEntry> UDLQuestUILibrary::BuildJournal(const UObject* WorldContext, int32 Tab)
{
	TArray<FDLQuestJournalEntry> Out;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(WorldContext);
	const UDLQuestComponent* QC = UDLQuestComponent::GetLocal(WorldContext);
	if (!DB || !QC) return Out;

	if (Tab == 0)
	{
		for (const FDLQuestProgress& P : QC->GetActiveQuests()) Out.Add(MakeJournalEntry(WorldContext, P.QuestId));
	}
	else if (Tab == 1)
	{
		TArray<UDLQuestNPCComponent*> NPCs;
		if (const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(WorldContext)) W->GetAllNPCs(NPCs);
		TSet<FName> Seen;
		for (const UDLQuestNPCComponent* N : NPCs)
		{
			TArray<FName> Avail, TurnIn, Locked;
			QC->GetQuestsAtNPC(N->NPCId, Avail, TurnIn, Locked);
			for (const FName& Id : Avail) if (!Seen.Contains(Id)) { Seen.Add(Id); Out.Add(MakeJournalEntry(WorldContext, Id)); }
			for (const FName& Id : Locked) if (!Seen.Contains(Id)) { Seen.Add(Id); Out.Add(MakeJournalEntry(WorldContext, Id)); }
		}
	}
	else
	{
		for (const FName& Id : QC->GetCompletedQuests()) Out.Add(MakeJournalEntry(WorldContext, Id));
	}
	Out.Sort([](const FDLQuestJournalEntry& A, const FDLQuestJournalEntry& B)
	{
		if (A.GroupOrder != B.GroupOrder) return A.GroupOrder < B.GroupOrder;
		if (!A.Group.EqualTo(B.Group)) return A.Group.CompareTo(B.Group) < 0;
		return A.Level < B.Level;
	});
	return Out;
}

TArray<FDLQuestTrackerEntry> UDLQuestUILibrary::BuildTracker(const UObject* WorldContext, int32 MaxEntries)
{
	TArray<FDLQuestTrackerEntry> Out;
	const UDLQuestComponent* QC = UDLQuestComponent::GetLocal(WorldContext);
	const APlayerController* PC = UGameplayStatics::GetPlayerController(WorldContext, 0);
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!QC) return Out;

	for (const FDLQuestProgress& P : QC->GetActiveQuests())
	{
		if (!P.bTracked) continue;
		FDLQuestTrackerEntry T;
		T.Quest = MakeJournalEntry(WorldContext, P.QuestId);
		for (const FDLQuestObjectiveView& V : T.Quest.Objectives) { if (V.bActive) { T.Objective = V; break; } }
		if (P.State == EDLQuestState::ReadyToTurnIn)
		{
			T.Objective.Text = FText::Format(NSLOCTEXT("DLQuestUI", "TurnIn", "Return to {0}"), T.Quest.GiverName);
			float R = 0.f;
			if (const UDLQuestDatabase* DB = UDLQuestDatabase::Get(WorldContext))
			{
				const FQuestRow* Q = DB->FindQuest(P.QuestId);
				const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(WorldContext);
				T.Objective.bHasLocation = Q && W && W->ResolveLocation(Q->Giver, T.Objective.Location, R);
			}
		}
		if (Pawn && T.Objective.bHasLocation)
		{
			T.bHasDistance = true;
			T.Distance_m = FVector::Dist(Pawn->GetActorLocation(), T.Objective.Location) / 100.f;
			const FRotator CamRot = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation() : Pawn->GetActorRotation();
			const FVector To = (T.Objective.Location - Pawn->GetActorLocation()).GetSafeNormal2D();
			const float TargetYaw = To.Rotation().Yaw;
			T.ArrowAngle = FRotator::NormalizeAxis(TargetYaw - CamRot.Yaw);
		}
		Out.Add(T);
	}
	Out.Sort([](const FDLQuestTrackerEntry& A, const FDLQuestTrackerEntry& B)
	{
		if (A.Quest.GroupOrder != B.Quest.GroupOrder) return A.Quest.GroupOrder < B.Quest.GroupOrder;
		return A.Distance_m < B.Distance_m;
	});
	if (Out.Num() > MaxEntries) Out.SetNum(MaxEntries);
	return Out;
}

TArray<FDLQuestMapMarker> UDLQuestUILibrary::BuildMapMarkers(const UObject* WorldContext, bool bIncludeGivers, bool bOnlyTracked)
{
	TArray<FDLQuestMapMarker> Out;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(WorldContext);
	const UDLQuestComponent* QC = UDLQuestComponent::GetLocal(WorldContext);
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(WorldContext);
	const UDLExplorationComponent* Ex = UDLExplorationComponent::GetLocal(WorldContext);
	if (!DB || !QC || !W) return Out;

	// Givers with ! / ? / lock: every NPC with a quest relation, loaded or not (table position when not streamed in).
	if (bIncludeGivers)
	{
		TSet<FName> Givers;
		for (const FName& QId : DB->GetAllQuestIds()) if (const FQuestRow* Q = DB->FindQuest(QId)) Givers.Add(Q->Giver);
		for (const FName& NPC : Givers)
		{
			const FDLNPCMarkerState M = QC->GetMarkerForNPC(NPC);
			if (M.Glyph == EDLMarkerGlyph::None || M.Glyph == EDLMarkerGlyph::Locked) continue;
			FDLQuestMapMarker Mk;
			float R = 0.f;
			if (!W->ResolveLocation(NPC, Mk.Location, R)) continue;
			if (Ex && !Ex->IsRevealedAt(Mk.Location) && M.Glyph != EDLMarkerGlyph::TurnIn) continue;   // fog hides undiscovered givers
			Mk.Type = M.Type; Mk.Glyph = M.Glyph; Mk.QuestId = M.QuestId; Mk.Id = NPC; Mk.Label = DB->GetNPCName(NPC);
			Out.Add(Mk);
		}
	}

	// Current objectives
	for (const FDLQuestProgress& P : QC->GetActiveQuests())
	{
		if (bOnlyTracked && !P.bTracked) continue;
		const FQuestRow* Q = DB->FindQuest(P.QuestId);
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!Q || !O || P.State != EDLQuestState::Active) continue;
		FDLQuestMapMarker Mk;
		float R = 0.f;
		if (!W->ResolveLocation(O->Target, Mk.Location, R) && !W->ResolveLocation(O->Location, Mk.Location, R)) continue;
		Mk.Radius_m = (O->Type == TEXT("Kill") || O->Type == TEXT("KillTag") || O->Type == TEXT("Collect") || O->Type == TEXT("Break")) ? R / 100.f : 0.f;
		Mk.Type = Q->Marker; Mk.Glyph = EDLMarkerGlyph::InProgress; Mk.QuestId = P.QuestId; Mk.Id = O->Target;
		Mk.Label = DescribeObjective(WorldContext, *O, P.Count);
		Mk.bTracked = P.bTracked;
		Out.Add(Mk);
	}

	// Waystones (Return Spell side panel uses the same list)
	for (const FName& Id : DB->GetAllWaystoneIds())
	{
		const FDLWaystoneRow* Row = DB->FindWaystone(Id);
		if (!Row) continue;
		FDLQuestMapMarker Mk;
		Mk.Location = Row->GetLocation();
		Mk.Id = Id;
		Mk.Label = Row->TownName;
		Mk.bWaystone = true;
		Mk.bAttuned = Ex && Ex->IsWaystoneAttuned(Id);
		Out.Add(Mk);
	}
	return Out;
}

bool UDLQuestUILibrary::GetEnemyKillMarker(const UObject* WorldContext, const FDLQuestKillInfo& Enemy, EQuestMarker& OutType, FText& OutCounter, bool& bOutBoss, bool& bOutNamed)
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(WorldContext);
	const UDLQuestComponent* QC = UDLQuestComponent::GetLocal(WorldContext);
	if (!DB || !QC) return false;
	TArray<FName> Candidates;
	UDLQuestEvents::GetKillTargets(Enemy, Candidates);
	for (const FDLQuestProgress& P : QC->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!O || !(O->Type == TEXT("Kill") || O->Type == TEXT("KillTag") || O->Type == TEXT("DefeatBoss"))) continue;
		if (!Candidates.Contains(O->Target)) continue;
		const FQuestRow* Q = DB->FindQuest(P.QuestId);
		OutType = Q ? Q->Marker : EQuestMarker::Green;
		bOutBoss = O->Type == TEXT("DefeatBoss");
		bOutNamed = !Enemy.NamedId.IsNone() && O->Target == Enemy.NamedId;
		OutCounter = O->Count > 1 ? FText::Format(NSLOCTEXT("DLQuestUI", "KillCount", "{0}/{1}"), P.Count, O->Count) : FText::GetEmpty();
		return true;
	}
	return false;
}
