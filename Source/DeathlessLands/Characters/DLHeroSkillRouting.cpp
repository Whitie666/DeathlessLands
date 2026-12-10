// DeathlessLands - R5 group 1 (skills-hud): the pack skill bar (UDLSkillComponent) on the hero's keys.
//
// Who owns a key (decided per press, one owner at a time):
//   1..8   -> pack InputID 1..8 when the pack learned a skill there, else prototype slot 0..7
//   Q, E   -> the 1st / 2nd pack weapon spell (InventorySettings WeaponSpellInputs 21..24, legendary excluded),
//             else prototype weapon slot Q / E
//   R      -> pack ultimate (InputID 12; also the paired-ultimate invite) when learned or when the prototype has no
//             ultimate, else prototype ultimate slot
//   9      -> the pack weapon spell that comes from an equipped item's LegendarySpell, else prototype legendary slot
//   0 - =  -> pack skills 9, 10, 11 (the pack bar has 11 learnable slots; 1-8 are the first eight)   [new keys]
//   F5     -> the 3rd non-legendary pack weapon spell (an off-hand with its own spell)                  [new key]
//   V      -> armour set spell (InventorySettings SetSpellInput 25)                                     [new key]
//   K      -> open the next stored card draft / close the open one (settings pack row UI.Skills)        [new binding]
// Prototype UDLGA_Skill specs are granted on PrototypeSkillInputBase + slot (300..311), so pack InputIDs 1..12 are
// never shared and AbilityLocalInputPressed(1..12) only ever fires the pack ability.
#include "Characters/DLHeroCharacter.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLRelicBarComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLAbilityTags.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventorySettings.h"
#include "Input/DLKeybindSubsystem.h"
#include "UI/DLDraftHost.h"
#include "AbilitySystemComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

namespace DLHeroSkillRoutingPrivate
{
	/** Key slots past the 12 skill keys (see header): 12..14 pack skills 9-11, 15 weapon spell 4, 16 set spell. */
	constexpr int32 FirstExtraKeySlot = 12;

	static bool DLHeroSkillRouting_IsDrafting(const ADLHeroCharacter* Hero)
	{
		const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
		return ASC && ASC->HasMatchingGameplayTag(DLAbilityTags::State_Drafting);
	}

	/** Pack weapon spells in key order: Normal = non-legendary (Q, E, F5), Legendary = the equipped item's legendary spell (9). */
	static void DLHeroSkillRouting_SortWeaponSpells(const ADLHeroCharacter* Hero, const UDLSkillComponent* Skills, TArray<int32>& OutNormal, int32& OutLegendary)
	{
		OutNormal.Reset();
		OutLegendary = INDEX_NONE;
		TArray<FName, TInlineAllocator<2>> LegendaryNames;
		if (const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(Hero))
		{
			FDLInventoryEntry Entry;
			if (Inv->GetEquipped(EDLEquipSlot::MainHand, Entry) && !Entry.Item.LegendarySpell.IsNone()) { LegendaryNames.Add(Entry.Item.LegendarySpell); }
			if (Inv->GetEquipped(EDLEquipSlot::OffHand, Entry) && !Entry.Item.LegendarySpell.IsNone()) { LegendaryNames.Add(Entry.Item.LegendarySpell); }
		}
		for (const int32 Id : UDLInventorySettings::Get()->WeaponSpellInputs)
		{
			const FName Skill = Skills->GetSkillInSlot(Id);
			if (Skill.IsNone()) { continue; }
			if (OutLegendary == INDEX_NONE && LegendaryNames.Contains(Skill)) { OutLegendary = Id; }
			else { OutNormal.Add(Id); }
		}
	}
}

int32 ADLHeroCharacter::ResolvePackSkillInput(int32 KeySlot) const
{
	using namespace DLHeroSkillRoutingPrivate;
	const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(this);
	if (!Skills || KeySlot < 0 || KeySlot >= NumPackKeySlots)
	{
		return INDEX_NONE;
	}
	auto Has = [Skills](int32 Id) { return !Skills->GetSkillInSlot(Id).IsNone(); };

	if (KeySlot < 8)
	{
		const int32 Id = UDLSkillComponent::FirstSkillInput + KeySlot;
		return Has(Id) ? Id : INDEX_NONE;
	}
	if (KeySlot == SlotUltimate)
	{
		// The pack ultimate key also sends the paired-ultimate invite, so it owns R whenever the prototype has nothing there.
		return (Has(UDLSkillComponent::UltimateInput) || !GetSkillDefForSlot(SlotUltimate)) ? UDLSkillComponent::UltimateInput : INDEX_NONE;
	}
	if (KeySlot >= FirstExtraKeySlot && KeySlot < FirstExtraKeySlot + 3)
	{
		const int32 Id = UDLSkillComponent::FirstSkillInput + 8 + (KeySlot - FirstExtraKeySlot); // pack skills 9, 10, 11
		return Has(Id) ? Id : INDEX_NONE;
	}
	if (KeySlot == FirstExtraKeySlot + 4)
	{
		const int32 SetId = UDLInventorySettings::Get()->SetSpellInput;
		return Has(SetId) ? SetId : INDEX_NONE;
	}
	TArray<int32> Normal;
	int32 Legendary = INDEX_NONE;
	DLHeroSkillRouting_SortWeaponSpells(this, Skills, Normal, Legendary);
	switch (KeySlot)
	{
	case SlotWeaponQ:   return Normal.IsValidIndex(0) ? Normal[0] : INDEX_NONE;
	case SlotWeaponE:   return Normal.IsValidIndex(1) ? Normal[1] : INDEX_NONE;
	case SlotLegendary: return Legendary;
	case FirstExtraKeySlot + 3: return Normal.IsValidIndex(2) ? Normal[2] : INDEX_NONE;
	default: return INDEX_NONE;
	}
}

int32 ADLHeroCharacter::ResolveSkillBarInputId(int32 KeySlot) const
{
	const int32 Pack = ResolvePackSkillInput(KeySlot);
	if (Pack != INDEX_NONE)
	{
		return Pack;
	}
	return (KeySlot >= 0 && KeySlot < NumSkillSlots) ? PrototypeSkillInputBase + KeySlot : INDEX_NONE;
}

bool ADLHeroCharacter::RoutePackSkillKey(int32 KeySlot)
{
	using namespace DLHeroSkillRoutingPrivate;
	const int32 Id = ResolvePackSkillInput(KeySlot);
	UDLSkillComponent* Skills = Id != INDEX_NONE ? UDLSkillComponent::FindFor(this) : nullptr;
	if (!Skills)
	{
		return false;
	}
	if (DLHeroSkillRouting_IsDrafting(this) || IsDead() || IsDowned())
	{
		return true; // the pack owns the key; a press while drafting / downed does nothing (no buffer)
	}
	if (PackKeyDownInput.Num() != NumPackKeySlots)
	{
		PackKeyDownInput.Init(INDEX_NONE, NumPackKeySlots);
	}
	PackKeyDownInput[KeySlot] = Id; // the release goes to the same InputID even if the bar changed meanwhile
	Skills->InputPressed(Id);
	return true;
}

void ADLHeroCharacter::Input_SkillKeyReleased(int32 KeySlot)
{
	if (!PackKeyDownInput.IsValidIndex(KeySlot) || PackKeyDownInput[KeySlot] == INDEX_NONE)
	{
		return;
	}
	const int32 Id = PackKeyDownInput[KeySlot];
	PackKeyDownInput[KeySlot] = INDEX_NONE;
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(this))
	{
		Skills->InputReleased(Id);
	}
}

void ADLHeroCharacter::Input_PackExtraPressed(int32 Index)
{
	if (IsDead() || IsDowned())
	{
		return;
	}
	const int32 KeySlot = DLHeroSkillRoutingPrivate::FirstExtraKeySlot + Index;
	if (!RoutePackSkillKey(KeySlot))
	{
		static const TCHAR* const Hints[] = { TEXT("No skill learned in slot 9 yet"), TEXT("No skill learned in slot 10 yet"), TEXT("No skill learned in slot 11 yet"),
			TEXT("No fourth weapon spell equipped"), TEXT("No full armour set spell") };
		if (Index >= 0 && Index < UE_ARRAY_COUNT(Hints))
		{
			AddLocalLog(Hints[Index], FLinearColor(0.7f, 0.7f, 0.7f));
		}
	}
}

void ADLHeroCharacter::Input_OpenDraft()
{
	if (IsDead())
	{
		return;
	}
	if (UDLDraftHostComponent* Host = FindComponentByClass<UDLDraftHostComponent>())
	{
		Host->ToggleDraft();
	}
	else if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(this))
	{
		Skills->RequestOpenNextDraft();
	}
}

void ADLHeroCharacter::SetupPackSkillInput(UEnhancedInputComponent* Input, UDLKeybindSubsystem* Keys)
{
	if (!Input)
	{
		return;
	}
	PackKeyDownInput.Init(INDEX_NONE, NumPackKeySlots);

	// Actions for the new keys (built once per hero; not rebindable until rows exist in DT_InputActions, see _REPORT.md).
	if (IA_PackExtras.Num() == 0)
	{
		static const TCHAR* const Names[] = { TEXT("IA_DLSkillExtra09"), TEXT("IA_DLSkillExtra10"), TEXT("IA_DLSkillExtra11"), TEXT("IA_DLWeaponSpell4"), TEXT("IA_DLSetSpell") };
		for (const TCHAR* Name : Names)
		{
			UInputAction* Action = NewObject<UInputAction>(this, FName(Name));
			Action->ValueType = EInputActionValueType::Boolean;
			Action->bConsumeInput = false; // like the other extras: never swallow a key a pack action was rebound to
			IA_PackExtras.Add(Action);
		}
		IA_OpenDraft = NewObject<UInputAction>(this, TEXT("IA_DLOpenDraft"));
		IA_OpenDraft->ValueType = EInputActionValueType::Boolean;
		IA_OpenDraft->bConsumeInput = false;
	}

	// The pack IMC_Default already has UI.Skills (IA_UI_Skills) on K: use it, so Settings > Keybinds can move it.
	const UInputAction* PackDraftAction = (bUsingPackInput && Keys) ? Keys->FindGameplayAction(TEXT("IA_UI_Skills")) : nullptr;
	// Rebindable versions of the extra keys once Tools/g1_add_skill_keybind_rows.py added them to IMC_Skills + DT_InputActions.
	static const TCHAR* const PackExtraNames[] = { TEXT("IA_Skill13"), TEXT("IA_Skill14"), TEXT("IA_Skill15"), TEXT("IA_WeaponSpell4"), TEXT("IA_SetSpell") };
	const UInputAction* ExtraActions[UE_ARRAY_COUNT(PackExtraNames)] = {};
	for (int32 i = 0; i < UE_ARRAY_COUNT(PackExtraNames); ++i)
	{
		const UInputAction* PackAction = (bUsingPackInput && Keys) ? Keys->FindGameplayAction(PackExtraNames[i]) : nullptr;
		ExtraActions[i] = PackAction ? PackAction : (IA_PackExtras.IsValidIndex(i) ? IA_PackExtras[i].Get() : nullptr);
	}
	UInputMappingContext* Ctx = bUsingPackInput ? ExtrasContext.Get() : InputContext.Get();
	if (Ctx)
	{
		const FKey ExtraKeys[] = { EKeys::Zero, EKeys::Hyphen, EKeys::Equals, EKeys::F5, EKeys::V };
		bool bAdded = false;
		auto MapOnce = [Ctx, &bAdded](UInputAction* Action, const FKey& Key)
		{
			if (Action && !Ctx->GetMappings().ContainsByPredicate([Action](const FEnhancedActionKeyMapping& M) { return M.Action == Action; }))
			{
				Ctx->MapKey(Action, Key);
				bAdded = true;
			}
		};
		for (int32 i = 0; i < IA_PackExtras.Num() && i < UE_ARRAY_COUNT(ExtraKeys); ++i)
		{
			if (ExtraActions[i] == IA_PackExtras[i].Get())
			{
				MapOnce(IA_PackExtras[i], ExtraKeys[i]); // no pack row yet: built-in key, not rebindable
			}
		}
		if (!PackDraftAction)
		{
			MapOnce(IA_OpenDraft, EKeys::K);
		}
		if (bAdded)
		{
			// The context was added to the player before these mappings: rebuild so they take effect.
			const APlayerController* PC = Cast<APlayerController>(GetController());
			if (UEnhancedInputLocalPlayerSubsystem* EI = PC ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()) : nullptr)
			{
				EI->RequestRebuildControlMappings();
			}
		}
	}

	typedef void (ADLHeroCharacter::*FDLSkillRoutingInputFunc)();
	auto BindIf = [this, Input](const UInputAction* Action, ETriggerEvent Event, FDLSkillRoutingInputFunc Func)
	{
		if (Action)
		{
			Input->BindAction(Action, Event, this, Func);
		}
	};

	// Release of the 12 skill keys (charged / channelled pack casts need InputReleased).
	const FDLSkillRoutingInputFunc SkillUp[NumSkillSlots] =
	{
		&ADLHeroCharacter::Input_Skill0Up, &ADLHeroCharacter::Input_Skill1Up, &ADLHeroCharacter::Input_Skill2Up, &ADLHeroCharacter::Input_Skill3Up,
		&ADLHeroCharacter::Input_Skill4Up, &ADLHeroCharacter::Input_Skill5Up, &ADLHeroCharacter::Input_Skill6Up, &ADLHeroCharacter::Input_Skill7Up,
		&ADLHeroCharacter::Input_Skill8Up, &ADLHeroCharacter::Input_Skill9Up, &ADLHeroCharacter::Input_Skill10Up, &ADLHeroCharacter::Input_Skill11Up
	};
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		const UInputAction* SkillAction = bUsingPackInput && Keys ? Keys->FindGameplayAction(FName(*FString::Printf(TEXT("IA_Skill%02d"), i + 1)))
			: (IA_Skills.IsValidIndex(i) ? IA_Skills[i].Get() : nullptr);
		BindIf(SkillAction, ETriggerEvent::Completed, SkillUp[i]);
	}

	const FDLSkillRoutingInputFunc ExtraDown[5] = { &ADLHeroCharacter::Input_PackExtra0, &ADLHeroCharacter::Input_PackExtra1, &ADLHeroCharacter::Input_PackExtra2,
		&ADLHeroCharacter::Input_PackExtra3, &ADLHeroCharacter::Input_PackExtra4 };
	const FDLSkillRoutingInputFunc ExtraUp[5] = { &ADLHeroCharacter::Input_PackExtra0Up, &ADLHeroCharacter::Input_PackExtra1Up, &ADLHeroCharacter::Input_PackExtra2Up,
		&ADLHeroCharacter::Input_PackExtra3Up, &ADLHeroCharacter::Input_PackExtra4Up };
	for (int32 i = 0; i < UE_ARRAY_COUNT(ExtraActions) && i < 5; ++i)
	{
		BindIf(ExtraActions[i], ETriggerEvent::Started, ExtraDown[i]);
		BindIf(ExtraActions[i], ETriggerEvent::Completed, ExtraUp[i]);
	}
	BindIf(PackDraftAction ? PackDraftAction : IA_OpenDraft.Get(), ETriggerEvent::Started, &ADLHeroCharacter::Input_OpenDraft);

	// Local draft UI host (badge, toasts, draft window). SetupPlayerInputComponent only runs for a local player.
	if (IsLocallyControlled() && GetNetMode() != NM_DedicatedServer && !FindComponentByClass<UDLDraftHostComponent>())
	{
		UDLDraftHostComponent* Host = NewObject<UDLDraftHostComponent>(this, TEXT("DLDraftHost"));
		Host->RegisterComponent();
	}
}

void ADLHeroCharacter::PackSkillsOnNewHero(bool bHasSavedSkills)
{
	if (!HasAuthority() || bHasSavedSkills)
	{
		return; // a saved hero gets its skills from UDLHeroSaveSubsystem::ApplyLoadedHero (ImportSave)
	}
	APlayerState* PS = GetPlayerState();
	UDLSkillComponent* Skills = PS ? UDLSkillComponent::FindFor(PS) : nullptr;
	UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Skills || !Data)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLHero: pack skill bar not started (%s missing); the prototype skill slots stay in charge."), Skills ? TEXT("skill data") : TEXT("UDLSkillComponent"));
		return;
	}
	// Archetype = the weapon the hero starts with (enum names match DT_SkillTuning.Weapon); no Starting pool = "Random".
	EDLWeaponType Type = StartArchetype;
	if (const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand))
	{
		Type = Main->WeaponType != EDLWeaponType::None ? Main->WeaponType : StartArchetype;
	}
	FName Weapon = NAME_None;
	if (Type != EDLWeaponType::None && Type != EDLWeaponType::Count)
	{
		Weapon = FName(*StaticEnum<EDLWeaponType>()->GetNameStringByValue((int64)Type));
		if (Data->GetStartingPool(Weapon).Num() == 0)
		{
			Weapon = NAME_None;
		}
	}
	Skills->InitNewHero(Weapon);
	// A loaded hero from before the pack skills (no skill save) catches up on every level it already has.
	if (CharacterLevel > 1)
	{
		Skills->HandleLevelUp(CharacterLevel);
	}
}

void ADLHeroCharacter::PackSkillsAfterPossess()
{
	if (!HasAuthority() || !AbilitySystem)
	{
		return;
	}
	APlayerState* PS = GetPlayerState();
	UDLSkillComponent* Skills = PS ? UDLSkillComponent::FindFor(PS) : nullptr;
	if (!Skills)
	{
		return;
	}
	// Re-grant only on an ASC that has none of the pack specs (new pawn for an existing PlayerState, reconnect):
	// RefreshGrantedAbilities also re-applies the card-attribute GE, which must not happen twice on the same ASC.
	int32 WithSpec = 0, WithoutSpec = 0;
	for (const FDLLearnedSkill& E : Skills->GetLearnedSkills())
	{
		if (AbilitySystem->FindAbilitySpecFromInputID(E.Slot)) { ++WithSpec; } else { ++WithoutSpec; }
	}
	if (WithSpec == 0 && WithoutSpec > 0)
	{
		Skills->RefreshGrantedAbilities();
	}
	else
	{
		Skills->EnsurePairedUltimateGranted(); // new / loaded / nothing-learned hero: only the paired spec may be missing
	}
	if (UDLRelicBarComponent* Relics = UDLRelicBarComponent::FindFor(PS))
	{
		Relics->RefreshGranted(); // fills only relic slots the skill component lost
	}
	Skills->HandleLevelUp(CharacterLevel); // no-op when the level schedule is already up to date
}

void ADLHeroCharacter::PackSkillsOnLevelUp()
{
	if (!HasAuthority())
	{
		return;
	}
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetPlayerState()))
	{
		Skills->HandleLevelUp(CharacterLevel);
	}
}
