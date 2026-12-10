#include "Characters/DLHeroCharacter.h"
#include "CharacterCreator/DLMirrorActor.h"
#include "Inventory/DLVendorComponent.h"
#include "Core/DLBalance.h"
#include "Glitchless.h"
#include "Characters/DLEnemyCharacter.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "GAS/DLAbilities.h"
#include "Core/DLGameData.h"
#include "Core/DLGameplayTags.h"
#include "Loot/DLLootGenerator.h"
#include "Loot/DLLootSettings.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Loot/DLLootPickup.h"
#include "Loot/DLWeaponModels.h"
#include "Loot/DLLootSubsystem.h"        // dual_wield_hands
#include "Loot/DLItemCompareLibrary.h"    // dual_wield_hands
#include "Combat/DLRangedComponent.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Game/DLGameMode.h"
#include "Game/DLPlayerController.h"
#include "UI/SDLMenu.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "VFX/DLHeavyChargeFX.h"   // playtest_8dec_b
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "InputActionValue.h"
#include "Input/DLInputModifiers.h"
#include "Input/DLInputSettings.h"
#include "Input/DLKeybindSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimMontage.h"
#include "AnimationRuntime.h"
#include "Animation/DLHeroAnimInstance.h"
#include "Animation/DLHeroAnimSettings.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "TimerManager.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "DeathlessLands.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Game/DLTestArena.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLCreatorSave.h"
#include "GAS/DLProtoStats.h"
#include "Integration/DLComponentHosts.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Death/DLGraveActor.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLHeroSaveSubsystem.h"
#include "HUD/DLHUDSubsystem.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLDialogueComponent.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLGameplayAbility_ReturnSpell.h"
#include "Quests/DLQuestControlsComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "Gear/DLGearVisualComponent.h"
#include "Gear/DLGearInventoryBridge.h"
#include "Inventory/DLInventorySettings.h"
#include "Inventory/DLLootDropActor.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLRelicBarComponent.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Crafting/DLCraftingComponent.h"
#include "Social/DLHeroStatsComponent.h"
#include "Breach/DLWorldEventsPlayerComponent.h"
#include "GameFramework/PlayerState.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLTraversalAbilities.h"
#include "Traversal/DLTraversalTypes.h"
#include "VFX/DLWeaponTrail.h"
#include "UI/DLUIInputGuard.h"   // hud_edit_input

namespace
{
	const TCHAR* HeroNames[] =
	{
		TEXT("Kael"), TEXT("Mira"), TEXT("Draven"), TEXT("Sable"), TEXT("Orin"), TEXT("Lysa"), TEXT("Thorne"), TEXT("Vex"),
		TEXT("Riven"), TEXT("Nyra"), TEXT("Brom"), TEXT("Ash"), TEXT("Calder"), TEXT("Isolde"), TEXT("Fenn"), TEXT("Zarya")
	};

	int32 EquipIndex(EDLEquipSlot Slot) { return (int32)Slot; }

	EDLEquipSlot ArmorSlotFor(EDLItemSlot Slot)
	{
		switch (Slot)
		{
		case EDLItemSlot::Helmet:    return EDLEquipSlot::Helmet;
		case EDLItemSlot::Shoulders: return EDLEquipSlot::Shoulders;
		case EDLItemSlot::Chest:     return EDLEquipSlot::Chest;
		case EDLItemSlot::Hands:     return EDLEquipSlot::Hands;
		case EDLItemSlot::Legs:      return EDLEquipSlot::Legs;
		case EDLItemSlot::Boots:     return EDLEquipSlot::Boots;
		case EDLItemSlot::Coat:      return EDLEquipSlot::Coat;
		default:                     return EDLEquipSlot::Count;
		}
	}
}

// Heroes move with UDLTraversalMovementComponent: the prototype component (sprint, slide, dodge, climb, swim) plus the
// glider, mount speed, fall cripple/stagger and landing roll. ADLCharacterBase's request for the prototype class is a
// base class of this one, so this override is the one used.
ADLHeroCharacter::ADLHeroCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UDLTraversalMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	DLHosts::AddHeroComponents(this);  // pack components (death, glider, fall damage, mount...)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 450.f;
	CameraBoom->SocketOffset = FVector(0.f, 45.f, 70.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 14.f;
	CameraBoom->ProbeSize = 12.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->SetFieldOfView(90.f);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto MakeWeapon = [this](const TCHAR* Name, const TCHAR* Bone)
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Comp->SetupAttachment(GetMesh(), Bone);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetVisibility(false);
		if (CubeFinder.Succeeded())
		{
			Comp->SetStaticMesh(CubeFinder.Object);
		}
		return Comp;
	};
	FallbackWeaponMesh = CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;
	MainHandMesh = MakeWeapon(TEXT("MainHandMesh"), TEXT("hand_r"));
	OffHandMesh = MakeWeapon(TEXT("OffHandMesh"), TEXT("hand_l"));

	Appearance = CreateDefaultSubobject<UDLAppearanceComponent>(TEXT("Appearance"));
	Ranged = CreateDefaultSubobject<UDLRangedComponent>(TEXT("Ranged"));   // fix pack "bows"

	SkillSlots.Init(NAME_None, NumSkillSlots);
	SkillSlotLevels.Init(1, NumSkillSlots);
	Equipped.SetNum((int32)EDLEquipSlot::Count);
}

void ADLHeroCharacter::BeginPlay()
{
	Super::BeginPlay();
	CooldownEnd.Init(0.f, NumSkillSlots);
	CooldownDuration.Init(1.f, NumSkillSlots);
	bShowHelp = false;   // hud_menus_help: no help panel on spawn; F1 / Esc > HELP opens the Help page
	HelpAutoHideTime = TNumericLimits<float>::Max();
	ApplyUserSettings();
	ApplyBody();
	UpdateWeaponVisuals();
	// -DLAnimGallery: screenshot every hero clip, then quit (fix pack "anims"; does nothing without the switch).
	if (IsLocallyControlled())
	{
		DLHeroAnimsStartGalleryFromCommandLine(GetWorld());
	}
}

void ADLHeroCharacter::OnRep_Equipped()
{
	UpdateWeaponVisuals();
}

void ADLHeroCharacter::UpdateWeaponVisuals()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	auto Apply = [this](UStaticMeshComponent* Comp, const FDLItem* Item, bool bLeftHand)
	{
		if (!Comp)
		{
			return;
		}
		if (!Item || !Item->IsWeapon())
		{
			Comp->SetVisibility(false);
			return;
		}
		// Out of combat: on the back or at the hip.
		if (!bWeaponsDrawn && StowWeapon(Comp, *Item, bLeftHand))
		{
			return;
		}
		const FName HandBone = bLeftHand ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
		if (Comp->GetAttachSocketName() != HandBone || Comp->GetAttachParent() != GetMesh())
		{
			Comp->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, HandBone);
		}
		// A real model if the project has one for this weapon type (the item's look seed picks the variant).
		if (DLWeaponModels::ApplyHeld(Comp, Item->WeaponType, Item->LookSeed, bLeftHand))
		{
			return;
		}

		// Otherwise a plain box, sized by weapon type and tinted by rarity.
		if (Item->WeaponType == EDLWeaponType::Claws || Item->WeaponType == EDLWeaponType::Gauntlets || !FallbackWeaponMesh)
		{
			Comp->SetVisibility(false);
			return;
		}
		Comp->SetStaticMesh(FallbackWeaponMesh);
		Comp->SetRelativeRotation(FRotator::ZeroRotator);
		const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Item->WeaponType);
		// The hand bones of the two arms are mirrored, so the blade direction flips.
		const float Side = bLeftHand ? -1.f : 1.f;
		if (Type.bOffHandOnly)
		{
			Comp->SetRelativeScale3D(FVector(0.7f, 0.55f, 0.06f));
			Comp->SetRelativeLocation(FVector(-8.f, 0.f, 7.f * Side));
		}
		else
		{
			const float Length = FMath::Clamp(Type.Reach * (Type.bRanged ? 0.08f : 0.5f), 35.f, 190.f);
			const float Thickness = Type.bTwoHanded ? 0.06f : 0.04f;
			// The blade runs along the hand bone's Y axis (the thumb side), held at one end.
			Comp->SetRelativeScale3D(FVector(Thickness * 2.2f, Length / 100.f, Thickness));
			Comp->SetRelativeLocation(FVector(9.f, -Side * Length * 0.42f, 0.f));
		}
		Comp->SetVisibility(true);
		DLUtil::TintMesh(Comp, FLinearColor::LerpUsingHSV(FLinearColor(0.35f, 0.36f, 0.4f), DLUtil::RarityColor(Item->Rarity), Item->Rarity == EDLRarity::Common ? 0.f : 0.75f));
	};
	// Fix pack "bows": a bow sits in the left hand (the right hand pulls the string).
	Apply(MainHandMesh, GetEquippedInSlot(EDLEquipSlot::MainHand), Ranged && Ranged->MainWeaponInLeftHand());
	Apply(OffHandMesh, GetEquippedInSlot(EDLEquipSlot::OffHand), true);
	if (Ranged)
	{
		Ranged->OnWeaponVisualsUpdated();
	}
	PreloadAnimFamily();
}

bool ADLHeroCharacter::StowWeapon(UStaticMeshComponent* Comp, const FDLItem& Item, bool bOffHand)
{
	USkeletalMeshComponent* Body = GetMesh();
	const USkinnedAsset* Asset = Body ? Body->GetSkinnedAsset() : nullptr;
	if (!Comp || !Asset)
	{
		return false;
	}
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	auto RefCS = [&Ref](const TCHAR* Bone, FTransform& Out)
	{
		const int32 Index = Ref.FindBoneIndex(FName(Bone));
		if (Index == INDEX_NONE)
		{
			return false;
		}
		Out = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Index);
		return true;
	};
	// Body axes from the reference pose (the mesh asset faces +Y, but read it rather than assume it).
	FTransform ThighR, ThighL, Pelvis, Back;
	if (!RefCS(TEXT("thigh_r"), ThighR) || !RefCS(TEXT("thigh_l"), ThighL) || !RefCS(TEXT("pelvis"), Pelvis))
	{
		return false;
	}
	FName BackBone = NAME_None;
	for (const TCHAR* Name : { TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03"), TEXT("spine_02") })
	{
		if (RefCS(Name, Back)) { BackBone = FName(Name); break; }
	}
	if (BackBone.IsNone())
	{
		return false;
	}
	const FVector U = FVector::UpVector;
	const FVector R = FVector(ThighR.GetLocation() - ThighL.GetLocation()).GetSafeNormal2D();
	if (R.IsNearlyZero())
	{
		return false;
	}
	const FVector F = R ^ U;

	// hip_fit_spawn: follow the hero's own body. Bone spacing scales the base body (hip bones ~9.8 cm out on both
	// creator bodies), the creator's body morphs (hips, weight, thighs, muscle, butt) widen or narrow it.
	const UDLHeroAnimSettings* Fit = UDLHeroAnimSettings::Get();
	const float BodyScale = FMath::Clamp(0.5f * FVector::Dist(ThighR.GetLocation(), ThighL.GetLocation()) / 9.8f, 0.7f, 1.4f);
	auto MorphCm = [Body](const TMap<FName, float>& Table)
	{
		float Cm = 0.f;
		for (const TPair<FName, float>& Pair : Table)
		{
			Cm += Body->GetMorphTarget(Pair.Key) * Pair.Value;
		}
		return Cm;
	};

	// Big weapons and shields go on the back, everything else at the hip (main hand left hip, off hand right hip).
	const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Item.WeaponType);
	const bool bShield = Item.WeaponType == EDLWeaponType::Shield || Item.WeaponType == EDLWeaponType::Buckler;
	const bool bBack = Type.bTwoHanded || bShield;
	FName Bone;
	FTransform BoneCS;
	FVector Grip, BladeDir, FlatSide;
	if (bBack)
	{
		Bone = BackBone;
		BoneCS = Back;
		const FVector B = Back.GetLocation();
		const float Depth = FMath::Max(14.f, Fit->BackDepth * BodyScale + MorphCm(Fit->BackMorphCm));
		if (bShield)
		{
			Grip = B - F * (Depth + 2.f) - U * 12.f;    // flat on the back, upright
			BladeDir = U;
		}
		else
		{
			Grip = B - F * Depth + R * 14.f + U * 14.f;  // handle over the right shoulder, blade down to the left hip
			BladeDir = (-U - R * 0.5f).GetSafeNormal();
		}
		FlatSide = F;
	}
	else
	{
		Bone = TEXT("pelvis");
		BoneCS = Pelvis;
		const float Side = bOffHand ? 1.f : -1.f;
		// hip_fit_spawn: the grip line sits outside the widest hip skin (not 17 cm, which was inside it), and the blade
		// slants back behind the leg and a little out from the thigh, so it never runs through the hip or thigh.
		const float HipOut = FMath::Max(12.f, Fit->HipSkinHalfWidth * BodyScale + MorphCm(Fit->HipMorphCm)) + Fit->HipClearance;
		Grip = Pelvis.GetLocation() + R * (HipOut * Side) + F * Fit->HipForward + U * Fit->HipUp;
		const float BackRad = FMath::DegreesToRadians(FMath::Clamp(Fit->HipBackDeg, 0.f, 85.f));
		const float OutRad = FMath::DegreesToRadians(FMath::Clamp(Fit->HipOutDeg, 0.f, 30.f));
		const FVector Down = (-U * FMath::Cos(BackRad) - F * FMath::Sin(BackRad));
		BladeDir = (Down * FMath::Cos(OutRad) + R * (Side * FMath::Sin(OutRad))).GetSafeNormal();
		FlatSide = R;
	}
	const FQuat Basis = FRotationMatrix::MakeFromZY(BladeDir, FlatSide).ToQuat();
	if (Comp->GetAttachSocketName() != Bone || Comp->GetAttachParent() != Body)
	{
		Comp->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform, Bone);
	}
	if (!DLWeaponModels::ApplyStowed(Comp, Item.WeaponType, Item.LookSeed, Basis, Grip, BoneCS))
	{
		Comp->SetVisibility(false);   // box stand-ins are only drawn in the hands
	}
	return true;
}

void ADLHeroCharacter::UpdateWeaponDrawn()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	// Any montage but a dodge roll counts as fighting (attacks, skills, casts).
	if (const UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
	{
		if (const UAnimMontage* Montage = Anim->GetCurrentActiveMontage())
		{
			const UAnimSequenceBase* First = (Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
				? Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference().Get() : nullptr;
			// Dodge rolls and landings are movement, not fighting.
			const UDLHeroAnimInstance* HeroAnim = Cast<UDLHeroAnimInstance>(Anim);
			const bool bMovement = First && (First->GetName().StartsWith(TEXT("RM_Roll")) || (HeroAnim && HeroAnim->IsMovementClip(First)));
			if (!bMovement)
			{
				LastCombatVisualTime = Now;
			}
		}
	}
	// A live tab target close by also keeps (or gets) the weapons out.
	if (const ADLCharacterBase* Target = GetCurrentTarget())
	{
		if (FVector::Dist(Target->GetActorLocation(), GetActorLocation()) < UDLHeroAnimSettings::Get()->DrawOnTargetRange)
		{
			LastCombatVisualTime = FMath::Max(LastCombatVisualTime, Now - 0.1f);
		}
	}
	static IConsoleVariable* ForceDrawn = IConsoleManager::Get().FindConsoleVariable(TEXT("dl.Debug.ForceDrawn"));
	const bool bWant = (Now - LastCombatVisualTime < 5.f || (ForceDrawn && ForceDrawn->GetBool())) && !IsDead();
	if (PendingDrawState >= 0)
	{
		if ((PendingDrawState == 1) != bWant)
		{
			CancelPendingDraw();   // changed its mind mid-clip: swap now
			bWeaponsDrawn = bWant;
			UpdateWeaponVisuals();
		}
		return;
	}
	if (bWant != bWeaponsDrawn)
	{
		if (IsDead() || !BeginDrawSwap(bWant))
		{
			bWeaponsDrawn = bWant;
			UpdateWeaponVisuals();
		}
	}
}

bool ADLHeroCharacter::BeginDrawSwap(bool bDraw)
{
	UDLHeroAnimInstance* HeroAnim = GetMesh() ? Cast<UDLHeroAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
	if (!HeroAnim || HeroAnim->GetCurrentActiveMontage() || HeroAnim->IsUpperBodyOneShotPlaying())
	{
		return false;
	}
	// Not while swimming, gliding, climbing or in the air (the clip would fight the body pose).
	if (const UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(GetCharacterMovement()))
	{
		const UDLTraversalMovementComponent* Glide = Cast<UDLTraversalMovementComponent>(Move);
		if (Move->IsFalling() || Move->IsSwimmingDL() || Move->IsClimbing() || Move->IsMantling() || (Glide && Glide->IsGliding()))
		{
			return false;
		}
	}
	const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
	const FDLWeaponAnimFamily* Family = Set->FindFamilyForWeapon(GetAnimWeaponKey());
	if (!Family)
	{
		return false;
	}
	UAnimSequenceBase* Clip = UDLHeroAnimSettings::LoadClip(bDraw ? Family->Draw : Family->Sheathe);
	if (!Clip || Clip->GetPlayLength() <= 0.f)
	{
		return false;
	}
	const float Rate = FMath::Max(0.1f, Set->DrawRate);
	HeroAnim->PlayUpperBodyOneShot(Clip, Rate);
	PendingDrawState = bDraw ? 1 : 0;
	const float Swap = Clip->GetPlayLength() * FMath::Clamp(bDraw ? Set->DrawSwapFraction : Set->SheatheSwapFraction, 0.f, 1.f) / Rate;
	GetWorldTimerManager().SetTimer(PendingDrawTimer, this, &ADLHeroCharacter::FinishDrawSwap, FMath::Max(0.01f, Swap), false);
	return true;
}

void ADLHeroCharacter::FinishDrawSwap()
{
	if (PendingDrawState < 0)
	{
		return;
	}
	bWeaponsDrawn = PendingDrawState == 1;
	PendingDrawState = -1;
	UpdateWeaponVisuals();
}

void ADLHeroCharacter::CancelPendingDraw()
{
	if (PendingDrawState < 0)
	{
		return;
	}
	PendingDrawState = -1;
	GetWorldTimerManager().ClearTimer(PendingDrawTimer);
	if (UDLHeroAnimInstance* HeroAnim = GetMesh() ? Cast<UDLHeroAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr)
	{
		HeroAnim->StopUpperBodyOneShot();
	}
}

void ADLHeroCharacter::PlayWeaponTrail(float SwingDuration, float WindowOverride)
{
	// Melee weapons only: no bows, crossbows, wands, scepters, chakrams (bRanged) and no shields or bucklers.
	auto IsMelee = [](const FDLItem* Item)
	{
		if (!Item || !Item->IsWeapon()) { return false; }
		const FDLWeaponTypeDef& T = DLGameData::GetWeaponType(Item->WeaponType);
		return !T.bRanged && !T.bOffHandOnly;
	};
	const bool bMain = IsMelee(GetEquippedInSlot(EDLEquipSlot::MainHand)) && !(Ranged && Ranged->MainWeaponInLeftHand());
	const bool bOff = IsMelee(GetEquippedInSlot(EDLEquipSlot::OffHand));
	if (!bMain && !bOff)
	{
		return;
	}
	UDLWeaponTrailComponent::PlaySwing(this, GetMesh(), MainHandMesh, OffHandMesh, bMain, bOff, SwingDuration,
		WindowOverride >= 0.f ? 0.f : -1.f, WindowOverride);
}

bool ADLHeroCharacter::HasShieldOffHand() const
{
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	return Off && Off->IsWeapon() && DLGameData::GetWeaponType(Off->WeaponType).bOffHandOnly;
}

FName ADLHeroCharacter::GetAnimWeaponKey() const
{
	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	const bool bMain = Main && Main->IsWeapon();
	const bool bOff = Off && Off->IsWeapon();
	if (bMain && bOff && !HasShieldOffHand() && !DLGameData::GetWeaponType(Main->WeaponType).bTwoHanded)
	{
		return TEXT("Dual");
	}
	const EDLWeaponType Type = bMain ? Main->WeaponType : (bOff ? Off->WeaponType : EDLWeaponType::None);
	return FName(*StaticEnum<EDLWeaponType>()->GetNameStringByValue((int64)Type));
}

void ADLHeroCharacter::PreloadAnimFamily()
{
	const FName Key = GetAnimWeaponKey();
	if (Key == PreloadedAnimKey)
	{
		return;
	}
	PreloadedAnimKey = Key;
	// LoadClip caches (and remembers missing paths), so the first swing does not hitch.
	const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
	for (const FDLWeaponAnimFamily* Family : { Set->FindFamilyForWeapon(Key), HasShieldOffHand() ? Set->FindFamily(TEXT("ShieldOff")) : nullptr })
	{
		if (!Family)
		{
			continue;
		}
		for (const FSoftObjectPath& P : Family->Light) { UDLHeroAnimSettings::LoadClip(P); }
		UDLHeroAnimSettings::LoadClip(Family->Heavy);
		UDLHeroAnimSettings::LoadClip(Family->Air);
		UDLHeroAnimSettings::LoadClip(Family->Draw);
		UDLHeroAnimSettings::LoadClip(Family->Sheathe);
	}
}

UAnimSequenceBase* ADLHeroCharacter::FindSkillClip(FName SkillId, const FDLSkillDef* Def) const
{
	static TWeakObjectPtr<UDataTable> Table;
	if (!Table.IsValid())
	{
		Table = UDLAbilitySettings::Get()->SkillMontagesTable.LoadSynchronous();
	}
	if (!Table.IsValid())
	{
		return nullptr;
	}
	// The slot: the pack tuning row's MontageSlot, else one from the prototype skill's shape.
	FName Slot;
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (const FDLSkillTuningRow* Row = Data ? Data->GetTuning(SkillId) : nullptr)
	{
		Slot = Row->MontageSlot;
	}
	if (Slot.IsNone() && Def)
	{
		if (Def->Category == EDLSkillCategory::Ultimate || Def->Category == EDLSkillCategory::Legendary)
		{
			Slot = TEXT("Ultimate");
		}
		else
		{
			switch (Def->Shape)
			{
			case EDLSkillShape::MeleeArc:   Slot = TEXT("MeleeArc.Instant"); break;
			case EDLSkillShape::SelfAoE:    Slot = Def->bSpell ? TEXT("Nova.Instant") : TEXT("MeleeArc.Instant"); break;
			case EDLSkillShape::GroundAoE:  Slot = TEXT("GroundAoE.Instant"); break;
			case EDLSkillShape::Projectile: Slot = TEXT("Projectile.Instant"); break;
			case EDLSkillShape::Dash:       Slot = TEXT("Dash.Instant"); break;
			}
		}
	}
	if (Slot.IsNone())
	{
		return nullptr;
	}
	// Weapon keys in order: a shield in the off hand first for guard/shield skills, the main weapon, then "Any".
	const FName Weapon = GetAnimWeaponKey();
	const bool bShield = HasShieldOffHand();
	const FString SlotStr = Slot.ToString();
	const bool bGuardSlot = SlotStr.StartsWith(TEXT("Guard")) || SlotStr.StartsWith(TEXT("Shield"));
	TArray<FName, TInlineAllocator<3>> Keys;
	if (bShield && bGuardSlot) { Keys.Add(TEXT("ShieldOff")); }
	Keys.Add(Weapon);
	if (bShield && !bGuardSlot) { Keys.Add(TEXT("ShieldOff")); }

	const FDLSkillMontageRow* Best = nullptr;
	int32 BestRank = INT32_MAX;
	Table->ForeachRow<FDLSkillMontageRow>(TEXT("DLHeroSkillClip"), [&](const FName&, const FDLSkillMontageRow& M)
	{
		if (M.MontageSlot != Slot)
		{
			return;
		}
		const int32 Rank = M.Weapon.IsNone() ? Keys.Num() : Keys.IndexOfByKey(M.Weapon);
		if (Rank != INDEX_NONE && Rank < BestRank)
		{
			Best = &M;
			BestRank = Rank;
		}
	});
	return Best ? UDLHeroAnimSettings::ToSequence(Best->Montage.LoadSynchronous()) : nullptr;
}

void ADLHeroCharacter::OnRep_Body()
{
	ApplyBody();
	UpdateWeaponVisuals();   // stowed weapons sit on bones of the new body
}

void ADLHeroCharacter::ApplyBody()
{
	// The creator's appearance component picks the body mesh, anim blueprint, morphs, skin and hair.
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -92.f), FRotator(0.f, -90.f, 0.f));
	if (Appearance)
	{
		Appearance->ApplyAppearance();
	}
	// The mannequin bodies carry a Control Rig post-process anim blueprint that resets the pose to the T-pose here.
	GetMesh()->SetDisablePostProcessBlueprint(true);
}

void ADLHeroCharacter::PlayActionLocal(FName ActionId, float Duration)
{
	// Draw the weapons for the swing (they go back to the hip or back a few seconds after the fight).
	LastCombatVisualTime = GetWorld()->GetTimeSeconds();
	CancelPendingDraw();   // an attack never waits for the draw clip
	if (!bWeaponsDrawn)
	{
		bWeaponsDrawn = true;
		UpdateWeaponVisuals();
	}
	// Fix pack "bows": drawing, holding and loosing a bow play on the upper body.
	if (Ranged && Ranged->PlayRangedAction(ActionId, Duration))
	{
		return;
	}

	// heavy_charge: wind-up pose while right click is held, and dropping it when the charge is cancelled.
	if (ActionId == TEXT("HeavyCharge"))
	{
		UDLHeavyChargeFXComponent::OnChargeStart(this);   // playtest_8dec_b: hum, glow, charge bar
		StartHeavyChargePose();
		return;
	}
	if (ActionId == TEXT("HeavyChargeCancel"))
	{
		UDLHeavyChargeFXComponent::OnChargeCancel(this);
		StopHeavyChargePose(0.2f);
		return;
	}
	if (ActionId == TEXT("HeavyAttack"))
	{
		UDLHeavyChargeFXComponent::OnChargeRelease(this);   // playtest_8dec_b: release burst + sound
		if (ResumeHeavyChargePose(Duration))
		{
			// playtest_8dec_b: this early return used to skip the slash trail below for every charged swing.
			PlayWeaponTrail(Duration);
			return;
		}
	}

	// Fix pack "melee_vfx": the held melee weapon leaves a slash trail that follows this swing. Duration is the swing's
	// own length (attack speed already applied), so faster attacks give shorter trails.
	{
		bool bTrail = ActionId == FName(TEXT("LightAttack")) || ActionId == FName(TEXT("HeavyAttack"));
		if (!bTrail)
		{
			if (const FDLSkillDef* TrailDef = DLGameData::FindSkill(ActionId))
			{
				bTrail = !TrailDef->bSpell && (TrailDef->Shape == EDLSkillShape::MeleeArc || TrailDef->Shape == EDLSkillShape::Dash);
			}
		}
		if (bTrail)
		{
			PlayWeaponTrail(Duration);
		}
	}

	// Fix pack "anims": the weapon family's own clips first (UDLHeroAnimSettings, DefaultGame.ini), then the
	// skill's DT_SkillMontages row, then the old Kwang/Free Animations Pack choice below.
	{
		const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
		const FDLWeaponAnimFamily* Family = Set->FindFamilyForWeapon(GetAnimWeaponKey());
		const FDLWeaponAnimFamily* ShieldFamily = HasShieldOffHand() ? Set->FindFamily(TEXT("ShieldOff")) : nullptr;
		UAnimSequenceBase* Picked = nullptr;
		float PickedMaxRate = 2.5f;
		if (ActionId == TEXT("LightAttack") && Family)
		{
			const bool bAir = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
			if (bAir)
			{
				Picked = UDLHeroAnimSettings::LoadClip(Family->Air);
			}
			if (!Picked && Family->Light.Num() > 0)
			{
				Picked = UDLHeroAnimSettings::LoadClip(Family->Light[LightComboIndex % Family->Light.Num()]);
				++LightComboIndex;
			}
			PickedMaxRate = 4.f;
		}
		else if (ActionId == TEXT("HeavyAttack"))
		{
			if (ShieldFamily) { Picked = UDLHeroAnimSettings::LoadClip(ShieldFamily->Heavy); }
			if (!Picked && Family) { Picked = UDLHeroAnimSettings::LoadClip(Family->Heavy); }
		}
		else if (const FDLSkillDef* SkillDef = DLGameData::FindSkill(ActionId))
		{
			if (!SkillDef->Montage.IsValid())   // a skill's own animation still wins (handled below)
			{
				Picked = FindSkillClip(ActionId, SkillDef);
			}
		}
		if (Picked)
		{
			PlaySequenceFitted(Picked, Duration, 0.6f, PickedMaxRate);
			return;
		}
	}

	// Kwang's sword set, retargeted to the hero skeleton by Tools/retarget_sword_anims.py.
	static const TCHAR* SwordDir = TEXT("/Game/Hero/Animations/Sword");
	static const TCHAR* Combo[] = { TEXT("PrimaryAttack_A_Slow"), TEXT("PrimaryAttack_B_Slow"), TEXT("PrimaryAttack_C_Slow"), TEXT("PrimaryAttack_D_Slow") };
	// Fallback clips from the Free Animations Pack.
	static const TCHAR* FallbackPunch = TEXT("/Game/FreeAnimationsPack/Animations/AS_ComboHands.AS_ComboHands");
	static const TCHAR* FallbackKick = TEXT("/Game/FreeAnimationsPack/Animations/AS_RightLegKick2.AS_RightLegKick2");
	static const TCHAR* FallbackCast = TEXT("/Game/FreeAnimationsPack/Animations/AS_AirKiss.AS_AirKiss");

	const TCHAR* Sword = nullptr;
	const TCHAR* Fallback = nullptr;
	float MaxRate = 2.5f;

	if (ActionId == TEXT("LightAttack"))
	{
		Sword = Combo[LightComboIndex % UE_ARRAY_COUNT(Combo)];
		++LightComboIndex;
		Fallback = FallbackPunch;
		MaxRate = 4.f;
	}
	else if (ActionId == TEXT("HeavyAttack"))
	{
		Sword = TEXT("Ability_RMB");
		Fallback = FallbackKick;
	}
	else if (const FDLSkillDef* Def = DLGameData::FindSkill(ActionId))
	{
		// A skill's own animation wins; otherwise pick by the kind of skill.
		if (Def->Montage.IsValid())
		{
			UAnimSequenceBase* Own = Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, *Def->Montage.ToString(), nullptr, LOAD_NoWarn | LOAD_Quiet));
			if (Own)
			{
				PlaySequenceFitted(Own, Duration);
				return;
			}
		}
		Fallback = FallbackCast;
		if (Def->Category == EDLSkillCategory::Ultimate || Def->Category == EDLSkillCategory::Legendary)
		{
			Sword = TEXT("Ability_R");
		}
		else
		{
			switch (Def->Shape)
			{
			case EDLSkillShape::MeleeArc:   Sword = TEXT("PrimaryAttack_D_Slow"); Fallback = FallbackKick; break;
			case EDLSkillShape::SelfAoE:    Sword = Def->bSpell ? TEXT("Cast") : TEXT("PrimaryAttack_C_Slow"); break;
			case EDLSkillShape::GroundAoE:  Sword = TEXT("Cast"); break;
			case EDLSkillShape::Projectile: Sword = Def->bSpell ? TEXT("Cast") : TEXT("Ability_Q_Throw"); break;
			case EDLSkillShape::Dash:       Sword = TEXT("PrimaryAttack_Air"); Fallback = nullptr; break;
			}
		}
	}

	UAnimSequenceBase* Sequence = nullptr;
	if (Sword)
	{
		const FString Path = FString::Printf(TEXT("%s/%s.%s"), SwordDir, Sword, Sword);
		Sequence = Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!Sequence && Fallback)
	{
		Sequence = Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, Fallback, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	PlaySequenceFitted(Sequence, Duration, 0.6f, MaxRate);
}

void ADLHeroCharacter::ApplyUserSettings()
{
	if (GetNetMode() != NM_DedicatedServer && FollowCamera)
	{
		FollowCamera->SetFieldOfView(DLUserSettings::GetFieldOfView());
	}
}

void ADLHeroCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLHeroCharacter, HeroName);
	DOREPLIFETIME(ADLHeroCharacter, bFemaleBody);
	DOREPLIFETIME(ADLHeroCharacter, Equipped);
	DOREPLIFETIME(ADLHeroCharacter, CurrentTarget);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, SkillSlots, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, SkillSlotLevels, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, PersonalSkillKit, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, UltimateSkill, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, Inventory, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, LastPickedId, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ADLHeroCharacter, XP, COND_OwnerOnly);
}

FString ADLHeroCharacter::GetDisplayName() const
{
	return HeroName.IsEmpty() ? FString(TEXT("Hero")) : HeroName;
}

// ===================== Setup =====================

void ADLHeroCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitAbilityActorInfo();
	if (HasAuthority() && AbilitySystem && !bAttackSpeedBound)
	{
		// Pack sources (card "Tempo", set bonuses) change AttackSpeedPct through GEs: keep the swing rate in step.
		bAttackSpeedBound = true;
		AbilitySystem->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetAttackSpeedPctAttribute()).AddUObject(this, &ADLHeroCharacter::OnAttackSpeedPctChanged);
	}
	if (!bHeroInitialized)
	{
		InitializeHero();
	}
	BindPackGearVisuals();
	PackSkillsAfterPossess(); // R5: re-grant pack skills / relic spells on this pawn's ASC, catch up the level schedule
}

void ADLHeroCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	InitAbilityActorInfo();
	BindPackGearVisuals();
}

void ADLHeroCharacter::BindPackGearVisuals()
{
	// Every slot is its own visible mesh: the inventory replicates EquipVisuals to everyone and broadcasts
	// OnEquipmentChanged (server and OnRep), the gear component draws them. Nothing to draw on a dedicated server.
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (UDLInventoryComponent* Inv = GetPlayerState() ? UDLInventoryComponent::FindFor(GetPlayerState()) : nullptr)
	{
		Inv->OnEquipmentChanged.AddUniqueDynamic(this, &ADLHeroCharacter::HandlePackEquipmentChanged);
		HandlePackEquipmentChanged();
	}
}

void ADLHeroCharacter::HandlePackEquipmentChanged()
{
	const UDLInventoryComponent* Inv = GetPlayerState() ? UDLInventoryComponent::FindFor(GetPlayerState()) : nullptr;
	DLGear::SyncFromInventory(FindComponentByClass<UDLGearVisualComponent>(), Inv);
}

// ===================== dual_wield_hands (9 Dec) =====================
// Whitie 9 Dec: any two 1h weapons can be mixed, the second weapon's stats count, each weapon brings its own spell(s).
// Before this, left click, reach, crit and the held / hip / back models read only the prototype Equipped hands (the
// random starting weapon), so a weapon equipped in the inventory window gave stats and spells but was never swung or shown.

namespace DLDualWieldHands
{
	static EDLWeaponType TypeFromPackName(const FString& Name)
	{
		const UEnum* Enum = StaticEnum<EDLWeaponType>();
		const int64 Value = Enum ? Enum->GetValueByNameString(Name) : INDEX_NONE;
		return (Value == INDEX_NONE || Value <= 0 || Value >= (int64)EDLWeaponType::Count) ? EDLWeaponType::None : (EDLWeaponType)Value;
	}

	// Mirror of a pack weapon for the prototype hand code: type, hands, look, rarity, name and its weapon damage.
	// Affixes and spells stay out on purpose: the pack gear GE and the pack skill routing own them (no double count).
	static bool MakeMirror(const UDLLootSubsystem* Loot, const FDLInventoryEntry& Entry, FDLItem& Out)
	{
		if (!Loot || Entry.Kind != EDLEntryKind::Gear || !Entry.Item.IsValid())
		{
			return false;
		}
		const FDLItemBaseRow* Base = Loot->FindBase(Entry.Item.BaseId);
		if (!Base || Base->Category != TEXT("Weapon"))
		{
			return false;
		}
		const EDLWeaponType Type = TypeFromPackName(Base->WeaponType);
		if (Type == EDLWeaponType::None)
		{
			return false;
		}
		Out = FDLItem();
		Out.Id = Entry.Item.ItemId.IsValid() ? Entry.Item.ItemId : Entry.EntryId;
		Out.Name = UDLItemCompareLibrary::GetItemDisplayName(Entry.Item).ToString();
		Out.Slot = UDLItemCompareLibrary::IsTwoHanded(Entry.Item) ? EDLItemSlot::TwoHand : EDLItemSlot::OneHand;
		Out.WeaponType = Type;
		Out.Rarity = Entry.Item.Rarity;
		Out.ItemLevel = Entry.Item.ItemLevel;
		Out.LookSeed = Entry.Item.LookSeed;
		FDLAffix Damage;
		Damage.Stat = EDLStat::WeaponDamage;
		Damage.Value = UDLItemCompareLibrary::GetItemStats(Entry.Item).FindRef(TEXT("WeaponDamage"));
		Out.Implicits.Add(Damage);
		return true;
	}

	static bool SameMirror(const FDLItem& A, const FDLItem& B)
	{
		return A.Id == B.Id && A.Slot == B.Slot && A.WeaponType == B.WeaponType && A.Rarity == B.Rarity && A.LookSeed == B.LookSeed
			&& A.Name == B.Name && FMath::IsNearlyEqual(A.GetStatTotal(EDLStat::WeaponDamage), B.GetStatTotal(EDLStat::WeaponDamage));
	}
}

void ADLHeroCharacter::AdoptPackHands()
{
	if (!HasAuthority())
	{
		return;
	}
	UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	if (!Inv)
	{
		bHandsFromPack = false;   // no pack inventory: the prototype hands stay as they were
		return;
	}
	bHandsFromPack = true;
	MigrateProtoHandsToPack();
	if (!bPackHandsBound)
	{
		Inv->OnEquipmentChanged.AddUniqueDynamic(this, &ADLHeroCharacter::HandlePackWeaponsChanged);
		bPackHandsBound = true;
	}
	SyncHandsFromPack();
	RecalculateStats();
	RefreshSkillSlots();
	UpdateWeaponVisuals();
}

void ADLHeroCharacter::MigrateProtoHandsToPack()
{
	UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	const UEnum* TypeEnum = StaticEnum<EDLWeaponType>();
	if (!Inv || !Loot || !TypeEnum)
	{
		return;
	}
	for (const EDLEquipSlot Hand : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
	{
		const FDLItem* Old = GetEquippedInSlot(Hand);
		if (!Old || !Old->IsWeapon() || Old->WeaponType == EDLWeaponType::None)
		{
			continue;
		}
		FDLInventoryEntry Probe;
		if (Old->Id.IsValid() && Inv->FindEntry(Old->Id, Probe))
		{
			continue;   // already a mirror of a pack item (saved hero)
		}
		if (Inv->GetEquipped(Hand, Probe) || (Hand == EDLEquipSlot::OffHand && Inv->IsOffHandLocked()))
		{
			continue;   // that pack hand is in use: the pack wins
		}
		const int32 ILvl = FMath::Max(1, Old->ItemLevel);
		const FName BaseId = Loot->PickBaseFor(ILvl, FName(*TypeEnum->GetNameStringByValue((int64)Old->WeaponType)));
		if (BaseId.IsNone())
		{
			UE_LOG(LogDeathless, Warning, TEXT("Hands: no DT_ItemBases row for %s, %s stays a prototype weapon."), *TypeEnum->GetNameStringByValue((int64)Old->WeaponType), *Old->Name);
			continue;
		}
		const FDLItemInstance NewItem = Loot->RollItem(Old->Rarity, ILvl, BaseId);
		if (!NewItem.IsValid() || !Inv->AddEntry(FDLInventoryEntry::MakeGear(NewItem), false))
		{
			continue;
		}
		Inv->Server_Equip(NewItem.ItemId, Hand == EDLEquipSlot::OffHand);   // runs here on the server (gear entry id = item id)
		UE_LOG(LogDeathless, Log, TEXT("Hands: %s (%s) moved into the inventory as %s."), *Old->Name, Hand == EDLEquipSlot::OffHand ? TEXT("off hand") : TEXT("main hand"), *BaseId.ToString());
	}
}

bool ADLHeroCharacter::SyncHandsFromPack()
{
	if (!HasAuthority() || !bHandsFromPack)
	{
		return false;
	}
	const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	const UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!Inv || !Loot)
	{
		return false;
	}
	if (Equipped.Num() != (int32)EDLEquipSlot::Count)
	{
		Equipped.SetNum((int32)EDLEquipSlot::Count);
	}
	bool bChanged = false;
	for (const EDLEquipSlot Hand : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
	{
		FDLItem Want;
		FDLInventoryEntry Entry;
		if (Inv->GetEquipped(Hand, Entry))
		{
			DLDualWieldHands::MakeMirror(Loot, Entry, Want);
		}
		FDLItem& Have = Equipped[EquipIndex(Hand)];
		const bool bSame = (!Want.IsValid() && !Have.IsValid()) || (Want.IsValid() && Have.IsValid() && DLDualWieldHands::SameMirror(Want, Have));
		if (!bSame)
		{
			Have = Want;
			bChanged = true;
		}
	}
	return bChanged;
}

void ADLHeroCharacter::HandlePackWeaponsChanged()
{
	if (!SyncHandsFromPack())
	{
		return;
	}
	// The pack GE already carries the stats; this only moves the unarmed/armed weapon-damage base, the swing hand,
	// the prototype spell slots (no prototype weapon spells any more) and the held / hip / back models.
	RecalculateStats();
	RefreshSkillSlots();
	UpdateWeaponVisuals();
	ForceNetUpdate();
}

void ADLHeroCharacter::OnRep_Controller()
{
	Super::OnRep_Controller();
	InitAbilityActorInfo();
}

void ADLHeroCharacter::InitializeHero()
{
	if (!HasAuthority())
	{
		return;
	}
	bHeroInitialized = true;
	CharacterLevel = 1;
	XP = 0;
	Equipped.SetNum((int32)EDLEquipSlot::Count);
	// Server hero save (Whitie 4 Dec, decision 2): the living hero of this Epic account + hero slot, if one is saved.
	// Only the server reads/writes it. Permadeath deleted the record, so a fallen hero is never loaded again.
	UDLHeroSaveSubsystem* HeroSaves = UDLHeroSaveSubsystem::Get(this);
	const UDLHeroSave* SavedHero = HeroSaves ? HeroSaves->BeginHero(this) : nullptr;
	// The hero made in the character creator (sent in the join URL), or a random one for bots and old clients.
	// The choice is always taken (one use per join), even when the saved hero's own look is used below.
	FDLAppearance Look;
	const bool bHasCreatorChoice = DLCreator::TakeChoiceForController(GetController(), Look);
	bool bLookFromSave = false;
	if (SavedHero && !SavedHero->Core.AppearanceEncoded.IsEmpty())
	{
		FDLAppearance SavedLook;
		if (FDLAppearance::Decode(SavedHero->Core.AppearanceEncoded, SavedLook))
		{
			Look = SavedLook;
			bLookFromSave = true;
		}
	}
	if (!bHasCreatorChoice && !bLookFromSave)
	{
		FRandomStream LookStream(FMath::Rand());
		Look = FDLAppearance::MakeRandom(LookStream);
		Look.Name = HeroNames[FMath::RandRange(0, UE_ARRAY_COUNT(HeroNames) - 1)];
	}
	if (SavedHero && !SavedHero->Core.HeroName.IsEmpty())
	{
		Look.Name = SavedHero->Core.HeroName;
	}
	Look.Sanitize();
	Look.Accessories = 0;   // old saves and join looks: accessories are Helmet items now (Whitie 6 Dec)
	HeroName = Look.Name.IsEmpty() ? FString(HeroNames[FMath::RandRange(0, UE_ARRAY_COUNT(HeroNames) - 1)]) : Look.Name;
	Look.Name = HeroName;
	bFemaleBody = Look.bFemale;
	StartArchetype = Look.Archetype;
	if (Appearance)
	{
		Appearance->SetAppearance(Look);
	}
	ApplyBody();

	if (SavedHero)
	{
		ApplyHeroSaveCore(SavedHero->Core); // level, XP, kit and gear of the saved hero
	}
	else
	{
		RollStartingKit();
	}
	// dual_wield_hands: with a pack inventory its hand weapons drive damage and speed (AdoptPackHands below), so the
	// prototype hands never feed RecalculateStats / ComputeAttacksPerSecond (the pack GE expects the unarmed base).
	bHandsFromPack = UDLInventoryComponent::FindFor(this) != nullptr;
	UpdateWeaponVisuals();
	GrantAbilities();
	RecalculateStats();
	RefreshSkillSlots();

	SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), GetMaxHealth());
	SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), GetMaxMana());
	// Pack code (level-difference damage, Breach scaling, HUD) reads the Level attribute.
	SetAttributeBase(UDLAttributeSet::GetLevelAttribute(), (float)CharacterLevel);

	// Nothing carries over from a fallen hero on the same PlayerState (permadeath restarts the same controller).
	ResetPlayerStateForNewHero(SavedHero != nullptr);
	PackSkillsOnNewHero(SavedHero && SavedHero->bHasSkills); // R5: pack skill bar (archetype + starting spell) for a new hero
	UDLInventoryComponent* BaseInv = UDLInventoryComponent::FindFor(this);
	if (SavedHero && HeroSaves)
	{
		// The saved hero's pack components (bags, equipment, gold, skills, relics, quests, fog, waystones, achievements,
		// stats, titles, lockouts), free revive and glider, on top of the clean PlayerState.
		HeroSaves->ApplyLoadedHero(this, *SavedHero);
		// Base underwear for a save from before the Underwear slot: before life / mana are restored below, because the
		// gear refresh it causes would cut them to the no-gear maximum.
		if (BaseInv) { BaseInv->EnsureBaseUnderwear(); }
		// Life / mana as they were (after the pack gear effects above changed the maximums).
		SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Max(1.f, GetMaxHealth() * FMath::Clamp(SavedHero->Core.HealthFraction, 0.05f, 1.f)));
		SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), GetMaxMana() * FMath::Clamp(SavedHero->Core.ManaFraction, 0.f, 1.f));
	}
	if (UDLQuestComponent* SaveQuests = UDLQuestComponent::FindFor(this))
	{
		SaveQuests->OnQuestCompleted.AddUniqueDynamic(this, &ADLHeroCharacter::HandleQuestCompletedForSave);
		// quest_markers_autostart (Whitie 7 Dec): the first campaign quest is given on spawn, no NPC visit needed.
		// After the save import, so a loaded hero keeps its own log (once per hero, see UDLQuestSettings::StarterQuests).
		SaveQuests->GrantStarterQuests(SavedHero != nullptr);
	}
	// Base underwear: real gear that is always worn (a new hero gets it here; a loaded one already has it).
	if (BaseInv) { BaseInv->EnsureBaseUnderwear(); }
	AdoptPackHands();   // dual_wield_hands: inventory weapons are the hands (starting weapon moved into the inventory)
	if (HeroSaves)
	{
		HeroSaves->RequestSave(this); // a new hero gets its record right away; a loaded one is re-written soon
	}

	const FDLItem* Weapon = GetEquippedInSlot(EDLEquipSlot::MainHand);
	UE_LOG(LogDeathless, Log, TEXT("Hero %s %s (level %d). Weapon: %s. %.2f attacks/s. First skill: %s. Ultimate: %s. Weapon spell: %s"),
		*HeroName, SavedHero ? TEXT("loaded from the server hero save") : TEXT("created"), CharacterLevel, Weapon ? *Weapon->Name : TEXT("none"), GetAttacksPerSecond(), *SkillSlots[0].ToString(), *UltimateSkill.ToString(), *SkillSlots[SlotWeaponQ].ToString());
	if (SavedHero)
	{
		Client_Log(FString::Printf(TEXT("%s returns (level %d)."), *HeroName, CharacterLevel), FLinearColor(0.9f, 0.9f, 0.6f));
	}
	else
	{
		Client_Log(FString::Printf(TEXT("%s rises with a %s."), *HeroName, Weapon ? *Weapon->Name : TEXT("pair of fists")), FLinearColor(0.9f, 0.9f, 0.6f));
	}
}

void ADLHeroCharacter::ApplyHeroSaveCore(const FDLHeroSaveCore& In)
{
	if (!HasAuthority())
	{
		return;
	}
	// Restored, not granted: XP stays on the single DLBalance path (AddXP is not called, so no gem XP either).
	CharacterLevel = FMath::Max(1, In.Level);
	XP = FMath::Max(0, In.XP);
	StartArchetype = In.StartArchetype;
	PersonalSkillKit = In.PersonalSkillKit;
	UltimateSkill = In.UltimateSkill;
	Inventory = In.Inventory;
	Equipped = In.Equipped;
	Equipped.SetNum((int32)EDLEquipSlot::Count);
	LastPickedId.Invalidate();
	if (PersonalSkillKit.Num() == 0)
	{
		UE_LOG(LogDeathless, Warning, TEXT("Hero save for %s has no personal skill kit."), *HeroName);
	}
}

void ADLHeroCharacter::WriteHeroSaveCore(FDLHeroSaveCore& Out) const
{
	Out.HeroName = HeroName;
	Out.AppearanceEncoded = Appearance ? Appearance->GetAppearance().Encode() : FString();
	Out.bFemaleBody = bFemaleBody;
	Out.StartArchetype = StartArchetype;
	Out.Level = CharacterLevel;
	Out.XP = XP;
	Out.PersonalSkillKit = PersonalSkillKit;
	Out.UltimateSkill = UltimateSkill;
	Out.Equipped = Equipped;
	Out.Inventory = Inventory;
	const float MaxLife = GetMaxHealth();
	const float MaxMana = GetMaxMana();
	Out.HealthFraction = MaxLife > 0.f ? FMath::Clamp(GetHealth() / MaxLife, 0.f, 1.f) : 1.f;
	Out.ManaFraction = MaxMana > 0.f ? FMath::Clamp(GetMana() / MaxMana, 0.f, 1.f) : 1.f;
}

void ADLHeroCharacter::HandleQuestCompletedForSave(FName QuestId, int64 QuestXP, int64 QuestGold, bool bRepeatable)
{
	if (HasAuthority() && !IsDead())
	{
		if (UDLHeroSaveSubsystem* HeroSaves = UDLHeroSaveSubsystem::Get(this))
		{
			HeroSaves->RequestSave(this);
		}
	}
}

void ADLHeroCharacter::RollStartingKit()
{
	FRandomStream Stream(FMath::Rand());

	// 12 random personal skills; one unlocks every 2 levels.
	TArray<FName> Pool = DLGameData::GetPersonalSkillPool();
	for (int32 i = Pool.Num() - 1; i > 0; --i)
	{
		Pool.Swap(i, Stream.RandRange(0, i));
	}
	PersonalSkillKit.Reset();
	for (int32 i = 0; i < FMath::Min(12, Pool.Num()); ++i)
	{
		PersonalSkillKit.Add(Pool[i]);
	}

	const TArray<FName>& Ultimates = DLGameData::GetUltimatePool();
	UltimateSkill = Ultimates.Num() > 0 ? Ultimates[Stream.RandRange(0, Ultimates.Num() - 1)] : NAME_None;

	// Random starting weapon archetype (the character creator will let players pick one or Random).
	TArray<EDLWeaponType> Swingable;
	for (EDLWeaponType Type : DLGameData::GetAllWeaponTypes())
	{
		if (!DLGameData::GetWeaponType(Type).bOffHandOnly)
		{
			Swingable.Add(Type);
		}
	}
	// The creator's starting weapon archetype, or a random one.
	const EDLWeaponType StartType = Swingable.Contains(StartArchetype) ? StartArchetype : Swingable[Stream.RandRange(0, Swingable.Num() - 1)];
	FDLItem Weapon = DLLoot::RollItem(Stream, 1, EDLRarity::Common, EDLItemSlot::None, StartType);
	Equipped[EquipIndex(EDLEquipSlot::MainHand)] = Weapon;
}

void ADLHeroCharacter::GrantAbilities()
{
	if (!HasAuthority() || !AbilitySystem)
	{
		return;
	}
	AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGA_LightAttack::StaticClass(), 1, InputLightAttack, this));
	AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGA_HeavyAttack::StaticClass(), 1, InputHeavyAttack, this));
	if (Ranged)
	{
		Ranged->GrantAbilities(AbilitySystem);   // fix pack "bows": arrow shot (152) and power shot (153)
	}
	for (int32 Slot = 0; Slot < NumSkillSlots; ++Slot)
	{
		// R5: prototype slots live on PrototypeSkillInputBase + slot so the pack skill specs (InputID 1..12) own 1..12.
		AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGA_Skill::StaticClass(), 1, PrototypeSkillInputBase + Slot, this));
	}
	// Traversal pack: mount toggle (H) and Dive Strike (light attack while gliding). No input ID: activated by class,
	// so they never collide with the attack / skill-slot / pack skill input IDs.
	if (!AbilitySystem->FindAbilitySpecFromClass(UDLGameplayAbility_MountToggle::StaticClass()))
	{
		AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGameplayAbility_MountToggle::StaticClass(), 1, INDEX_NONE, this));
	}
	if (!AbilitySystem->FindAbilitySpecFromClass(UDLGameplayAbility_DiveStrike::StaticClass()))
	{
		AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGameplayAbility_DiveStrike::StaticClass(), 1, INDEX_NONE, this));
	}
}

// ===================== Stats =====================

void ADLHeroCharacter::RecalculateStats()
{
	if (!HasAuthority() || !Attributes)
	{
		return;
	}

	const float L = (float)(CharacterLevel - 1);
	TMap<EDLStat, float> Totals;
	Totals.Add(EDLStat::MaxHealth, 150.f + 15.f * L);
	Totals.Add(EDLStat::MaxMana, 100.f + 8.f * L);
	Totals.Add(EDLStat::ManaRegen, 4.f + 0.3f * L);
	Totals.Add(EDLStat::LifeRegen, 1.f + 0.2f * L);
	Totals.Add(EDLStat::AttackPower, 4.f + 2.f * L);
	Totals.Add(EDLStat::SpellPower, 8.f + 3.f * L);
	Totals.Add(EDLStat::Defense, 5.f + 3.f * L);
	Totals.Add(EDLStat::CritMultiplier, 150.f);
	Totals.Add(EDLStat::DodgeCharges, 2.f);

	for (int32 i = 0; i < Equipped.Num(); ++i)
	{
		const FDLItem& Item = Equipped[i];
		if (!Item.IsValid())
		{
			continue;
		}
		auto AddAll = [&Totals](const TArray<FDLAffix>& List)
		{
			for (const FDLAffix& A : List)
			{
				if (A.Stat != EDLStat::WeaponDamage && A.Stat != EDLStat::SpellLevel)
				{
					Totals.FindOrAdd(A.Stat) += A.Value;
				}
			}
		};
		AddAll(Item.Implicits);
		AddAll(Item.Affixes);
	}

	// Weapon damage stat (used by spells) comes from the main hand, or the off hand if empty.
	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	const FDLItem* DamageSource = Main ? Main : Off;
	if (bHandsFromPack)
	{
		// dual_wield_hands: the pack GE adds the hand weapons' damage (UDLInventoryComponent::ApplyStatsEffect, dual wield
		// averaged); the base keeps only the unarmed 5, so it is not counted twice.
		const bool bAnyWeapon = (Main && Main->IsWeapon()) || (Off && Off->IsWeapon() && !DLGameData::GetWeaponType(Off->WeaponType).bOffHandOnly);
		Totals.Add(EDLStat::WeaponDamage, bAnyWeapon ? 0.f : 5.f);
	}
	else
	{
		Totals.Add(EDLStat::WeaponDamage, DamageSource ? DamageSource->GetStatTotal(EDLStat::WeaponDamage) : 5.f);
	}

	// Attacks per second: prototype gear bonus plus the pack's AttackSpeedPct modifiers (cards, set bonuses).
	GearAttackSpeedPct = Totals.FindRef(EDLStat::AttackSpeedPct);
	const float AttacksPerSecond = ComputeAttacksPerSecond(GearAttackSpeedPct);

	// Keep current life/mana at the same percentage when max values change.
	const float HealthPct = Attributes->GetLife() > 0.f ? Attributes->GetHealth() / Attributes->GetLife() : 1.f;
	const float ManaPct = Attributes->GetMana() > 0.f ? Attributes->GetManaCurrent() / Attributes->GetMana() : 1.f;

	static const EDLStat AttributeStats[] =
	{
		EDLStat::MaxHealth, EDLStat::MaxMana, EDLStat::ManaRegen, EDLStat::LifeRegen, EDLStat::AttackPower, EDLStat::SpellPower,
		EDLStat::Defense, EDLStat::WeaponDamage, EDLStat::PhysicalDamagePct, EDLStat::SpellDamagePct, EDLStat::ElementalDamage,
		EDLStat::CritChance, EDLStat::CritMultiplier, EDLStat::MoveSpeedPct, EDLStat::CooldownRecoveryPct, EDLStat::ResistancePct,
		EDLStat::LifeOnHit, EDLStat::LifestealPct, EDLStat::DodgeCharges, EDLStat::MagicFindPct, EDLStat::DamageReductionPct, EDLStat::AreaPct
	};
	for (EDLStat Stat : AttributeStats)
	{
		SetAttributeBase(DLProtoStats::AttributeFor(Stat), Totals.FindRef(Stat));
	}
	SetAttributeBase(UDLAttributeSet::GetAttacksPerSecondAttribute(), AttacksPerSecond);
	SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Max(1.f, HealthPct * Attributes->GetLife()));
	SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), ManaPct * Attributes->GetMana());
}

float ADLHeroCharacter::ComputeAttacksPerSecond(float GearBonusPct) const
{
	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	// Attacks per second = 0.5 x weapon type multiplier x (1 + bonuses). Dual wield averages
	// both hands and gets x1.5 so two 1h weapons keep up with a 2h (loot doc).
	float TypeMult = 1.f;
	const bool bOffSwings = Off && !DLGameData::GetWeaponType(Off->WeaponType).bOffHandOnly;
	if (bHandsFromPack)
	{
		// dual_wield_hands: the base stays the unarmed speed; the pack GE moves it to the weapons' speed
		// (per-item AttacksPerSecond, dual wield averaged x DualWieldSpeedBonus, capped by AttackSpeedCap).
	}
	else if (Main && bOffSwings)
	{
		TypeMult = 0.5f * (DLGameData::GetWeaponType(Main->WeaponType).SpeedMult + DLGameData::GetWeaponType(Off->WeaponType).SpeedMult) * 1.5f;
	}
	else if (Main)
	{
		TypeMult = DLGameData::GetWeaponType(Main->WeaponType).SpeedMult;
	}
	else if (bOffSwings)
	{
		TypeMult = DLGameData::GetWeaponType(Off->WeaponType).SpeedMult;
	}
	// RecalculateStats never writes the AttackSpeedPct base, so its current value is the pack modifiers alone.
	const float PackPct = Attributes ? Attributes->GetAttackSpeedPct() : 0.f;
	const float BonusPct = GearBonusPct + PackPct;
	return FMath::Clamp(DLGameData::BaseAttacksPerSecond * TypeMult * (1.f + BonusPct / 100.f), 0.1f, DLGameData::MaxAttacksPerSecond);
}

void ADLHeroCharacter::OnAttackSpeedPctChanged(const FOnAttributeChangeData& Data)
{
	// Only the attack rate depends on AttackSpeedPct; do not re-run the whole RecalculateStats from an attribute callback.
	if (HasAuthority() && Attributes)
	{
		SetAttributeBase(UDLAttributeSet::GetAttacksPerSecondAttribute(), ComputeAttacksPerSecond(GearAttackSpeedPct));
	}
}

// ===================== Skills =====================

int32 ADLHeroCharacter::GetUnlockedPersonalSkills() const
{
	return FMath::Clamp(1 + CharacterLevel / 2, 1, 12);
}

void ADLHeroCharacter::RefreshSkillSlots()
{
	if (!HasAuthority())
	{
		return;
	}
	TArray<FName> Old = SkillSlots;
	SkillSlots.Init(NAME_None, NumSkillSlots);
	SkillSlotLevels.Init(1, NumSkillSlots);

	const int32 Unlocked = GetUnlockedPersonalSkills();
	const int32 PersonalLevel = 1 + (CharacterLevel - 1) / 5;
	for (int32 i = 0; i < 8; ++i)
	{
		if (i < Unlocked && PersonalSkillKit.IsValidIndex(i))
		{
			SkillSlots[i] = PersonalSkillKit[i];
			SkillSlotLevels[i] = PersonalLevel;
		}
	}

	auto SpellLevelOf = [](const FDLItem& Item)
	{
		return Item.SpellLevel + FMath::RoundToInt(Item.GetStatTotal(EDLStat::SpellLevel));
	};

	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	if (Main && Main->GrantedSpells.Num() > 0)
	{
		SkillSlots[SlotWeaponQ] = Main->GrantedSpells[0];
		SkillSlotLevels[SlotWeaponQ] = SpellLevelOf(*Main);
		if (Main->Slot == EDLItemSlot::TwoHand && Main->GrantedSpells.Num() > 1)
		{
			SkillSlots[SlotWeaponE] = Main->GrantedSpells[1];
			SkillSlotLevels[SlotWeaponE] = SpellLevelOf(*Main);
		}
	}
	if (Off && Off->GrantedSpells.Num() > 0 && SkillSlots[SlotWeaponE].IsNone())
	{
		if (Off->GrantedSpells[0] == SkillSlots[SlotWeaponQ])
		{
			// Two 1h weapons with the same spell: one stronger copy instead of a duplicate.
			SkillSlotLevels[SlotWeaponQ] += 2;
		}
		else
		{
			SkillSlots[SlotWeaponE] = Off->GrantedSpells[0];
			SkillSlotLevels[SlotWeaponE] = SpellLevelOf(*Off);
		}
	}

	// The ultimate is the 12th skill: it unlocks at level 24 (rule), not at level 1 and not with the level 22 skill.
	if (CharacterLevel >= 24)
	{
		SkillSlots[SlotUltimate] = UltimateSkill;
		SkillSlotLevels[SlotUltimate] = PersonalLevel;
	}

	for (const FDLItem* Weapon : { Main, Off })
	{
		if (Weapon && !Weapon->LegendarySpell.IsNone())
		{
			SkillSlots[SlotLegendary] = Weapon->LegendarySpell;
			SkillSlotLevels[SlotLegendary] = SpellLevelOf(*Weapon);
			break;
		}
	}

	// Tell the player about newly unlocked skills.
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		if (!SkillSlots[i].IsNone() && Old.IsValidIndex(i) && Old[i] != SkillSlots[i] && bHeroInitialized && (i < 8 || i == SlotUltimate) && CharacterLevel > 1)
		{
			if (const FDLSkillDef* Def = DLGameData::FindSkill(SkillSlots[i]))
			{
				Client_Log(FString::Printf(TEXT("New skill on [%s]: %s"), *GetSlotKeyLabel(i), *Def->DisplayName), FLinearColor(0.5f, 1.f, 0.6f));
			}
		}
	}
}

const FDLSkillDef* ADLHeroCharacter::GetSkillDefForSlot(int32 Slot) const
{
	return SkillSlots.IsValidIndex(Slot) ? DLGameData::FindSkill(SkillSlots[Slot]) : nullptr;
}

FName ADLHeroCharacter::GetSkillIdForSlot(int32 Slot) const
{
	return SkillSlots.IsValidIndex(Slot) ? SkillSlots[Slot] : NAME_None;
}

int32 ADLHeroCharacter::GetSkillLevelForSlot(int32 Slot) const
{
	return SkillSlotLevels.IsValidIndex(Slot) ? FMath::Max(1, SkillSlotLevels[Slot]) : 1;
}

EDLElement ADLHeroCharacter::GetSkillElementForSlot(int32 Slot) const
{
	// Support gems and cards that convert elements will hook in here (fire -> cold, etc.).
	const FDLSkillDef* Def = GetSkillDefForSlot(Slot);
	return Def ? Def->Element : EDLElement::Physical;
}

bool ADLHeroCharacter::IsSlotOnCooldown(int32 Slot) const
{
	return GetCooldownRemaining(Slot) > 0.f;
}

float ADLHeroCharacter::GetCooldownRemaining(int32 Slot) const
{
	if (!CooldownEnd.IsValidIndex(Slot) || !GetWorld())
	{
		return 0.f;
	}
	return FMath::Max(0.f, CooldownEnd[Slot] - GetWorld()->GetTimeSeconds());
}

float ADLHeroCharacter::GetCooldownFraction(int32 Slot) const
{
	if (!CooldownDuration.IsValidIndex(Slot))
	{
		return 0.f;
	}
	return FMath::Clamp(GetCooldownRemaining(Slot) / FMath::Max(0.01f, CooldownDuration[Slot]), 0.f, 1.f);
}

void ADLHeroCharacter::StartCooldown(int32 Slot, float Duration)
{
	if (CooldownEnd.Num() != NumSkillSlots)
	{
		CooldownEnd.Init(0.f, NumSkillSlots);
		CooldownDuration.Init(1.f, NumSkillSlots);
	}
	if (CooldownEnd.IsValidIndex(Slot))
	{
		// The server allows a little slack so lag never rejects a cast the client saw as ready.
		const float Slack = (HasAuthority() && !IsLocallyControlled()) ? 0.15f : 0.f;
		CooldownEnd[Slot] = GetWorld()->GetTimeSeconds() + Duration - Slack;
		CooldownDuration[Slot] = Duration;
	}
}

FString ADLHeroCharacter::GetSlotKeyLabel(int32 Slot)
{
	static const TCHAR* Labels[NumSkillSlots] = { TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("5"), TEXT("6"), TEXT("7"), TEXT("8"), TEXT("Q"), TEXT("E"), TEXT("R"), TEXT("9") };
	return (Slot >= 0 && Slot < NumSkillSlots) ? Labels[Slot] : TEXT("?");
}

FString ADLHeroCharacter::GetBoundSlotKeyLabel(int32 Slot) const
{
	// Only the pack contexts are rebindable; with the built-in keys the fixed labels are right.
	if (bUsingPackInput && Slot >= 0 && Slot < NumSkillSlots)
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		if (const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
		{
			// Mapping names Skill.01..Skill.12 (Skill.NN.Pad on a controller), key name in the device's own labels.
			const FText Label = Keys->GetPromptText(FName(*FString::Printf(TEXT("Skill.%02d"), Slot + 1)), /*bWithLayerPrefix*/ false);
			if (!Label.IsEmpty())
			{
				return Label.ToString();
			}
		}
	}
	return GetSlotKeyLabel(Slot);
}

// ===================== Weapon attacks =====================

bool ADLHeroCharacter::CanStartAttack() const
{
	const float Slack = (HasAuthority() && !IsLocallyControlled()) ? 0.15f : 0.f;
	return GetWorld() && GetWorld()->GetTimeSeconds() >= NextAttackTime - Slack;
}

void ADLHeroCharacter::ConsumeAttack(float Interval)
{
	NextAttackTime = GetWorld()->GetTimeSeconds() + Interval;
	LastAttackInterval = FMath::Max(0.05f, Interval);
	bOffHandNext = !bOffHandNext;
}

float ADLHeroCharacter::GetAttackReadyFraction() const
{
	if (!GetWorld())
	{
		return 1.f;
	}
	const float Remaining = NextAttackTime - GetWorld()->GetTimeSeconds();
	return 1.f - FMath::Clamp(Remaining / LastAttackInterval, 0.f, 1.f);
}

FDLAttackHand ADLHeroCharacter::GetAttackHand() const
{
	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	const bool bOffSwings = Off && !DLGameData::GetWeaponType(Off->WeaponType).bOffHandOnly;

	const FDLItem* Use = Main;
	if ((bOffHandNext && bOffSwings) || (!Main && bOffSwings))
	{
		Use = Off;
	}

	FDLAttackHand Hand;
	if (Use)
	{
		const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Use->WeaponType);
		Hand.Type = Use->WeaponType;
		Hand.WeaponDamage = Use->GetStatTotal(EDLStat::WeaponDamage);
		// dual_wield_hands: DT_LootGlobals DualWieldSumDamage 1 = every swing hits with both weapons' damage (default 0:
		// the hands alternate, each swing uses its own weapon, speed x DualWieldSpeedBonus).
		if (Main && bOffSwings)
		{
			const UDLLootSubsystem* DWLoot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
			if (DWLoot && DWLoot->GetGlobal(TEXT("DualWieldSumDamage"), 0.f) > 0.5f)
			{
				Hand.WeaponDamage = Main->GetStatTotal(EDLStat::WeaponDamage) + Off->GetStatTotal(EDLStat::WeaponDamage);
			}
		}
		Hand.CritChance = Type.BaseCrit;
		Hand.Reach = Type.Reach;
		Hand.bRanged = Type.bRanged;
		Hand.bSpell = Use->WeaponType == EDLWeaponType::Wand || Use->WeaponType == EDLWeaponType::WarScepter || Use->WeaponType == EDLWeaponType::MagicStaff;
		Hand.Element = Type.Element;
	}
	return Hand;
}

FVector ADLHeroCharacter::GetGroundTargetPoint(float MaxRange) const
{
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (const ADLCharacterBase* Target = GetAimTarget())
	{
		if (FVector::Dist2D(Target->GetActorLocation(), GetActorLocation()) <= MaxRange * 1.25f)
		{
			return Target->GetActorLocation() - FVector(0.f, 0.f, Target->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		}
	}
	const FVector Dir = GetAimDirection().GetSafeNormal2D();
	const FVector Point = GetActorLocation() + Dir * FMath::Min(MaxRange, 700.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLGroundTarget), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 500.f), Point - FVector(0.f, 0.f, 2000.f), ECC_WorldStatic, Params))
	{
		return Hit.ImpactPoint;
	}
	return Point - FVector(0.f, 0.f, HalfHeight);
}

ADLCharacterBase* ADLHeroCharacter::GetCurrentTarget() const
{
	return (CurrentTarget && !CurrentTarget->IsDead()) ? CurrentTarget.Get() : nullptr;
}

ADLCharacterBase* ADLHeroCharacter::GetAimTarget() const
{
	ADLCharacterBase* Target = GetCurrentTarget();
	if (Target && FVector::Dist(Target->GetActorLocation(), GetActorLocation()) < 3000.f)
	{
		return Target;
	}
	return nullptr;
}

FVector ADLHeroCharacter::GetAimDirection() const
{
	if (const ADLCharacterBase* Target = GetAimTarget())
	{
		const FVector ToTarget = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			return ToTarget;
		}
	}
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	return FRotationMatrix(Yaw).GetUnitAxis(EAxis::X);
}

// ===================== Gear =====================

const FDLItem* ADLHeroCharacter::GetEquippedInSlot(EDLEquipSlot Slot) const
{
	const int32 Index = EquipIndex(Slot);
	return (Equipped.IsValidIndex(Index) && Equipped[Index].IsValid()) ? &Equipped[Index] : nullptr;
}

const FDLItem* ADLHeroCharacter::GetLastPickedItem() const
{
	if (!LastPickedId.IsValid())
	{
		return nullptr;
	}
	return Inventory.FindByPredicate([this](const FDLItem& I) { return I.Id == LastPickedId; });
}

bool ADLHeroCharacter::AddItem(const FDLItem& Item)
{
	if (!HasAuthority() || IsDead() || !Item.IsValid())
	{
		return false;
	}
	if (Inventory.Num() >= 60)
	{
		Client_Log(TEXT("Your bags are full."), FLinearColor(1.f, 0.4f, 0.3f));
		return false;
	}

	// Auto-equip into empty slots so a fresh hero gears up just by playing.
	bool bAutoEquip = false;
	const FDLItem* Main = GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = GetEquippedInSlot(EDLEquipSlot::OffHand);
	const EDLEquipSlot ArmorSlot = ArmorSlotFor(Item.Slot);
	if (ArmorSlot != EDLEquipSlot::Count)
	{
		bAutoEquip = GetEquippedInSlot(ArmorSlot) == nullptr;
	}
	else if (Item.Slot == EDLItemSlot::TwoHand)
	{
		bAutoEquip = !Main && !Off;
	}
	else if (Item.Slot == EDLItemSlot::OneHand)
	{
		bAutoEquip = !Main || (Main->Slot == EDLItemSlot::OneHand && !Off);
	}

	UE_LOG(LogDeathless, Log, TEXT("%s picked up %s (%s, ilvl %d, %d affixes)%s"), *HeroName, *Item.Name, *DLUtil::RarityName(Item.Rarity), Item.ItemLevel, Item.Affixes.Num(), bAutoEquip ? TEXT(" and equipped it") : TEXT(""));
	const FLinearColor Color = DLUtil::RarityColor(Item.Rarity);
	if (bAutoEquip)
	{
		TArray<FDLItem> Removed;
		EquipItem(Item, Removed);
		Inventory.Append(Removed);
		Client_Log(FString::Printf(TEXT("Equipped %s (%s)"), *Item.Name, *DLUtil::RarityName(Item.Rarity)), Color);
	}
	else
	{
		Inventory.Add(Item);
		LastPickedId = Item.Id;
		Client_Log(FString::Printf(TEXT("Picked up %s (%s)  [G] to equip"), *Item.Name, *DLUtil::RarityName(Item.Rarity)), Color);
	}
	return true;
}

void ADLHeroCharacter::EquipItem(const FDLItem& Item, TArray<FDLItem>& OutRemoved)
{
	if (Equipped.Num() != (int32)EDLEquipSlot::Count)
	{
		Equipped.SetNum((int32)EDLEquipSlot::Count);
	}

	auto Put = [this, &OutRemoved](EDLEquipSlot Slot, const FDLItem& NewItem)
	{
		FDLItem& Current = Equipped[EquipIndex(Slot)];
		if (Current.IsValid())
		{
			OutRemoved.Add(Current);
		}
		Current = NewItem;
	};
	auto Clear = [this, &OutRemoved](EDLEquipSlot Slot)
	{
		FDLItem& Current = Equipped[EquipIndex(Slot)];
		if (Current.IsValid())
		{
			OutRemoved.Add(Current);
		}
		Current = FDLItem();
	};

	const EDLEquipSlot ArmorSlot = ArmorSlotFor(Item.Slot);
	if (ArmorSlot != EDLEquipSlot::Count)
	{
		Put(ArmorSlot, Item);
	}
	else if (Item.Slot == EDLItemSlot::TwoHand)
	{
		Clear(EDLEquipSlot::OffHand);
		Put(EDLEquipSlot::MainHand, Item);
	}
	else if (Item.Slot == EDLItemSlot::OneHand)
	{
		const FDLItem& Main = Equipped[EquipIndex(EDLEquipSlot::MainHand)];
		const bool bOffHandOnly = DLGameData::GetWeaponType(Item.WeaponType).bOffHandOnly;
		if (bOffHandOnly)
		{
			if (Main.IsValid() && Main.Slot == EDLItemSlot::TwoHand)
			{
				Clear(EDLEquipSlot::MainHand);
			}
			Put(EDLEquipSlot::OffHand, Item);
		}
		else if (!Main.IsValid() || Main.Slot == EDLItemSlot::TwoHand)
		{
			Put(EDLEquipSlot::MainHand, Item);
		}
		else if (!Equipped[EquipIndex(EDLEquipSlot::OffHand)].IsValid())
		{
			Put(EDLEquipSlot::OffHand, Item);
		}
		else
		{
			Put(EDLEquipSlot::MainHand, Item);
		}
	}

	RecalculateStats();
	RefreshSkillSlots();
	UpdateWeaponVisuals();
}

void ADLHeroCharacter::Server_EquipItemById_Implementation(FGuid ItemId)
{
	const int32 Index = Inventory.IndexOfByPredicate([&ItemId](const FDLItem& I) { return I.Id == ItemId; });
	if (Index == INDEX_NONE || IsDead())
	{
		return;
	}
	const FDLItem Item = Inventory[Index];
	Inventory.RemoveAt(Index);

	TArray<FDLItem> Removed;
	EquipItem(Item, Removed);
	Inventory.Append(Removed);
	LastPickedId.Invalidate();
	Client_Log(FString::Printf(TEXT("Equipped %s"), *Item.Name), DLUtil::RarityColor(Item.Rarity));
	// Quests: "Equip AnyItem" (Q_Y00_05) and item Equip steps, raised by the server (never client-trusted).
	UDLQuestEvents::ReportEvent(GetPlayerState(), TEXT("Equip"), FName(*Item.Name));
}

void ADLHeroCharacter::DropAllGear()
{
	// Permadeath: everything worn or carried drops as a grave for others to loot.
	// Each item has a flat 20% chance to break (loot doc).
	TArray<FDLItem> All = Inventory;
	for (int32 i = 0; i < Equipped.Num(); ++i)
	{
		const FDLItem& Item = Equipped[i];
		// dual_wield_hands: mirrored hands are copies of pack items; the pack inventory sends the real ones to the grave.
		const bool bMirrorHand = bHandsFromPack && (i == EquipIndex(EDLEquipSlot::MainHand) || i == EquipIndex(EDLEquipSlot::OffHand));
		if (Item.IsValid() && !bMirrorHand)
		{
			All.Add(Item);
		}
	}
	Inventory.Reset();
	Equipped.Init(FDLItem(), (int32)EDLEquipSlot::Count);
	UpdateWeaponVisuals();

	int32 Broken = 0;
	int32 Index = 0;
	const FVector Center = GetActorLocation();
	for (const FDLItem& Item : All)
	{
		if (FMath::FRand() < 0.2f)
		{
			++Broken;
			continue;
		}
		const float Angle = Index * 0.9f;
		const float Dist = 80.f + 25.f * Index;
		ADLLootPickup::SpawnLoot(GetWorld(), Item, Center + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f));
		++Index;
	}
	if (Broken > 0)
	{
		Client_Log(FString::Printf(TEXT("%d of your items broke."), Broken), FLinearColor(0.7f, 0.7f, 0.7f));
	}
}

// ===================== XP =====================

int32 ADLHeroCharacter::GetXPToNextLevel() const
{
	return (int32)DLBalance::XPToNext(CharacterLevel);   // curve A: 1000 + 470 x (L - 1)
}

void ADLHeroCharacter::AddXP(int32 Amount)
{
	if (!HasAuthority() || IsDead() || Amount <= 0)
	{
		return;
	}
	XP += Amount;
	// Support gems in equipped gear earn the hero's XP (kills, quests, discovery and Breach/raid all come through here).
	if (APlayerController* GemPC = Cast<APlayerController>(GetController()))
	{
		if (UDLCraftingComponent* Crafting = GemPC->FindComponentByClass<UDLCraftingComponent>())
		{
			Crafting->GrantGemXP(Amount);
		}
	}
	bool bLeveled = false;
	while (XP >= GetXPToNextLevel())
	{
		XP -= GetXPToNextLevel();
		++CharacterLevel;
		bLeveled = true;
	}
	if (bLeveled)
	{
		SetAttributeBase(UDLAttributeSet::GetLevelAttribute(), (float)CharacterLevel);
		RecalculateStats();
		SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), GetMaxHealth());
		SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), GetMaxMana());
		RefreshSkillSlots();
		PackSkillsOnLevelUp(); // R5: UDLSkillComponent::HandleLevelUp (learn 1 of 3, card drafts, reroll crystals)
		UE_LOG(LogDeathless, Log, TEXT("%s reached level %d (%d personal skills unlocked, %.0f life, %.0f mana)"), *HeroName, CharacterLevel, GetUnlockedPersonalSkills(), GetMaxHealth(), GetMaxMana());
		ShowFloatingText(FString::Printf(TEXT("LEVEL %d"), CharacterLevel), FLinearColor(1.f, 0.85f, 0.2f));
		FGlitchless::Track(TEXT("level_up"), (double)CharacterLevel);
		Client_Log(FString::Printf(TEXT("Level up! You are now level %d."), CharacterLevel), FLinearColor(1.f, 0.85f, 0.2f));
		// Quests: level gates, ReachLevel steps and the red/black pool rolls.
		if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(this))
		{
			Quests->NotifyLevelChanged(CharacterLevel);
		}
		// Server hero save: a new level is written within a couple of seconds.
		if (UDLHeroSaveSubsystem* HeroSaves = UDLHeroSaveSubsystem::Get(this))
		{
			HeroSaves->RequestSave(this);
		}
	}
}

// ===================== New hero / pack PlayerState components =====================

void ADLHeroCharacter::ResetPlayerStateForNewHero(bool bResumingSavedHero)
{
	APlayerState* PS = GetPlayerState();
	if (!HasAuthority() || !PS)
	{
		return;
	}
	// Permadeath: nothing carries over (quests, campaign, fog, waystones, achievements, pool picks, bag, gold, titles,
	// lockouts, cards). A first join gets the same clean start and a fresh hero id for the stats/leaderboards.
	if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(PS))
	{
		Quests->ResetAll();
		if (!bResumingSavedHero)
		{
			Quests->NotifyLevelChanged(CharacterLevel);
		}
	}
	if (UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(PS))
	{
		Explore->ResetAll();
		if (!bResumingSavedHero)
		{
			Explore->InitNewHero();
		}
	}
	if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PS))
	{
		Inv->ResetForNewLife(bResumingSavedHero ? 0 : 500);   // g7 R5: a new hero starts with 500 gold (inventory README); a resumed hero gets its saved bag back
	}
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PS))
	{
		// The wipe; InitializeHero then calls PackSkillsOnNewHero (InitNewHero) for a new hero (R5: the pack skills
		// own InputIDs 1..12, the prototype slots moved to PrototypeSkillInputBase + slot).
		Skills->ResetForNewLife();
	}
	if (UDLRelicBarComponent* Relics = UDLRelicBarComponent::FindFor(PS))
	{
		Relics->ImportSave(TArray<FDLRelicSlot>()); // empty relic bar (no relic of a fallen hero stays slotted)
	}
	if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(PS))
	{
		Paired->ResetForNewLife();
	}
	if (UDLDungeonLockoutComponent* Lockouts = PS->FindComponentByClass<UDLDungeonLockoutComponent>())
	{
		Lockouts->SetEntries(TArray<FDLLockoutEntry>());
	}
	if (UDLHeroStatsComponent* Stats = UDLHeroStatsComponent::FindFor(PS))
	{
		if (bResumingSavedHero)
		{
			Stats->ResetAll(); // stats and titles wiped; the save brings back the same HeroId (no second board record)
		}
		else
		{
			Stats->InitNewHero(); // new HeroId, stats and titles wiped
		}
	}
}

// ===================== IDLQuestHeroInterface =====================

void ADLHeroCharacter::GrantXP_Implementation(int64 Amount, FName Source)
{
	// Quest and discovery XP (already capped by the quest database, DLBalance::QuestXPCapOfLevel).
	AddXP((int32)FMath::Clamp<int64>(Amount, 0, MAX_int32));
}

void ADLHeroCharacter::GrantGold_Implementation(int64 Amount, FName Source)
{
	if (!HasAuthority() || Amount <= 0)
	{
		return;
	}
	if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this))
	{
		Inv->AddGold(Amount, Source);
	}
}

void ADLHeroCharacter::GrantItems_Implementation(const TArray<FDLItemInstance>& Items, FName Source)
{
	if (!HasAuthority())
	{
		return;
	}
	if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this))
	{
		for (const FDLItemInstance& Item : Items)
		{
			Inv->AddOrDrop(FDLInventoryEntry::MakeGear(Item));
		}
	}
}

void ADLHeroCharacter::GrantItemById_Implementation(FName ItemId, int32 Count, FName Source)
{
	if (!HasAuthority() || ItemId.IsNone() || Count <= 0)
	{
		return;
	}
	if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this))
	{
		Inv->AddOrDrop(FDLInventoryEntry::MakeStack(ItemId, Count));
	}
}

void ADLHeroCharacter::GrantUnlock_Implementation(FName UnlockId, FName Source)
{
	// Feature unlocks (glider, ultimate draft...) are routed by their own systems; log so a missing
	// route shows up in testing.
	UE_LOG(LogDeathless, Log, TEXT("%s: unlock %s from %s"), *GetDisplayName(), *UnlockId.ToString(), *Source.ToString());

	// Return Spell (Learn step of "The Flame That Remembers"): give the ability once; this hero's ASC dies with it.
	static const FName ReturnSpellUnlockId(TEXT("Ability_ReturnSpell"));
	if (UnlockId == ReturnSpellUnlockId && HasAuthority() && AbilitySystem
		&& !AbilitySystem->FindAbilitySpecFromClass(UDLGameplayAbility_ReturnSpell::StaticClass()))
	{
		AbilitySystem->GiveAbility(FGameplayAbilitySpec(UDLGameplayAbility_ReturnSpell::StaticClass(), 1));
	}
}

void ADLHeroCharacter::GrantAchievementReward_Implementation(FName AchievementId, const FString& RewardText)
{
	if (!RewardText.IsEmpty())
	{
		Client_Log(FString::Printf(TEXT("Achievement reward: %s"), *RewardText), FLinearColor(1.f, 0.85f, 0.2f));
	}
}

int32 ADLHeroCharacter::CountItem_Implementation(FName ItemId) const
{
	const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	if (!Inv)
	{
		return 0;
	}
	// HF1: 'Collect Material_Any x5' (crafting tutorial) counts every crafting material stack (DT_Materials_All rows).
	static const FName MaterialAnyId(TEXT("Material_Any"));
	if (ItemId == MaterialAnyId)
	{
		const UDataTable* Materials = GetDefault<UDLLootSettings>()->Materials.LoadSynchronous();
		int32 Total = 0;
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.IsStack() && Materials && Materials->FindRowUnchecked(E.StackId))
			{
				Total += E.Count;
			}
		}
		return Total;
	}
	return Inv->CountStackTotal(ItemId);
}

void ADLHeroCharacter::RemoveQuestItem_Implementation(FName ItemId, int32 Count)
{
	UDLInventoryComponent* Inv = HasAuthority() ? UDLInventoryComponent::FindFor(this) : nullptr;
	if (!Inv || ItemId.IsNone())
	{
		return;
	}
	int32 Left = Count;
	TArray<FDLInventoryEntry> Stacks;
	for (const FDLInventoryEntry& E : Inv->GetEntries())
	{
		if (E.IsStack() && E.StackId == ItemId)
		{
			Stacks.Add(E);
		}
	}
	for (const FDLInventoryEntry& E : Stacks)
	{
		if (Left <= 0)
		{
			break;
		}
		const int32 Take = FMath::Min(Left, E.Count);
		if (Inv->RemoveEntry(E.EntryId, Take))
		{
			Left -= Take;
		}
	}
}

float ADLHeroCharacter::GetMagicFind_Implementation() const
{
	return Attributes ? Attributes->GetMagicFind() : 0.f;
}

// ===================== IDLEnvironmentGear =====================

bool ADLHeroCharacter::HasTorchInHand() const
{
	for (const EDLEquipSlot Hand : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
	{
		const FDLItem* Item = GetEquippedInSlot(Hand);
		if (Item && Item->WeaponType == EDLWeaponType::Torch)
		{
			return true;
		}
	}
	// Pack inventory gear (UDLInventoryComponent::ApplyEnvironmentTags).
	return AbilitySystem && AbilitySystem->HasMatchingGameplayTag(DLTags::Equipment_Hand_Torch);
}

float ADLHeroCharacter::GetWarmTraitTotal() const
{
	// Prototype items have no Warm affix yet; pack gear sets Trait.Warm.
	return (AbilitySystem && AbilitySystem->HasMatchingGameplayTag(DLTags::Trait_Warm)) ? 1.f : 0.f;
}

bool ADLHeroCharacter::HasChestCover() const
{
	if (GetEquippedInSlot(EDLEquipSlot::Chest) || GetEquippedInSlot(EDLEquipSlot::Coat))
	{
		return true;
	}
	return AbilitySystem && (AbilitySystem->HasMatchingGameplayTag(DLTags::Equipment_Slot_Chest) || AbilitySystem->HasMatchingGameplayTag(DLTags::Equipment_Slot_Coat));
}

// ===================== IDLSocialHeroInterface =====================

FString ADLHeroCharacter::GetSocialHeroName_Implementation() const
{
	// Empty = the social pack falls back to the account / player name.
	return HeroName;
}

FName ADLHeroCharacter::GetSocialWeapon_Implementation() const
{
	const FDLItem* Weapon = GetEquippedInSlot(EDLEquipSlot::MainHand);
	if (!Weapon || Weapon->WeaponType == EDLWeaponType::None)
	{
		Weapon = GetEquippedInSlot(EDLEquipSlot::OffHand);
	}
	if (!Weapon || Weapon->WeaponType == EDLWeaponType::None)
	{
		return NAME_None;
	}
	const UEnum* WeaponEnum = StaticEnum<EDLWeaponType>();
	return WeaponEnum ? FName(*WeaponEnum->GetNameStringByValue((int64)Weapon->WeaponType)) : NAME_None;
}

int64 ADLHeroCharacter::GetSocialGold_Implementation() const
{
	const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	return Inv ? Inv->GetGoldAmount() : 0;
}

bool ADLHeroCharacter::IsWearingNoArmor_Implementation() const
{
	static const EDLEquipSlot SocialArmorSlots[] =
	{
		EDLEquipSlot::Helmet, EDLEquipSlot::Shoulders, EDLEquipSlot::Chest, EDLEquipSlot::Hands,
		EDLEquipSlot::Legs, EDLEquipSlot::Boots, EDLEquipSlot::Coat
	};
	const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(this);
	for (const EDLEquipSlot ArmorSlot : SocialArmorSlots)
	{
		if (GetEquippedInSlot(ArmorSlot))
		{
			return false;   // prototype gear
		}
		FDLInventoryEntry Worn;
		if (Inv && Inv->GetEquipped(ArmorSlot, Worn))
		{
			return false;   // pack inventory gear
		}
	}
	return true;
}

bool ADLHeroCharacter::GetBestItem_Implementation(FString& OutText, FName& OutRarity) const
{
	const FDLItem* Best = nullptr;
	for (const FDLItem& Item : Equipped)
	{
		if (!Item.IsValid())
		{
			continue;
		}
		if (!Best || (uint8)Item.Rarity > (uint8)Best->Rarity || (Item.Rarity == Best->Rarity && Item.ItemLevel > Best->ItemLevel))
		{
			Best = &Item;
		}
	}
	if (!Best)
	{
		return false;
	}
	OutText = FString::Printf(TEXT("%s (item level %d)"), *Best->Name, Best->ItemLevel);
	const UEnum* RarityEnum = StaticEnum<EDLRarity>();
	OutRarity = RarityEnum ? FName(*RarityEnum->GetNameStringByValue((int64)Best->Rarity)) : NAME_None;
	return true;
}

// ===================== Death =====================

void ADLHeroCharacter::HandleDeath(AActor* Killer)
{
	if (!HasAuthority() || IsDead())
	{
		return;
	}
	Super::HandleDeath(Killer);

	// Permadeath (also logging out while downed): the server hero save is deleted, so nothing carries over.
	// Leaderboards and the Hall of the Fallen (DLSocialRecords) keep their records.
	if (UDLHeroSaveSubsystem* HeroSaves = UDLHeroSaveSubsystem::Get(this))
	{
		HeroSaves->HeroPermadeath(this);
	}

	// Analytics: where heroes die and to what. Uses the enemy's name, never a player name.
	{
		FString Cause = TEXT("unknown");
		if (const ADLCharacterBase* KillerChar = Cast<ADLCharacterBase>(Killer))
		{
			Cause = KillerChar->IsA<ADLHeroCharacter>() ? TEXT("player") : KillerChar->GetDisplayName();
		}
		else if (Killer)
		{
			Cause = Killer->GetClass()->GetName();
		}
		FGlitchless::Death(GetActorLocation(), Cause);
		FGlitchlessAttributes A;
		A.Add(TEXT("level"), CharacterLevel);
		A.Add(TEXT("cause"), Cause);
		FGlitchless::Track(TEXT("hero_death"), A);
	}

	DropAllGear();
	CurrentTarget = nullptr;
	PushHUDTarget();
	Client_Log(FString::Printf(TEXT("%s has died. Death is permanent."), *GetDisplayName()), FLinearColor(1.f, 0.2f, 0.2f));

	if (ADLGameMode* GM = GetWorld()->GetAuthGameMode<ADLGameMode>())
	{
		GM->OnHeroDied(this);
	}
}

// ===================== Log =====================

void ADLHeroCharacter::AddLocalLog(const FString& Text, FLinearColor Color)
{
	FDLLogLine Line;
	Line.Text = Text;
	Line.Color = Color;
	Line.Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	LogLines.Add(Line);
	if (LogLines.Num() > 8)
	{
		LogLines.RemoveAt(0);
	}
}

void ADLHeroCharacter::Client_Log_Implementation(const FString& Text, FLinearColor Color)
{
	AddLocalLog(Text, Color);
}

// ===================== Tick =====================

void ADLHeroCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateWeaponDrawn();
	if (GetNetMode() != NM_DedicatedServer)
	{
		FitHeldToFist(MainHandMesh, 1);
		FitHeldToFist(OffHandMesh, 0);
	}

	if (!IsLocallyControlled() || IsDead())
	{
		return;
	}

	static const bool bMoveTest = FParse::Param(FCommandLine::Get(), TEXT("DLMoveTest"));
	if (bMoveTest)
	{
		TickMoveTest(DeltaSeconds);
	}

	// Rebuild M1: bow aim. Blends the camera over the right shoulder while right mouse is held.
	{
		const float Prev = AimBlend;
		const float Goal = bAimHeld ? 1.f : 0.f;
		AimBlend = FMath::FInterpTo(AimBlend, Goal, DeltaSeconds, 12.f);
		if (FMath::IsNearlyEqual(AimBlend, Goal, 0.01f)) { AimBlend = Goal; }   // snap the tail, so the FOV fully returns
		if (Prev != AimBlend && FollowCamera)
		{
			// FOV zoom stays with UDLRangedComponent (power-shot zoom); this only moves the camera over the shoulder.
			CameraBoom->SocketOffset = FMath::Lerp(FVector(0.f, 45.f, 70.f), FVector(0.f, 75.f, 55.f), AimBlend);
		}
	}

	// Hold left click to keep attacking; one early click is remembered.
	if ((bLightHeld || bLightBuffered) && CanStartAttack() && AbilitySystem
		&& !AbilitySystem->HasMatchingGameplayTag(DLTags::State_Attacking)
		&& !AbilitySystem->HasMatchingGameplayTag(DLAbilityTags::State_AnimLocked)
		&& !IsDowned())
	{
		bLightBuffered = false;
		TryActivateInputId(InputLightAttack);
	}

	// Drop a dead or far away target.
	if (CurrentTarget && (CurrentTarget->IsDead() || FVector::Dist(CurrentTarget->GetActorLocation(), GetActorLocation()) > 4000.f))
	{
		CurrentTarget = nullptr;
		Server_SetTarget(nullptr);
		PushHUDTarget();
	}

	if (bShowHelp && GetWorld()->GetTimeSeconds() > HelpAutoHideTime)
	{
		bShowHelp = false;
		HelpAutoHideTime = TNumericLimits<float>::Max();
	}

	const float Now = GetWorld()->GetTimeSeconds();
	LogLines.RemoveAll([Now](const FDLLogLine& L) { return Now - L.Time > 10.f; });
}

// ===================== Input =====================

void ADLHeroCharacter::CreateInputAssets()
{
	if (InputContext)
	{
		return;
	}

	// Built-in input: used only until the settings pack assets exist (Tools/make_input_assets.py creates
	// /Game/Input/Contexts/IMC_* with player-mappable names). Same default layout as the pack (KEYBINDS_DEFAULTS.md)
	// for the actions the hero has, keyboard and controller, but NOT rebindable: rebinding needs the pack IMCs.
	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = NewObject<UInputAction>(this, FName(Name));
		Action->ValueType = Type;
		return Action;
	};

	IA_Move   = MakeAction(TEXT("IA_Move"), EInputActionValueType::Axis2D);
	IA_Look   = MakeAction(TEXT("IA_Look"), EInputActionValueType::Axis2D);
	IA_Zoom   = MakeAction(TEXT("IA_Zoom"), EInputActionValueType::Axis1D);
	IA_Jump   = MakeAction(TEXT("IA_Jump"), EInputActionValueType::Boolean);
	IA_Sprint = MakeAction(TEXT("IA_Sprint"), EInputActionValueType::Boolean);
	IA_SprintHold = MakeAction(TEXT("IA_SprintHold"), EInputActionValueType::Boolean);
	IA_SprintHold->bConsumeInput = false;	// Shift stays the relic bar modifier too (Shift+1..8)
	IA_Crouch = MakeAction(TEXT("IA_Crouch"), EInputActionValueType::Boolean);
	IA_Dodge  = MakeAction(TEXT("IA_Dodge"), EInputActionValueType::Boolean);
	IA_Light  = MakeAction(TEXT("IA_Light"), EInputActionValueType::Boolean);
	IA_Heavy  = MakeAction(TEXT("IA_Heavy"), EInputActionValueType::Boolean);
	IA_Target = MakeAction(TEXT("IA_Target"), EInputActionValueType::Boolean);
	IA_Equip  = MakeAction(TEXT("IA_Equip"), EInputActionValueType::Boolean);
	IA_Help   = MakeAction(TEXT("IA_Help"), EInputActionValueType::Boolean);
	IA_Menu   = MakeAction(TEXT("IA_Menu"), EInputActionValueType::Boolean);
	IA_Mount  = MakeAction(TEXT("IA_Mount"), EInputActionValueType::Boolean);
	IA_Pickup = MakeAction(TEXT("IA_Pickup"), EInputActionValueType::Boolean);
	IA_ReturnSpell   = MakeAction(TEXT("IA_ReturnSpell"), EInputActionValueType::Boolean);
	IA_RelicModifier = MakeAction(TEXT("IA_RelicModifier"), EInputActionValueType::Boolean);
	IA_PadLayerL     = MakeAction(TEXT("IA_PadLayerL"), EInputActionValueType::Boolean);
	IA_PadLayerR     = MakeAction(TEXT("IA_PadLayerR"), EInputActionValueType::Boolean);
	IA_Skills.Reset();
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		IA_Skills.Add(MakeAction(*FString::Printf(TEXT("IA_Skill%d"), i), EInputActionValueType::Boolean));
	}
	IA_Relics.Reset();
	for (int32 i = 0; i < 8; ++i)
	{
		IA_Relics.Add(MakeAction(*FString::Printf(TEXT("IA_Relic%d"), i + 1), EInputActionValueType::Boolean));
	}

	InputContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Hero"));

	// Chord helpers: "only while Layer is held" and "never while Layer is held".
	auto AddChord = [this](FEnhancedActionKeyMapping& M, UInputAction* Layer)
	{
		UInputTriggerChordAction* Chord = NewObject<UInputTriggerChordAction>(InputContext);
		Chord->ChordAction = Layer;
		M.Triggers.Add(Chord);
	};
	auto AddBlocker = [this](FEnhancedActionKeyMapping& M, UInputAction* Layer)
	{
		UInputTriggerChordBlocker* Blocker = NewObject<UInputTriggerChordBlocker>(InputContext);
		Blocker->ChordAction = Layer;
		M.Triggers.Add(Blocker);
	};
	// A plain controller button must not fire while a skill layer is held (LB + A is skill 1, not jump).
	auto MapPadPlain = [this, &AddBlocker](UInputAction* Action, const FKey& Key) -> FEnhancedActionKeyMapping&
	{
		FEnhancedActionKeyMapping& M = InputContext->MapKey(Action, Key);
		AddBlocker(M, IA_PadLayerL);
		AddBlocker(M, IA_PadLayerR);
		return M;
	};

	// ---------------------------------------------------------------- keyboard and mouse
	// WASD -> 2D axis (X = right, Y = forward).
	{
		FEnhancedActionKeyMapping& W = InputContext->MapKey(IA_Move, EKeys::W);
		W.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(InputContext));
	}
	{
		FEnhancedActionKeyMapping& S = InputContext->MapKey(IA_Move, EKeys::S);
		S.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(InputContext));
		S.Modifiers.Add(NewObject<UInputModifierNegate>(InputContext));
	}
	{
		FEnhancedActionKeyMapping& A = InputContext->MapKey(IA_Move, EKeys::A);
		A.Modifiers.Add(NewObject<UInputModifierNegate>(InputContext));
	}
	InputContext->MapKey(IA_Move, EKeys::D);

	{
		// Mouse sensitivity / invert Y from Settings (DeathlessInput.ini), applied live.
		FEnhancedActionKeyMapping& MouseLook = InputContext->MapKey(IA_Look, EKeys::Mouse2D);
		UDLInputModifierLook* LookMod = NewObject<UDLInputModifierLook>(InputContext);
		LookMod->bGamepad = false;
		MouseLook.Modifiers.Add(LookMod);
	}
	InputContext->MapKey(IA_Zoom, EKeys::MouseWheelAxis);
	InputContext->MapKey(IA_Jump, EKeys::SpaceBar);
	// Sprint left Left Shift: Shift is the relic bar modifier (Shift+1..8), as in the pack defaults.
	InputContext->MapKey(IA_Sprint, EKeys::CapsLock);
	InputContext->MapKey(IA_SprintHold, EKeys::LeftShift);
	InputContext->MapKey(IA_Crouch, EKeys::C);
	InputContext->MapKey(IA_Dodge, EKeys::LeftControl);
	InputContext->MapKey(IA_Dodge, EKeys::ThumbMouseButton);
	InputContext->MapKey(IA_Light, EKeys::LeftMouseButton);
	InputContext->MapKey(IA_Heavy, EKeys::RightMouseButton);
	InputContext->MapKey(IA_Target, EKeys::Tab);
	InputContext->MapKey(IA_Equip, EKeys::G);
	InputContext->MapKey(IA_Pickup, EKeys::F);	// pick up the nearest ground item (controller: X / Square = Interact, which picks up too)
	InputContext->MapKey(IA_Help, EKeys::F1);
	InputContext->MapKey(IA_Menu, EKeys::Escape);
	InputContext->MapKey(IA_Menu, EKeys::F10);
	InputContext->MapKey(IA_Mount, EKeys::H);
	InputContext->MapKey(IA_ReturnSpell, EKeys::B);
	InputContext->MapKey(IA_RelicModifier, EKeys::LeftShift);

	const FKey SkillKeys[NumSkillSlots] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Q, EKeys::E, EKeys::R, EKeys::Nine };	// legendary spell on 9: F is pick up (Whitie R4)
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		FEnhancedActionKeyMapping& M = InputContext->MapKey(IA_Skills[i], SkillKeys[i]);
		if (i < 8)
		{
			AddBlocker(M, IA_RelicModifier);	// Shift+1 is relic 1, not skill 1
		}
	}
	for (int32 i = 0; i < 8; ++i)
	{
		AddChord(InputContext->MapKey(IA_Relics[i], SkillKeys[i]), IA_RelicModifier);
	}

	// ---------------------------------------------------------------- controller (any pad UE sees as a gamepad)
	{
		FEnhancedActionKeyMapping& Stick = InputContext->MapKey(IA_Move, EKeys::Gamepad_Left2D);
		UDLInputModifierStickDeadZone* Dead = NewObject<UDLInputModifierStickDeadZone>(InputContext);
		Dead->bRightStick = false;
		Stick.Modifiers.Add(Dead);
	}
	{
		FEnhancedActionKeyMapping& Stick = InputContext->MapKey(IA_Look, EKeys::Gamepad_Right2D);
		UDLInputModifierStickDeadZone* Dead = NewObject<UDLInputModifierStickDeadZone>(InputContext);
		Dead->bRightStick = true;
		Stick.Modifiers.Add(Dead);
		UDLInputModifierLook* LookMod = NewObject<UDLInputModifierLook>(InputContext);
		LookMod->bGamepad = true;
		Stick.Modifiers.Add(LookMod);
	}
	InputContext->MapKey(IA_PadLayerL, EKeys::Gamepad_LeftShoulder).Triggers.Add(NewObject<UDLInputTriggerLayer>(InputContext));
	InputContext->MapKey(IA_PadLayerR, EKeys::Gamepad_LeftTriggerAxis).Triggers.Add(NewObject<UDLInputTriggerLayer>(InputContext));

	MapPadPlain(IA_Jump, EKeys::Gamepad_FaceButton_Bottom);
	MapPadPlain(IA_Dodge, EKeys::Gamepad_FaceButton_Right);
	MapPadPlain(IA_Equip, EKeys::Gamepad_FaceButton_Left);
	MapPadPlain(IA_Target, EKeys::Gamepad_DPad_Right);
	MapPadPlain(IA_Mount, EKeys::Gamepad_DPad_Up);
	{
		FEnhancedActionKeyMapping& Hold = MapPadPlain(IA_ReturnSpell, EKeys::Gamepad_DPad_Down);
		UInputTriggerHold* HoldTrigger = NewObject<UInputTriggerHold>(InputContext);
		HoldTrigger->HoldTimeThreshold = 0.6f;
		Hold.Triggers.Add(HoldTrigger);
	}
	InputContext->MapKey(IA_Sprint, EKeys::Gamepad_LeftThumbstick);
	InputContext->MapKey(IA_Target, EKeys::Gamepad_RightThumbstick);
	InputContext->MapKey(IA_Light, EKeys::Gamepad_RightShoulder);
	InputContext->MapKey(IA_Heavy, EKeys::Gamepad_RightTriggerAxis);
	InputContext->MapKey(IA_Menu, EKeys::Gamepad_Special_Right);

	// Cross hotbar: hold LB + face/D-pad = skills 1-8, hold LT + face = skills 9-12, hold both = relics 1-8.
	const FKey PadSlotKeys[8] = { EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top,
		EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left };
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		const bool bLow = i < 8;
		FEnhancedActionKeyMapping& M = InputContext->MapKey(IA_Skills[i], PadSlotKeys[bLow ? i : i - 8]);
		AddChord(M, bLow ? IA_PadLayerL : IA_PadLayerR);
		AddBlocker(M, bLow ? IA_PadLayerR : IA_PadLayerL);
	}
	for (int32 i = 0; i < 8; ++i)
	{
		FEnhancedActionKeyMapping& M = InputContext->MapKey(IA_Relics[i], PadSlotKeys[i]);
		AddChord(M, IA_PadLayerL);
		AddChord(M, IA_PadLayerR);
	}
}

void ADLHeroCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	CreateInputAssets();

	// core-07 / core-18: the settings pack contexts (IMC_Default/Skills/Relics/Gamepad) drive the hero when they exist,
	// so Settings > Keybinds rebinds (Enhanced Input user settings) reach gameplay, keyboard and controller alike.
	// Until those assets are made the built-in IMC_Hero above is used (same layout, not rebindable).
	UDLKeybindSubsystem* Keys = nullptr;
	bUsingPackInput = false;
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		ULocalPlayer* LP = PC->GetLocalPlayer();
		Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		if (Keys)
		{
			// Never ClearAllMappings here: it would also drop the pack contexts and any menu (CommonUI) context.
			bUsingPackInput = Keys->AddGameplayContexts() > 0 && Keys->FindGameplayAction(TEXT("IA_Move")) != nullptr;
			if (!bUsingPackInput)
			{
				Keys->RemoveGameplayContexts();
				UE_LOG(LogTemp, Warning, TEXT("DLHero: settings pack input contexts missing; using built-in keys (not rebindable). Run Tools/make_input_assets.py."));
			}
		}
		else if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LP))
		{
			Subsystem->ClearAllMappings();
			Subsystem->AddMappingContext(InputContext, 0);
		}
	}

	// Pack action by asset name, or the built-in one. Null = not bound (pack without that row).
	auto Pick = [this, Keys](const TCHAR* PackName, UInputAction* BuiltIn) -> const UInputAction*
	{
		return bUsingPackInput ? Keys->FindGameplayAction(FName(PackName)) : BuiltIn;
	};

	// Hero actions the pack has no row for yet keep their old keys in a small extra context above the pack ones.
	// They do not consume the key, so a pack action rebound onto C or F1 still fires as well.
	if (Keys)
	{
		UInputMappingContext* Runtime = InputContext;
		int32 RuntimePriority = 0;
		if (bUsingPackInput)
		{
			if (!ExtrasContext)	// built once per hero (re-possession must not map the keys twice)
			{
				struct FExtra { const TCHAR* PackName; UInputAction* Action; FKey Key; };
				// IA_Pickup: F until the pack input assets are rebuilt with the Pickup row (make_core_assets.py --force=input).
				const FExtra Extras[] = { { TEXT("IA_Crouch"), IA_Crouch.Get(), EKeys::C }, { TEXT("IA_Help"), IA_Help.Get(), EKeys::F1 }, { TEXT("IA_Pickup"), IA_Pickup.Get(), EKeys::F } };
				for (const FExtra& E : Extras)
				{
					if (Keys->FindGameplayAction(FName(E.PackName)))
					{
						continue;
					}
					if (!ExtrasContext)
					{
						ExtrasContext = NewObject<UInputMappingContext>(this, TEXT("IMC_HeroExtras"));
					}
					E.Action->bConsumeInput = false;
					ExtrasContext->MapKey(E.Action, E.Key);
				}
				// Pack built before R4 (no IA_Pickup row): its IMC_Skills still has the legendary spell (Skill.12) on F, so F
				// both picks up and casts. Put the spell on 9 here as well (where it lives after the rebuild) and tell the player
				// to rebuild the input assets. The pack action asset itself is not modified.
				if (!Keys->FindGameplayAction(TEXT("IA_Pickup")))
				{
					if (const UInputAction* PackSkill12 = Keys->FindGameplayAction(TEXT("IA_Skill12")))
					{
						if (!ExtrasContext)
						{
							ExtrasContext = NewObject<UInputMappingContext>(this, TEXT("IMC_HeroExtras"));
						}
						ExtrasContext->MapKey(PackSkill12, EKeys::Nine);
					}
					static bool bDLHeroWarnedOldPickupInput = false;	// once per session, not per hero / re-possession
					if (!bDLHeroWarnedOldPickupInput)
					{
						bDLHeroWarnedOldPickupInput = true;
						const FString OldInputMsg = TEXT("Input assets are older than R4: F picks up items AND casts the legendary weapon spell (also on 9 now). Run run_core_assets.bat --force=input (make_core_assets.py) on the PC to rebuild IMC/DT_InputActions.");
						UE_LOG(LogDeathless, Warning, TEXT("DLHero: %s"), *OldInputMsg);
						if (GEngine)
						{
							GEngine->AddOnScreenDebugMessage(-1, 15.f, FColor::Orange, OldInputMsg);
						}
					}
				}
			}
			// Hold Shift to sprint: the pack's IMC_Default only has Sprint on Caps Lock (a toggle).
			if (!ExtrasContext)
			{
				ExtrasContext = NewObject<UInputMappingContext>(this, TEXT("IMC_HeroExtras"));
			}
			if (!ExtrasContext->GetMappings().ContainsByPredicate([this](const FEnhancedActionKeyMapping& M) { return M.Action == IA_SprintHold; }))
			{
				ExtrasContext->MapKey(IA_SprintHold, EKeys::LeftShift);
			}
			Runtime = ExtrasContext;	// null when the pack covers everything
			RuntimePriority = 3;
		}
		Keys->SetRuntimeContext(Runtime, RuntimePriority);
	}

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!Input)
	{
		return;
	}

	auto Bind = [this, Input](const UInputAction* Action, ETriggerEvent Event, void (ADLHeroCharacter::*Func)())
	{
		if (Action)
		{
			Input->BindAction(Action, Event, this, Func);
		}
	};
	auto BindValue = [this, Input](const UInputAction* Action, ETriggerEvent Event, void (ADLHeroCharacter::*Func)(const FInputActionValue&))
	{
		if (Action)
		{
			Input->BindAction(Action, Event, this, Func);
		}
	};
	// Crouch and Help come from the pack when it gets those rows, else from IMC_HeroExtras / IMC_Hero.
	const UInputAction* CrouchAction = bUsingPackInput && Keys->FindGameplayAction(TEXT("IA_Crouch")) ? Keys->FindGameplayAction(TEXT("IA_Crouch")) : IA_Crouch.Get();
	const UInputAction* HelpAction = bUsingPackInput && Keys->FindGameplayAction(TEXT("IA_Help")) ? Keys->FindGameplayAction(TEXT("IA_Help")) : IA_Help.Get();
	const UInputAction* PickupAction = bUsingPackInput && Keys->FindGameplayAction(TEXT("IA_Pickup")) ? Keys->FindGameplayAction(TEXT("IA_Pickup")) : IA_Pickup.Get();

	BindValue(Pick(TEXT("IA_Move"), IA_Move), ETriggerEvent::Triggered, &ADLHeroCharacter::Input_Move);
	BindValue(Pick(TEXT("IA_Look"), IA_Look), ETriggerEvent::Triggered, &ADLHeroCharacter::Input_Look);
	BindValue(Pick(TEXT("IA_CameraZoom"), IA_Zoom), ETriggerEvent::Triggered, &ADLHeroCharacter::Input_Zoom);
	Bind(Pick(TEXT("IA_Jump"), IA_Jump), ETriggerEvent::Started, &ADLHeroCharacter::Input_JumpPressed);
	Bind(Pick(TEXT("IA_Jump"), IA_Jump), ETriggerEvent::Completed, &ADLHeroCharacter::Input_JumpReleased);
	Bind(Pick(TEXT("IA_Sprint"), IA_Sprint), ETriggerEvent::Started, &ADLHeroCharacter::Input_SprintPressed);
	Bind(Pick(TEXT("IA_Sprint"), IA_Sprint), ETriggerEvent::Completed, &ADLHeroCharacter::Input_SprintReleased);
	Bind(IA_SprintHold.Get(), ETriggerEvent::Started, &ADLHeroCharacter::Input_SprintHoldPressed);
	Bind(IA_SprintHold.Get(), ETriggerEvent::Completed, &ADLHeroCharacter::Input_SprintHoldReleased);
	Bind(CrouchAction, ETriggerEvent::Started, &ADLHeroCharacter::Input_CrouchPressed);
	Bind(CrouchAction, ETriggerEvent::Completed, &ADLHeroCharacter::Input_CrouchReleased);
	Bind(Pick(TEXT("IA_Dodge"), IA_Dodge), ETriggerEvent::Started, &ADLHeroCharacter::Input_Dodge);
	Bind(Pick(TEXT("IA_AttackLight"), IA_Light), ETriggerEvent::Started, &ADLHeroCharacter::Input_LightPressed);
	Bind(Pick(TEXT("IA_AttackLight"), IA_Light), ETriggerEvent::Completed, &ADLHeroCharacter::Input_LightReleased);
	Bind(Pick(TEXT("IA_AttackHeavy"), IA_Heavy), ETriggerEvent::Started, &ADLHeroCharacter::Input_HeavyPressed);
	Bind(Pick(TEXT("IA_AttackHeavy"), IA_Heavy), ETriggerEvent::Completed, &ADLHeroCharacter::Input_HeavyReleased);
	HeavyPollAction = Pick(TEXT("IA_AttackHeavy"), IA_Heavy);   // playtest_8dec_b
	Bind(Pick(TEXT("IA_TargetNext"), IA_Target), ETriggerEvent::Started, &ADLHeroCharacter::Input_CycleTarget);
	Bind(Pick(TEXT("IA_Interact"), IA_Equip), ETriggerEvent::Started, &ADLHeroCharacter::Input_Equip);
	Bind(HelpAction, ETriggerEvent::Started, &ADLHeroCharacter::Input_ToggleHelp);
	Bind(PickupAction, ETriggerEvent::Started, &ADLHeroCharacter::Input_PickUp);
	Bind(Pick(TEXT("IA_UI_Menu"), IA_Menu), ETriggerEvent::Started, &ADLHeroCharacter::Input_Menu);
	Bind(Pick(TEXT("IA_Mount"), IA_Mount), ETriggerEvent::Started, &ADLHeroCharacter::Input_Mount);
	// Triggered (not Started): the pad mapping holds 0.6 s first. Input_ReturnSpell fires once per press.
	Bind(Pick(TEXT("IA_ReturnSpell"), IA_ReturnSpell), ETriggerEvent::Triggered, &ADLHeroCharacter::Input_ReturnSpell);
	Bind(Pick(TEXT("IA_ReturnSpell"), IA_ReturnSpell), ETriggerEvent::Completed, &ADLHeroCharacter::Input_ReturnSpellReleased);
	if (bUsingPackInput)
	{
		// The hero has one "cycle target" action: target previous (pad D-pad left) and target nearest / lock on
		// (MMB, pad R3) use it too until a lock-on exists.
		Bind(Keys->FindGameplayAction(TEXT("IA_TargetPrev")), ETriggerEvent::Started, &ADLHeroCharacter::Input_CycleTarget);
		Bind(Keys->FindGameplayAction(TEXT("IA_TargetLock")), ETriggerEvent::Started, &ADLHeroCharacter::Input_CycleTarget);
	}

	typedef void (ADLHeroCharacter::*FDLHeroInputFunc)();
	const FDLHeroInputFunc SkillFuncs[NumSkillSlots] =
	{
		&ADLHeroCharacter::Input_Skill0, &ADLHeroCharacter::Input_Skill1, &ADLHeroCharacter::Input_Skill2, &ADLHeroCharacter::Input_Skill3,
		&ADLHeroCharacter::Input_Skill4, &ADLHeroCharacter::Input_Skill5, &ADLHeroCharacter::Input_Skill6, &ADLHeroCharacter::Input_Skill7,
		&ADLHeroCharacter::Input_Skill8, &ADLHeroCharacter::Input_Skill9, &ADLHeroCharacter::Input_Skill10, &ADLHeroCharacter::Input_Skill11
	};
	for (int32 i = 0; i < NumSkillSlots; ++i)
	{
		// Pack: IA_Skill01..IA_Skill12 (slot 1 = 1, slot 9 = Q, slot 12 = 9 / legendary spell; F is pick up since R4).
		Bind(Pick(*FString::Printf(TEXT("IA_Skill%02d"), i + 1), IA_Skills[i]), ETriggerEvent::Started, SkillFuncs[i]);
	}

	const FDLHeroInputFunc RelicDown[8] =
	{
		&ADLHeroCharacter::Input_Relic0, &ADLHeroCharacter::Input_Relic1, &ADLHeroCharacter::Input_Relic2, &ADLHeroCharacter::Input_Relic3,
		&ADLHeroCharacter::Input_Relic4, &ADLHeroCharacter::Input_Relic5, &ADLHeroCharacter::Input_Relic6, &ADLHeroCharacter::Input_Relic7
	};
	const FDLHeroInputFunc RelicUp[8] =
	{
		&ADLHeroCharacter::Input_Relic0Up, &ADLHeroCharacter::Input_Relic1Up, &ADLHeroCharacter::Input_Relic2Up, &ADLHeroCharacter::Input_Relic3Up,
		&ADLHeroCharacter::Input_Relic4Up, &ADLHeroCharacter::Input_Relic5Up, &ADLHeroCharacter::Input_Relic6Up, &ADLHeroCharacter::Input_Relic7Up
	};
	for (int32 i = 0; i < 8; ++i)
	{
		// Pack: IA_Relic1..IA_Relic8 (Shift + 1..8, LB + LT + face/D-pad).
		const UInputAction* RelicAction = Pick(*FString::Printf(TEXT("IA_Relic%d"), i + 1), IA_Relics[i]);
		Bind(RelicAction, ETriggerEvent::Started, RelicDown[i]);
		Bind(RelicAction, ETriggerEvent::Completed, RelicUp[i]);
	}
	SetupPackSkillInput(Input, Keys); // R5: skill key release, keys 0 - = T V K, draft UI host (DLHeroSkillRouting.cpp)
}

void ADLHeroCharacter::TryActivateInputId(int32 InputId)
{
	if (!AbilitySystem || IsDead() || IsDowned())
	{
		return;
	}
	// R5: the pack skill component owns the key when it has a skill there (prototype slot = fallback).
	if (InputId >= 0 && InputId < NumSkillSlots && RoutePackSkillKey(InputId))
	{
		return;
	}

	// Paired ultimate (R5): with an eligible partner close (rose-gold R slot) R sends the paired invite instead of
	// casting; R again while waiting cancels it and casts the normal ultimate. A refused request casts this slot.
	if (InputId == SlotUltimate && IsLocallyControlled())
	{
		if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(this); Paired && Paired->TryPairedUltimateInputFrom(SlotUltimate))
		{
			return;
		}
	}

	// Friendly feedback for skill keys.
	if (InputId >= 0 && InputId < NumSkillSlots)
	{
		const FDLSkillDef* Def = GetSkillDefForSlot(InputId);
		if (!Def)
		{
			if (InputId < 8)
			{
				AddLocalLog(FString::Printf(TEXT("Slot %s unlocks at level %d"), *GetBoundSlotKeyLabel(InputId), InputId * 2), FLinearColor(0.7f, 0.7f, 0.7f));
			}
			return;
		}
		if (GetMana() < Def->ManaCost && !IsSlotOnCooldown(InputId))
		{
			AddLocalLog(TEXT("Not enough mana"), FLinearColor(0.4f, 0.6f, 1.f));
			return;
		}
	}

	// Fix pack "bows": with a bow or crossbow the two attack inputs go to the arrow shots.
	if (Ranged)
	{
		InputId = Ranged->RemapAttackInput(InputId);
	}
	const int32 SpecInputId = (InputId >= 0 && InputId < NumSkillSlots) ? PrototypeSkillInputBase + InputId : InputId;	// R5: prototype slot specs
	if (FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromInputID(SpecInputId))
	{
		AbilitySystem->TryActivateAbility(Spec->Handle);
	}
}

/** Card draft open (State.Drafting from the skill component's GE, replicated to the owner): the hero can't act or move. */
static bool DLHeroInputIsDrafting(const ADLHeroCharacter* Hero)
{
	const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(DLAbilityTags::State_Drafting);
}

void ADLHeroCharacter::Input_Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!Controller || DLHeroInputIsDrafting(this))
	{
		return;
	}
	// Rooted / charged / channelled pack casts (State.Rooted loose tag, added on server and predicting client),
	// and crowd control on the hero (Status.Stun/Freeze/Knockup/Charm/Fear/Root from the replicated status GE).
	if (AbilitySystem && (AbilitySystem->HasMatchingGameplayTag(DLAbilityTags::State_Rooted) || DLAbilityTags::IsMovementControlled(AbilitySystem)))
	{
		return;
	}
	const FRotator Yaw(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const float RangedScale = Ranged ? Ranged->GetMoveInputScale() : 1.f;   // fix pack "bows": slower while a bow is drawn
	AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Axis.Y * RangedScale);
	AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), Axis.X * RangedScale);
}

void ADLHeroCharacter::Input_Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(-Axis.Y);
}

void ADLHeroCharacter::Input_Zoom(const FInputActionValue& Value)
{
	CameraBoom->TargetArmLength = FMath::Clamp(CameraBoom->TargetArmLength - Value.Get<float>() * 60.f, 200.f, 1000.f);
}

void ADLHeroCharacter::Input_JumpPressed()
{
	if (DLHeroInputIsDrafting(this) || DLAbilityTags::HasHardControl(AbilitySystem))
	{
		return;
	}
	// Glider (once owned): Space in the air from 6 m+ opens it, Space while gliding closes it. Otherwise the normal
	// jump / climb / mantle below.
	if (UDLTraversalMovementComponent* GlideMove = Cast<UDLTraversalMovementComponent>(GetCharacterMovement()))
	{
		if (GlideMove->HandleJumpPressedInAir())
		{
			return;
		}
	}
	Jump();
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->bWantsToClimb = true;
	}
}

void ADLHeroCharacter::Input_Mount()
{
	if (DLHeroInputIsDrafting(this) || IsDowned() || IsDead() || !AbilitySystem)
	{
		return;
	}
	// Server-only ability: the client's activation is forwarded to the server (summon cast, then mount; dismount is instant).
	FGameplayTagContainer MountTags;
	MountTags.AddTag(DLTraversalTags::Ability_MountToggle);
	AbilitySystem->TryActivateAbilitiesByTag(MountTags);
}

void ADLHeroCharacter::Input_JumpReleased()
{
	StopJumping();
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->bWantsToClimb = false;
	}
}

void ADLHeroCharacter::Input_SprintPressed()
{
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		// Settings > Gameplay "Toggle sprint" (DeathlessInput.ini bToggleSprint): a press flips sprint, so a click
		// stick (L3) or Caps Lock works; off = hold to sprint.
		Move->bWantsToSprint = UDLInputSettings::Get()->bToggleSprint ? !Move->bWantsToSprint : true;
	}
}

void ADLHeroCharacter::Input_SprintHoldPressed()
{
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->bWantsToSprint = true;
	}
}

void ADLHeroCharacter::Input_SprintHoldReleased()
{
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->bWantsToSprint = false;
	}
}

void ADLHeroCharacter::Input_SprintReleased()
{
	if (UDLInputSettings::Get()->bToggleSprint)
	{
		return;
	}
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->bWantsToSprint = false;
	}
}

void ADLHeroCharacter::Input_CrouchPressed()
{
	Crouch();
}

void ADLHeroCharacter::Input_CrouchReleased()
{
	UnCrouch();
}

void ADLHeroCharacter::Input_Dodge()
{
	if (DLHeroInputIsDrafting(this) || IsDowned() || DLAbilityTags::HasHardControl(AbilitySystem))
	{
		return;
	}
	if (UDLCharacterMovementComponent* Move = GetDLMovement())
	{
		Move->RequestDodge();
		// Tutorial step "Dodge" (Q_Y00_02): sent only while that objective is current.
		if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(this))
		{
			Quests->ReportTutorialInput(TEXT("Dodge"));
		}
	}
}

void ADLHeroCharacter::Input_RelicPressed(int32 SlotIndex)
{
	if (DLHeroInputIsDrafting(this) || IsDowned() || IsDead())
	{
		return;
	}
	// Relic spells are item skills the relic bar grants at FirstRelicInput + slot (UDLRelicBarComponent::GrantSlot).
	const int32 InputId = UDLSkillComponent::FirstRelicInput + SlotIndex;
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(this))
	{
		Skills->InputPressed(InputId);
	}
	else if (AbilitySystem)
	{
		AbilitySystem->AbilityLocalInputPressed(InputId);
	}
}

void ADLHeroCharacter::Input_RelicReleased(int32 SlotIndex)
{
	const int32 InputId = UDLSkillComponent::FirstRelicInput + SlotIndex;
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(this))
	{
		Skills->InputReleased(InputId);
	}
	else if (AbilitySystem)
	{
		AbilitySystem->AbilityLocalInputReleased(InputId);
	}
}

void ADLHeroCharacter::Input_ReturnSpell()
{
	if (bReturnSpellPressed)
	{
		return;	// Triggered repeats every frame while held: one cast per press
	}
	bReturnSpellPressed = true;
	if (DLHeroInputIsDrafting(this) || IsDowned() || IsDead() || !AbilitySystem)
	{
		return;
	}
	// Granted by the prologue quest (GrantUnlock Ability_ReturnSpell); before that this does nothing.
	// R5: B opens the destination picker (attuned Waystones -> UDLExplorationComponent::RequestReturn).
	if (!UDLQuestControlsComponent::ToggleReturnPickerFor(this)) { AbilitySystem->TryActivateAbilityByClass(UDLGameplayAbility_ReturnSpell::StaticClass()); }
}

void ADLHeroCharacter::Input_LightPressed()
{
	// hud_edit_input: a click on a window / HUD button (cursor shown) is a UI click, never an attack.
	if (DLUIInputGuard::IsPointerOverUI(Cast<APlayerController>(GetController())))
	{
		return;
	}
	// Gliding: the light attack is the Dive Strike (needs a target 8 m+ below; otherwise the normal attack runs).
	if (const UDLTraversalMovementComponent* GlideMove = Cast<UDLTraversalMovementComponent>(GetCharacterMovement());
		GlideMove && GlideMove->IsGliding() && AbilitySystem)
	{
		FGameplayTagContainer DiveTags;
		DiveTags.AddTag(DLTraversalTags::Ability_DiveStrike);
		if (AbilitySystem->TryActivateAbilitiesByTag(DiveTags))
		{
			return;
		}
	}
	bLightHeld = true;
	if (Ranged)
	{
		Ranged->SetAttackHeld(false, true);   // fix pack "bows"
	}
	if (!CanStartAttack())
	{
		bLightBuffered = true;
		return;
	}
	TryActivateInputId(InputLightAttack);
}

void ADLHeroCharacter::Input_LightReleased()
{
	bLightHeld = false;
	if (Ranged)
	{
		Ranged->SetAttackHeld(false, false);   // fix pack "bows": letting go looses the arrow
	}
}

void ADLHeroCharacter::Input_HeavyPressed()
{
	if (DLUIInputGuard::IsPointerOverUI(Cast<APlayerController>(GetController())))   // hud_edit_input
	{
		return;
	}
	if (HasShieldOffHand())   // rebuild M1: right mouse = block while a shield is in the off hand
	{
		bBlockHeld = true;
		Server_SetBlocking(true);
		StartHeavyChargePose();   // shield guard pose (ShieldOff family); local only for now
		return;
	}
	bAimHeld = HasBowMainHand();   // rebuild M1: bows zoom over the shoulder while right mouse is held
	bHeavyHeld = true;   // heavy_charge
	if (Ranged)
	{
		Ranged->SetAttackHeld(true, true);   // fix pack "bows"
	}
	TryActivateInputId(InputHeavyAttack);
}

// playtest_8dec_b: true while a key mapped to the heavy attack action is physically down.
bool ADLHeroCharacter::IsHeavyKeyPhysicallyDown() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	const UEnhancedInputLocalPlayerSubsystem* EI = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const UInputAction* Action = HeavyPollAction.Get();
	if (!EI || !Action)
	{
		return false;
	}
	for (const FKey& Key : EI->QueryKeysMappedToAction(Action))
	{
		if (PC->IsInputKeyDown(Key))
		{
			return true;
		}
	}
	return false;
}

void ADLHeroCharacter::Input_HeavyReleased()
{
	// playtest_8dec_b (Whitie 8 Dec: right click does not charge): an input action with a Pressed trigger reports
	// Completed one frame after the press although the button is still held, which released every charge at once (a
	// plain heavy, no wind-up). While a mapped key is still down the release waits and is polled instead.
	if (IsHeavyKeyPhysicallyDown())
	{
		if (!GetWorldTimerManager().IsTimerActive(HeavyReleasePollTimer))
		{
			GetWorldTimerManager().SetTimer(HeavyReleasePollTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (!IsHeavyKeyPhysicallyDown())
				{
					GetWorldTimerManager().ClearTimer(HeavyReleasePollTimer);
					Input_HeavyReleased();
				}
			}), 0.03f, true);
		}
		return;
	}
	GetWorldTimerManager().ClearTimer(HeavyReleasePollTimer);
	bAimHeld = false;
	if (bBlockHeld)   // rebuild M1: lowering the shield releases nothing
	{
		bBlockHeld = false;
		Server_SetBlocking(false);
		StopHeavyChargePose(0.15f);
		return;
	}
	bHeavyHeld = false;   // heavy_charge
	if (Ranged)
	{
		Ranged->SetAttackHeld(true, false);
	}
	ReleaseHeavyChargeLocal();
}

// ===================== heavy_charge (Whitie 8 Dec) =====================

UDLGA_HeavyAttack* ADLHeroCharacter::FindHeavyAbility() const
{
	if (!AbilitySystem)
	{
		return nullptr;
	}
	FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromInputID(InputHeavyAttack);
	return Spec ? Cast<UDLGA_HeavyAttack>(Spec->GetPrimaryInstance()) : nullptr;
}

void ADLHeroCharacter::ReleaseHeavyChargeLocal()
{
	UDLGA_HeavyAttack* Heavy = FindHeavyAbility();
	if (!Heavy || !Heavy->IsCharging())
	{
		return;
	}
	const float Frac = Heavy->ReleaseCharge(-1.f);
	if (!HasAuthority())
	{
		Server_ReleaseHeavyCharge(Frac);
	}
}

void ADLHeroCharacter::Server_ReleaseHeavyCharge_Implementation(float Frac)
{
	Frac = FMath::Clamp(Frac, 0.f, 1.f);
	if (UDLGA_HeavyAttack* Heavy = FindHeavyAbility(); Heavy && Heavy->IsCharging())
	{
		Heavy->ReleaseCharge(Frac);
		return;
	}
	PendingHeavyReleaseFrac = Frac;
	PendingHeavyReleaseTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

bool ADLHeroCharacter::ConsumePendingHeavyRelease(float& OutFrac)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (PendingHeavyReleaseFrac < 0.f || Now - PendingHeavyReleaseTime > 1.0)
	{
		PendingHeavyReleaseFrac = -1.f;
		return false;
	}
	OutFrac = PendingHeavyReleaseFrac;
	PendingHeavyReleaseFrac = -1.f;
	return true;
}

void ADLHeroCharacter::StartHeavyChargePose()
{
	StopHeavyChargePose(0.1f);
	UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
	const FDLWeaponAnimFamily* Family = Set->FindFamilyForWeapon(GetAnimWeaponKey());
	if (HasShieldOffHand())
	{
		if (const FDLWeaponAnimFamily* Shield = Set->FindFamily(TEXT("ShieldOff")); Shield && UDLHeroAnimSettings::LoadClip(Shield->Heavy))
		{
			Family = Shield;
		}
	}
	if (!Anim || !Family || IsDead())
	{
		return;
	}
	UAnimSequenceBase* Charge = UDLHeroAnimSettings::LoadClip(Family->Charge);
	UAnimSequenceBase* Heavy = UDLHeroAnimSettings::LoadClip(Family->Heavy);
	UAnimSequenceBase* Clip = Charge ? Charge : Heavy;
	if (!Clip)
	{
		return;
	}
	const float Length = FMath::Max(0.1f, Clip->GetPlayLength());
	// Hold before the montage's own blend-out starts (0.15 s from the end).
	const float HoldAt = FMath::Min(Charge ? Length : FMath::Clamp(Family->HeavyHoldFrac, 0.05f, 0.9f) * Length, Length - 0.2f);
	if (HoldAt <= 0.02f)
	{
		return;
	}
	// Reach the wind-up pose in about 60% of the full charge time.
	const float Rate = FMath::Clamp(HoldAt / FMath::Max(0.15f, Set->HeavyMaxChargeSec * 0.6f), 0.6f, 2.5f);
	UAnimMontage* Montage = Anim->PlaySlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.08f, 0.15f, Rate);
	if (!Montage)
	{
		return;
	}
	HeavyChargeMontage = Montage;
	bHeavyChargeOnHeavyClip = (Charge == nullptr);
	TWeakObjectPtr<ADLHeroCharacter> WeakThis(this);
	TWeakObjectPtr<UAnimMontage> WeakMontage(Montage);
	GetWorldTimerManager().SetTimer(HeavyHoldTimer, FTimerDelegate::CreateLambda([WeakThis, WeakMontage]()
	{
		if (WeakThis.IsValid() && WeakMontage.IsValid() && WeakThis->HeavyChargeMontage == WeakMontage)
		{
			if (UAnimInstance* Instance = WeakThis->GetMesh()->GetAnimInstance())
			{
				Instance->Montage_Pause(WeakMontage.Get());   // hold the wind-up until right click is let go
			}
		}
	}), FMath::Max(0.01f, HoldAt / Rate - 0.02f), false);
}

bool ADLHeroCharacter::ResumeHeavyChargePose(float Duration)
{
	GetWorldTimerManager().ClearTimer(HeavyHoldTimer);
	UAnimMontage* Montage = HeavyChargeMontage.Get();
	HeavyChargeMontage.Reset();
	UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!Montage || !Anim || !bHeavyChargeOnHeavyClip || !Anim->Montage_IsActive(Montage))
	{
		return false;   // separate Charge clip (or nothing held): the Heavy clip plays from its start
	}
	// Finish the same clip from the held wind-up, fitted to the swing time.
	const float Remaining = FMath::Max(0.05f, Montage->GetPlayLength() - Anim->Montage_GetPosition(Montage));
	Anim->Montage_SetPlayRate(Montage, FMath::Clamp(Remaining / FMath::Max(0.1f, Duration), 0.6f, 2.5f));
	Anim->Montage_Resume(Montage);
	return true;
}

void ADLHeroCharacter::StopHeavyChargePose(float BlendOut)
{
	GetWorldTimerManager().ClearTimer(HeavyHoldTimer);
	UAnimMontage* Montage = HeavyChargeMontage.Get();
	HeavyChargeMontage.Reset();
	if (Montage && GetMesh())
	{
		if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
		{
			Anim->Montage_Stop(BlendOut, Montage);
		}
	}
}

void ADLHeroCharacter::Input_CycleTarget()
{
	const FVector ViewDir = GetControlRotation().Vector().GetSafeNormal2D();
	const FVector Here = GetActorLocation();

	struct FCandidate { ADLCharacterBase* Actor; float Score; };
	TArray<FCandidate> Candidates;
	for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
	{
		ADLEnemyCharacter* Enemy = *It;
		if (Enemy->IsDead() || Enemy->IsHidden())   // enemy_ai_fix v2: hidden ambushers cannot be tab-targeted
		{
			continue;
		}
		const FVector Delta = Enemy->GetActorLocation() - Here;
		const float Dist = Delta.Size();
		if (Dist > 2500.f)
		{
			continue;
		}
		const float Dot = FVector::DotProduct(ViewDir, Delta.GetSafeNormal2D());
		if (Dot < 0.3f && Dist > 400.f)
		{
			continue;
		}
		Candidates.Add({ Enemy, (1.f - Dot) * 2000.f + Dist });
	}
	if (Candidates.Num() == 0)
	{
		CurrentTarget = nullptr;
		Server_SetTarget(nullptr);
		PushHUDTarget();
		return;
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });

	int32 Next = 0;
	const int32 CurrentIndex = Candidates.IndexOfByPredicate([this](const FCandidate& C) { return C.Actor == CurrentTarget; });
	if (CurrentIndex != INDEX_NONE)
	{
		Next = (CurrentIndex + 1) % Candidates.Num();
	}
	CurrentTarget = Candidates[Next].Actor;
	Server_SetTarget(CurrentTarget);
	PushHUDTarget();
	// Tutorial step "TabTarget" (Q_Y00_02): sent only while that objective is current.
	if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(this))
	{
		Quests->ReportTutorialInput(TEXT("TabTarget"));
	}
}

void ADLHeroCharacter::PushHUDTarget()
{
	// The pack HUD's target frame only shows what SetHUDTarget is given (party-frame clicks did it before; Tab did not).
	if (!IsLocallyControlled())
	{
		return;
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UDLHUDSubsystem* HUDSub = UDLHUDSubsystem::Get(PC))
		{
			HUDSub->SetHUDTarget(CurrentTarget.Get());
		}
	}
}

void ADLHeroCharacter::Server_SetTarget_Implementation(ADLCharacterBase* NewTarget)
{
	CurrentTarget = (NewTarget && IsHostileTo(NewTarget)) ? NewTarget : nullptr;
}

void ADLHeroCharacter::Input_Equip()
{
	// Downed: G is "Rise again" (the free revive is a button, never automatic; Whitie 4 Dec).
	if (IsDowned())
	{
		if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(this))
		{
			if (Death->GetFreeRevives() > 0)
			{
				Death->RequestUseFreeRevive();
			}
			else
			{
				AddLocalLog(TEXT("No free revive left."), FLinearColor(1.f, 0.4f, 0.3f));
			}
		}
		return;
	}
	if (IsDead())
	{
		return;
	}
	// Royal UI loot roll waiting for this player: its Greed key (default G, the same key as Interact) answers the roll
	// (UDLRoyalWindowSubsystem::Tick), so this press does nothing else. The pad's Interact (X / Square) is not the
	// Greed key and still interacts.
	if (const UDLRoyalWindowSubsystem* RollRoyal = GetRoyalWindows())
	{
		const FKey GreedKey = UDLRoyalUISettings::Get()->RollGreedKey;
		const APlayerController* RollPC = Cast<APlayerController>(GetController());
		if (RollRoyal->IsLootRollAwaitingChoice() && GreedKey.IsValid() && RollPC && RollPC->IsInputKeyDown(GreedKey))
		{
			return;
		}
	}
	// Interact (G, settings pack default): a fallen hero's grave first, then the prototype "equip last pick-up".
	if (TryLootNearbyGrave())
	{
		return;
	}
	// Pack ground loot (kill drops, overflow from a full bag, dropped items).
	if (TryPickUpNearbyLoot())
	{
		return;
	}
	// Quest NPC / town board (talk, accept, hand in), an unattuned Waystone, or a quest prop (Interact, Break ...).
	if (AController* QuestController = GetController())
	{
		if (UDLDialogueComponent* Dialogue = QuestController->FindComponentByClass<UDLDialogueComponent>())
		{
			if (Dialogue->TryInteractNearestQuestTarget())
			{
				return;
			}
		}
	}
	// Breach portal / exit / chest in range (the component lives on the PlayerController; the server re-checks range).
	if (AController* InteractController = GetController())
	{
		if (UDLWorldEventsPlayerComponent* WorldEvents = InteractController->FindComponentByClass<UDLWorldEventsPlayerComponent>())
		{
			if (WorldEvents->TryInteractNearest())
			{
				return;
			}
		}
	}
	// Royal UI: a grave window (a grave with nothing left to loot-all, or the window view) or a vendor in range. Same
	// target as F, so the controller (Interact X / Square, no F) reaches vendors too. Controller presses only: the
	// keyboard has F for graves / vendors, and keyboard G keeps "equip last pick-up" near a vendor or an emptied grave.
	bool bEquipFromPad = false;
	{
		const APlayerController* EquipPC = Cast<APlayerController>(GetController());
		const ULocalPlayer* EquipLP = EquipPC ? EquipPC->GetLocalPlayer() : nullptr;
		if (const UDLKeybindSubsystem* EquipKeys = EquipLP ? EquipLP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
		{
			const FKey KeyboardInteractKey = EquipKeys->GetKeyForDevice(TEXT("Interact"), /*bGamepad*/ false);
			const bool bKeyboardKeyDown = KeyboardInteractKey.IsValid() && EquipPC->IsInputKeyDown(KeyboardInteractKey);
			bEquipFromPad = EquipKeys->IsUsingGamepad() && !bKeyboardKeyDown;
		}
	}
	if (bEquipFromPad && TryRoyalInteract())
	{
		return;
	}
	if (LastPickedId.IsValid())
	{
		Server_EquipItemById(LastPickedId);
	}
}

bool ADLHeroCharacter::TryPickUpNearbyLoot()
{
	APlayerState* PS = GetPlayerState();
	UDLInventoryComponent* Inv = PS ? UDLInventoryComponent::FindFor(PS) : nullptr;
	if (!Inv || !GetWorld())
	{
		return false;
	}
	TArray<ADLLootDropActor*> Candidates;
	if (GetPickupCandidates(Candidates) == 0)
	{
		return false;
	}
	ADLLootDropActor* Best = Candidates[0];
	// Remember the request so a quick second press (before the server hides this one) takes the next nearest.
	const float Now = GetWorld()->GetTimeSeconds();
	PickupRequested.RemoveAll([Now](const TPair<TWeakObjectPtr<ADLLootDropActor>, float>& P) { return !P.Key.IsValid() || Now - P.Value > 1.5f; });
	PickupRequested.Emplace(Best, Now);
	// The server re-checks range, alive, reservation and Need / Greed rolls (UDLInventoryComponent::Server_PickUp).
	Inv->Server_PickUp(Best);
	return true;
}

int32 ADLHeroCharacter::GetPickupCandidates(TArray<ADLLootDropActor*>& OutDrops) const
{
	OutDrops.Reset();
	APlayerState* PS = GetPlayerState();
	UWorld* World = GetWorld();
	if (!PS || !World)
	{
		return 0;
	}
	const float Now = World->GetTimeSeconds();
	const float RangeSq = FMath::Square(UDLInventorySettings::Get()->PickupRange);
	const FVector Here = GetActorLocation();
	TArray<TPair<ADLLootDropActor*, float>> InRange;
	for (TActorIterator<ADLLootDropActor> It(World); It; ++It)
	{
		ADLLootDropActor* Drop = *It;
		if (Drop->IsHidden() || Drop->IsRolling() || !Drop->CanBePickedUpBy(PS))
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Drop->GetActorLocation(), Here);
		if (DistSq > RangeSq)
		{
			continue;
		}
		// Asked for a moment ago: the server is taking it (or said no; after 1.5 s it shows again).
		const bool bRequested = PickupRequested.ContainsByPredicate([Drop, Now](const TPair<TWeakObjectPtr<ADLLootDropActor>, float>& P)
		{
			return P.Key.Get() == Drop && Now - P.Value <= 1.5f;
		});
		if (bRequested)
		{
			continue;
		}
		InRange.Emplace(Drop, DistSq);
	}
	InRange.Sort([](const TPair<ADLLootDropActor*, float>& A, const TPair<ADLLootDropActor*, float>& B) { return A.Value < B.Value; });
	for (const TPair<ADLLootDropActor*, float>& P : InRange)
	{
		OutDrops.Add(P.Key);
	}
	return OutDrops.Num();
}

FString ADLHeroCharacter::GetPickupKeyLabel() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	if (const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
	{
		if (Keys->HasMappableRows())
		{
			FText Label = Keys->GetPromptText(TEXT("Pickup"));
			if (Label.IsEmpty() && Keys->IsUsingGamepad())
			{
				// Controller with no Pickup.Pad key: Interact (X / Square by default) picks up the nearest drop as well.
				Label = Keys->GetPromptText(TEXT("Interact"));
			}
			if (!Label.IsEmpty())
			{
				return Label.ToString();
			}
		}
		else if (Keys->IsUsingGamepad())
		{
			return TEXT("X");	// built-in keys: the interact button (X / Square) picks up
		}
	}
	return TEXT("F");
}

void ADLHeroCharacter::Input_PickUp()
{
	if (IsDead() || IsDowned())
	{
		return;
	}
	// ONE context key F (R4 pass 2, agreed with the Royal UI): (a) a ground drop in range is picked up; else (b) the
	// Royal UI opens the nearest grave, else the nearest vendor. UDLRoyalUISettings::InteractKey is None, so the Royal
	// subsystem no longer polls F itself and one press does one thing.
	if (TryPickUpNearbyLoot())
	{
		return;
	}
	TryRoyalInteract();
}

UDLRoyalWindowSubsystem* ADLHeroCharacter::GetRoyalWindows() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	const ULocalPlayer* LP = (PC && PC->IsLocalController()) ? PC->GetLocalPlayer() : nullptr;
	UDLRoyalWindowSubsystem* Royal = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	return (Royal && Royal->IsRoyalUIActive()) ? Royal : nullptr;
}

bool ADLHeroCharacter::TryRoyalInteract()
{
	UDLRoyalWindowSubsystem* Royal = GetRoyalWindows();
	// The town mirror, when it is closer than the grave or vendor the Royal UI would open.
	if (IsLocallyControlled())
	{
		if (const ADLMirrorActor* Mirror = ADLMirrorActor::FindNear(this, ADLMirrorActor::UseRange))
		{
			float OtherDist = TNumericLimits<float>::Max();
			ADLGraveActor* Grave = nullptr;
			UDLVendorComponent* Vendor = nullptr;
			if (Royal && Royal->FindInteractTarget(Grave, Vendor))
			{
				const AActor* Other = Grave ? static_cast<const AActor*>(Grave) : (Vendor ? Vendor->GetOwner() : nullptr);
				OtherDist = Other ? FVector::Dist(GetActorLocation(), Other->GetActorLocation()) : OtherDist;
			}
			const float MirrorDist = FVector::Dist(GetActorLocation(), Mirror->GetActorLocation() + FVector(0.f, 0.f, 90.f));
			ADLPlayerController* MirrorPC = Cast<ADLPlayerController>(GetController());
			if (MirrorPC && MirrorDist <= OtherDist)
			{
				MirrorPC->OpenMirror();
				return true;
			}
		}
	}
	return Royal && Royal->TryInteract();
}

bool ADLHeroCharacter::TryLootNearbyGrave()
{
	UDLDeathComponent* Death = UDLDeathComponent::FindFor(this);
	if (!Death || !GetWorld())
	{
		return false;
	}
	const float Range = UDLCoreSystemsSettings::Get()->GraveLootRange;
	ADLGraveActor* Best = nullptr;
	float BestDistSq = FMath::Square(Range);
	for (TActorIterator<ADLGraveActor> It(GetWorld()); It; ++It)
	{
		ADLGraveActor* Grave = *It;
		const float DistSq = FVector::DistSquared(Grave->GetActorLocation(), GetActorLocation());
		if (DistSq <= BestDistSq && (Grave->GetItemCount() > 0 || Grave->GetGold() > 0) && Grave->CanBeLootedBy(this))
		{
			BestDistSq = DistSq;
			Best = Grave;
		}
	}
	if (!Best)
	{
		return false;
	}
	// The server re-checks range and the first-looter claim (ADLGraveActor::TryLoot).
	Death->RequestLootGrave(Best);
	return true;
}

void ADLHeroCharacter::Input_Menu()
{
	bLightHeld = false;
	bLightBuffered = false;
	// A Royal UI window is open (bag, vendor, grave, trade): Escape closes it instead of opening the pause menu. When the
	// Royal CloseKey is this same key, UDLRoyalWindowSubsystem::Tick closes the top window this frame; otherwise
	// (Menu on F10, or CloseKey None) close it here, so one press never closes a window AND opens the menu.
	if (UDLRoyalWindowSubsystem* MenuRoyal = GetRoyalWindows())
	{
		if (MenuRoyal->HasOpenWindow())
		{
			const FKey RoyalCloseKey = UDLRoyalUISettings::Get()->CloseKey;
			const APlayerController* MenuPC = Cast<APlayerController>(GetController());
			if (!(RoyalCloseKey.IsValid() && MenuPC && MenuPC->IsInputKeyDown(RoyalCloseKey)))
			{
				MenuRoyal->CloseTop();
			}
			return;
		}
	}
	if (ADLPlayerController* PC = Cast<ADLPlayerController>(GetController()))
	{
		PC->TogglePauseMenu();
	}
}

void ADLHeroCharacter::Input_ToggleHelp()
{
	// hud_menus_help: F1 opens the pause menu's HELP page (the old canvas help panel and the "F1 controls" hint are gone).
	bShowHelp = false;
	if (ADLPlayerController* PC = Cast<ADLPlayerController>(GetController()))
	{
		PC->OpenPauseMenuPage(5);   // EDLMenuPage::Help
	}
}

// ===================== Auto test =====================

void ADLHeroCharacter::AutoTestAct()
{
	if (!HasAuthority() || IsDead() || !AbilitySystem)
	{
		return;
	}

	ADLEnemyCharacter* Nearest = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
	{
		// Leave the boss for last so the test also covers normal and elite kills.
		static const bool bBossFirst = FParse::Param(FCommandLine::Get(), TEXT("DLBossFirst"));
		const bool bIsBoss = It->GetRank() == EDLEnemyRank::Boss;
		const float Penalty = (bIsBoss != bBossFirst) ? FMath::Square(100000.f) : 0.f;
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) + Penalty;
		if (!It->IsDead() && DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = *It;
		}
	}
	if (!Nearest)
	{
		return;
	}

	CurrentTarget = Nearest;
	PushHUDTarget();
	const float Standoff = Nearest->GetCapsuleComponent()->GetScaledCapsuleRadius() + 140.f;
	if (FVector::Dist2D(Nearest->GetActorLocation(), GetActorLocation()) > Standoff + 90.f)
	{
		const FVector Offset = (GetActorLocation() - Nearest->GetActorLocation()).GetSafeNormal2D() * Standoff;
		TeleportTo(Nearest->GetActorLocation() + (Offset.IsNearlyZero() ? FVector(Standoff, 0.f, 0.f) : Offset) + FVector(0.f, 0.f, 30.f), GetActorRotation(), false, true);
	}

	// Look at the fight (matters for the screenshot runs).
	if (AController* C = GetController())
	{
		FRotator Look = (Nearest->GetActorLocation() - GetActorLocation()).Rotation();
		Look.Pitch = -12.f;
		Look.Yaw += 25.f;
		C->SetControlRotation(Look);
	}

	// Press everything: skills first, then the basic attack.
	for (int32 Slot = NumSkillSlots - 1; Slot >= 0; --Slot)
	{
		// For a remote player the server only forwards the request, so check readiness here.
		const FDLSkillDef* Def = GetSkillDefForSlot(Slot);
		if (!Def || IsSlotOnCooldown(Slot) || GetMana() < Def->ManaCost)
		{
			continue;
		}
		if (FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromInputID(PrototypeSkillInputBase + Slot))
		{
			if (AbilitySystem->TryActivateAbility(Spec->Handle))
			{
				return;
			}
		}
	}
	if (FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromInputID(InputLightAttack))
	{
		AbilitySystem->TryActivateAbility(Spec->Handle);
	}
}

// ===================== Movement test =====================

void ADLHeroCharacter::TickMoveTest(float DeltaSeconds)
{
	UDLCharacterMovementComponent* Move = GetDLMovement();
	if (!Move || !HasAuthority())
	{
		return;
	}
	const float G = ADLTestArena::GroundZ;
	MT_Time += DeltaSeconds;

	auto Begin = [this, Move](int32 Phase, const FVector& Location)
	{
		UnCrouch();
		StopJumping();
		Move->bWantsToSprint = false;
		Move->bWantsToClimb = false;
		Move->SetMovementMode(MOVE_Falling);
		Move->Velocity = FVector::ZeroVector;
		TeleportTo(Location, FRotator::ZeroRotator, false, true);
		MT_Phase = Phase;
		MT_Time = 0.f;
		MT_MaxSpeed = 0.f;
		MT_MaxZ = Location.Z;
		MT_SawSlide = MT_SawClimb = MT_SawMantle = MT_Pressed = false;
		MT_Start = Location;
	};

	MT_MaxSpeed = FMath::Max(MT_MaxSpeed, (float)GetVelocity().Size2D());
	MT_MaxZ = FMath::Max(MT_MaxZ, (float)GetActorLocation().Z);
	MT_SawSlide |= Move->IsSliding();
	MT_SawClimb |= Move->IsClimbing();
	MT_SawMantle |= Move->IsMantling();

	switch (MT_Phase)
	{
	case 0: // settle
		if (MT_Time > 4.f)
		{
			Begin(1, FVector(-6300.f, 0.f, G + 550.f + 120.f));
		}
		break;

	case 1: // slide down the ramp
		Move->bWantsToSprint = true;
		AddMovementInput(FVector::ForwardVector, 1.f);
		if (MT_Time > 0.9f && !MT_Pressed)
		{
			MT_Pressed = true;
			UE_LOG(LogDeathless, Log, TEXT("MOVETEST slide: sprint speed before crouch %.0f"), GetVelocity().Size2D());
			Crouch();
		}
		if (MT_Time > 5.f)
		{
			UE_LOG(LogDeathless, Log, TEXT("MOVETEST slide: slid=%d  top speed=%.0f  distance=%.0f cm"), MT_SawSlide, MT_MaxSpeed, FVector::Dist2D(GetActorLocation(), MT_Start));
			Begin(2, FVector(0.f, 3300.f, G + 120.f));
		}
		break;

	case 2: // climb a building and pull up onto the roof
		AddMovementInput(FVector::RightVector, 1.f);
		if (MT_Time > 1.5f && !MT_Pressed)
		{
			MT_Pressed = true;
			Jump();
			Move->bWantsToClimb = true;
		}
		if (MT_Time > 14.f || (MT_Time > 3.f && MT_SawMantle && Move->IsMovingOnGround() && !Move->IsMantling()))
		{
			UE_LOG(LogDeathless, Log, TEXT("MOVETEST climb: climbed=%d  pulled up=%d  height gained=%.0f cm  time=%.1f s  on roof=%d"),
				MT_SawClimb, MT_SawMantle, GetActorLocation().Z - MT_Start.Z, MT_Time, Move->IsMovingOnGround() && GetActorLocation().Z > G + 350.f);
			Begin(3, FVector(-2100.f, -3200.f, G + 120.f));
		}
		break;

	case 3: // sprint-vault the low walls
		Move->bWantsToSprint = true;
		AddMovementInput(FVector::ForwardVector, 1.f);
		if (!MT_Pressed && GetActorLocation().X > -1640.f)
		{
			MT_Pressed = true;
			Jump();
			Move->bWantsToClimb = true;
		}
		if (MT_Time > 2.5f)
		{
			UE_LOG(LogDeathless, Log, TEXT("MOVETEST vault: vaulted=%d  crossed first wall=%d  x=%.0f"), MT_SawMantle, GetActorLocation().X > -1460.f, GetActorLocation().X);
			Begin(4, FVector(0.f, -1200.f, G + 120.f));
		}
		break;

	case 4: // dodge
		if (MT_Time > 1.f && !MT_Pressed)
		{
			MT_Pressed = true;
			MT_Start = GetActorLocation();
			AddMovementInput(FVector::ForwardVector, 1.f);
			Move->RequestDodge();
		}
		if (MT_Time > 2.f)
		{
			UE_LOG(LogDeathless, Log, TEXT("MOVETEST dodge: distance=%.0f cm  top speed=%.0f  charges left=%d of %d"),
				FVector::Dist2D(GetActorLocation(), MT_Start), MT_MaxSpeed, Move->GetDodgeCharges(), Move->GetMaxDodgeCharges());
			MT_Phase = 5;
			FPlatformMisc::RequestExit(false);
		}
		break;

	default:
		break;
	}
}

void ADLHeroCharacter::AutoTestTargetNearest()
{
	ADLEnemyCharacter* Nearest = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), GetActorLocation());
		if (!It->IsDead() && DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = *It;
		}
	}
	CurrentTarget = Nearest;
	PushHUDTarget();
}

void ADLHeroCharacter::DebugShowWeapon(EDLWeaponType Type)
{
	if (!HasAuthority())
	{
		return;
	}
	FRandomStream Stream(FMath::Rand());
	Equipped.Init(FDLItem(), (int32)EDLEquipSlot::Count);
	TArray<FDLItem> Removed;
	EquipItem(DLLoot::RollItem(Stream, 1, EDLRarity::Common, EDLItemSlot::None, Type), Removed);

	bShowHelp = false;
	CameraBoom->TargetArmLength = 330.f;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 20.f);
	if (AController* C = GetController())
	{
		// Camera in front of the hero, slightly to its right-hand side.
		C->SetControlRotation(FRotator(-8.f, GetActorRotation().Yaw + 205.f, 0.f));
	}
}

void ADLHeroCharacter::DebugEquipWeapons(EDLWeaponType Main, EDLWeaponType Off)
{
	if (!HasAuthority())
	{
		return;
	}
	FRandomStream Stream(FMath::Rand());
	Equipped.Init(FDLItem(), (int32)EDLEquipSlot::Count);
	TArray<FDLItem> Removed;
	EquipItem(DLLoot::RollItem(Stream, 1, EDLRarity::Common, EDLItemSlot::None, Main), Removed);
	if (Off != EDLWeaponType::None)
	{
		EquipItem(DLLoot::RollItem(Stream, 1, EDLRarity::Common, EDLItemSlot::None, Off), Removed);
	}
}

void ADLHeroCharacter::DebugEquipArmor(int32 Seed, EDLRarity Rarity, bool bClear)
{
	// Visual only: feeds the worn-gear component directly (the pack inventory is not used in the arena).
	UDLGearVisualComponent* Gear = FindComponentByClass<UDLGearVisualComponent>();
	if (!Gear)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLTEST Armor: hero has no gear visual component"));
		return;
	}
	TArray<FDLGearPieceDesc> Pieces;
	if (!bClear)
	{
		// Seed picks the armour class (0 Cloth, 1 Leather, 2 Mail, 3 Plate) and the look.
		const EDLArmorClass Class = (EDLArmorClass)(FMath::Abs(Seed) % 4);
		for (int32 i = 0; i < (int32)EDLGearSlot::Underwear; ++i)
		{
			FDLGearPieceDesc P;
			P.Slot = (EDLGearSlot)i;
			P.ArmorClass = Class;
			P.Rarity = (EDLGearRarity)(uint8)Rarity;
			P.LookSeed = Seed * 31 + i;
			Pieces.Add(P);
		}
	}
	Gear->SetPieces(Pieces);
	UE_LOG(LogTemp, Log, TEXT("DLTEST Armor seed=%d pieces=%d"), Seed, Pieces.Num());
}

void ADLHeroCharacter::FitHeldToFist(UStaticMeshComponent* Comp, int32 Hand)
{
	USkeletalMeshComponent* Body = GetMesh();
	if (!Comp || !Body || !Comp->GetStaticMesh() || !Comp->IsVisible())
	{
		return;
	}
	const FName HandBone = Hand == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
	if (Comp->GetAttachSocketName() != HandBone)
	{
		FistFitMesh[Hand].Reset();   // stowed on the hip or back: no fist to fit
		return;
	}
	// A new model or a new placement: remember where ApplyHeld put it.
	if (FistFitMesh[Hand].Get() != Comp->GetStaticMesh() || FistFitSocket[Hand] != Comp->GetAttachSocketName())
	{
		FistFitMesh[Hand] = Comp->GetStaticMesh();
		FistFitSocket[Hand] = Comp->GetAttachSocketName();
		FistFitBase[Hand] = Comp->GetRelativeLocation();
	}
	const TCHAR* S = Hand == 1 ? TEXT("r") : TEXT("l");
	auto P = [Body, S](const TCHAR* F) { return Body->GetSocketLocation(FName(*FString::Printf(TEXT("%s_%s"), F, S))); };
	// A closed fist: base knuckle and fingertip sit on opposite sides of the grip, so their middle is the hollow.
	const FVector Hollow = (P(TEXT("index_01")) + P(TEXT("index_03")) + P(TEXT("middle_01")) + P(TEXT("middle_03"))
		+ P(TEXT("ring_01")) + P(TEXT("ring_03"))) / 6.f;
	const FTransform HandT = Body->GetSocketTransform(HandBone);
	// The grip line: the weapon's long axis through its current grip point (where the base placement put it).
	const FBox Box = Comp->GetStaticMesh()->GetBoundingBox();
	const FVector Ext = Box.GetExtent();
	const int32 Axis = Ext.X >= Ext.Y && Ext.X >= Ext.Z ? 0 : (Ext.Y >= Ext.Z ? 1 : 2);
	FVector LocalAxis = FVector::ZeroVector; LocalAxis[Axis] = 1.f;
	const FTransform BaseWorld = FTransform(Comp->GetRelativeRotation(), FistFitBase[Hand], Comp->GetRelativeScale3D()) * HandT;
	const FVector Dir = BaseWorld.TransformVectorNoScale(LocalAxis).GetSafeNormal();
	const FVector Origin = BaseWorld.GetLocation();
	// Closest point of the grip line to the hollow; move only across the line, never along it.
	const FVector OnLine = Origin + Dir * FVector::DotProduct(Hollow - Origin, Dir);
	FVector Delta = Hollow - OnLine;
	if (Delta.Size() > 12.f) { Delta = Delta.GetSafeNormal() * 12.f; }   // a bad pose must not throw the weapon away
	const FVector LocalDelta = HandT.InverseTransformVector(Delta);
	Comp->SetRelativeLocation(FistFitBase[Hand] + LocalDelta);
}

void ADLHeroCharacter::DebugPress(bool bHeavy, bool bDown)
{
	if (bHeavy) { bDown ? Input_HeavyPressed() : Input_HeavyReleased(); }
	else { bDown ? Input_LightPressed() : Input_LightReleased(); }
}

void ADLHeroCharacter::Server_SetBlocking_Implementation(bool bNew)
{
	SetBlocking(bNew && !IsDead() && HasShieldOffHand());
}

EDLWeaponType ADLHeroCharacter::GetSlotWeaponType(EDLEquipSlot Slot) const
{
	const FDLItem* Item = GetEquippedInSlot(Slot);
	return Item ? Item->WeaponType : EDLWeaponType::None;
}

bool ADLHeroCharacter::HasBowMainHand() const
{
	const EDLWeaponType Main = GetSlotWeaponType(EDLEquipSlot::MainHand);
	return Main == EDLWeaponType::Longbow || Main == EDLWeaponType::Shortbow || Main == EDLWeaponType::Crossbow;
}

void ADLHeroCharacter::DebugGalleryView(const FVector& Location)
{
	bShowHelp = false;
	TeleportTo(Location, FRotator::ZeroRotator, false, true);
	CameraBoom->TargetArmLength = 650.f;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 230.f);
	if (AController* C = GetController())
	{
		C->SetControlRotation(FRotator(-9.f, 0.f, 0.f));
	}
}
