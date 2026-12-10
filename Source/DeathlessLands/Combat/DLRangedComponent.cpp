#include "Combat/DLRangedComponent.h"
#include "Combat/DLArrowProjectile.h"
#include "Combat/DLRangedSettings.h"
#include "GAS/DLRangedAbilities.h"
#include "Characters/DLHeroCharacter.h"
#include "Animation/DLHeroAnimInstance.h"
#include "Animation/DLHeroAnimSettings.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/SpringArmComponent.h"

const FName UDLRangedComponent::ActionDraw(TEXT("BowDraw"));
const FName UDLRangedComponent::ActionAim(TEXT("BowAim"));
const FName UDLRangedComponent::ActionLoose(TEXT("BowLoose"));
const FName UDLRangedComponent::ActionCancel(TEXT("BowCancel"));

UDLRangedComponent::UDLRangedComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

UDLRangedComponent* UDLRangedComponent::Get(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UDLRangedComponent>() : nullptr;
}

ADLHeroCharacter* UDLRangedComponent::GetHero() const
{
	return Cast<ADLHeroCharacter>(GetOwner());
}

void UDLRangedComponent::BeginPlay()
{
	Super::BeginPlay();
	// Everything ticked here is cosmetic or local input.
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
	}
}

// ===================== Hooks from the hero =====================

void UDLRangedComponent::SetAttackHeld(bool bHeavy, bool bDown)
{
	(bHeavy ? bHeavyDown : bLightDown) = bDown;
	if (!bDown)
	{
		SendRelease(bHeavy);
	}
}

void UDLRangedComponent::SendRelease(bool bHeavy)
{
	ADLHeroCharacter* Hero = GetHero();
	UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
	if (!ASC || !Hero->IsLocallyControlled() || !GetWorld())
	{
		return;
	}
	LastReleaseSent = GetWorld()->GetTimeSeconds();
	// Does nothing unless the shot ability is active. The ability replicates its input, so the server gets it too.
	ASC->AbilityLocalInputReleased(bHeavy ? InputArrowPowerShot : InputArrowShot);
}

EDLWeaponType UDLRangedComponent::GetArrowWeapon() const
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!Hero)
	{
		return EDLWeaponType::None;
	}
	const EDLWeaponType Type = Hero->GetAttackHand().Type;
	return DLRanged::IsArrowWeapon(Type) ? Type : EDLWeaponType::None;
}

EDLArrowWeaponKind UDLRangedComponent::GetHeldKind() const
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!Hero)
	{
		return EDLArrowWeaponKind::None;
	}
	for (const EDLEquipSlot Slot : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
	{
		const FDLItem* Item = Hero->GetEquippedInSlot(Slot);
		const EDLArrowWeaponKind Kind = (Item && Item->IsWeapon()) ? DLRanged::KindOf(Item->WeaponType) : EDLArrowWeaponKind::None;
		if (Kind != EDLArrowWeaponKind::None)
		{
			return Kind;
		}
	}
	return EDLArrowWeaponKind::None;
}

int32 UDLRangedComponent::RemapAttackInput(int32 InputId) const
{
	const bool bLight = InputId == ADLHeroCharacter::InputLightAttack;
	const bool bHeavy = InputId == ADLHeroCharacter::InputHeavyAttack;
	if ((!bLight && !bHeavy) || GetArrowWeapon() == EDLWeaponType::None)
	{
		return InputId;
	}
	return bLight ? InputArrowShot : InputArrowPowerShot;
}

void UDLRangedComponent::GrantAbilities(UAbilitySystemComponent* ASC)
{
	AActor* Owner = GetOwner();
	if (!ASC || !Owner || !Owner->HasAuthority())
	{
		return;
	}
	if (!ASC->FindAbilitySpecFromClass(UDLGA_ArrowLightShot::StaticClass()))
	{
		ASC->GiveAbility(FGameplayAbilitySpec(UDLGA_ArrowLightShot::StaticClass(), 1, InputArrowShot, Owner));
	}
	if (!ASC->FindAbilitySpecFromClass(UDLGA_ArrowPowerShot::StaticClass()))
	{
		ASC->GiveAbility(FGameplayAbilitySpec(UDLGA_ArrowPowerShot::StaticClass(), 1, InputArrowPowerShot, Owner));
	}
}

void UDLRangedComponent::GetGripHands(uint8& OutLeft, uint8& OutRight) const
{
	OutLeft = 0;
	OutRight = 0;
	const ADLHeroCharacter* Hero = GetHero();
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	if (!Hero || !Hero->bWeaponsDrawn || !Set->bGripFingers)
	{
		return;
	}
	const EDLArrowWeaponKind Kind = GetHeldKind();
	if (Kind == EDLArrowWeaponKind::Bow)
	{
		// The bow hand makes a fist on the grip; the other hand hooks the string.
		OutLeft = Set->bBowInLeftHand ? 1 : 2;
		OutRight = Set->bBowInLeftHand ? 2 : 1;
	}
	else if (Kind == EDLArrowWeaponKind::Crossbow)
	{
		OutLeft = 1;   // fore-end
		OutRight = 1;  // trigger grip
	}
	else if (UDLHeroAnimSettings::Get()->bMeleeFist)
	{
		// hip_fit_spawn: a drawn melee weapon is held in a closed fist (style 3 = fist without the bow/crossbow wrist turn).
		auto Holds = [Hero](EDLEquipSlot Slot)
		{
			const FDLItem* Item = Hero->GetEquippedInSlot(Slot);
			return Item && Item->IsWeapon();
		};
		OutRight = Holds(EDLEquipSlot::MainHand) ? 3 : 0;
		OutLeft = Holds(EDLEquipSlot::OffHand) ? 3 : 0;
	}
}

bool UDLRangedComponent::MainWeaponInLeftHand() const
{
	const ADLHeroCharacter* Hero = GetHero();
	const FDLItem* Main = Hero ? Hero->GetEquippedInSlot(EDLEquipSlot::MainHand) : nullptr;
	return Main && Main->IsWeapon() && UDLRangedSettings::Get()->bBowInLeftHand
		&& DLRanged::KindOf(Main->WeaponType) == EDLArrowWeaponKind::Bow;
}

void UDLRangedComponent::OnWeaponVisualsUpdated()
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!Hero || !Hero->bWeaponsDrawn)
	{
		return;   // stowed on the back or hip: the hero's own placement stands
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	auto Adjust = [Set](UStaticMeshComponent* Comp, const FDLItem* Item)
	{
		if (!Comp || !Item || !Item->IsWeapon() || !Comp->IsVisible())
		{
			return;
		}
		const EDLArrowWeaponKind Kind = DLRanged::KindOf(Item->WeaponType);
		if (Kind == EDLArrowWeaponKind::None)
		{
			return;
		}
		const FRotator Turn = Kind == EDLArrowWeaponKind::Bow ? Set->BowHeldRotation : Set->CrossbowHeldRotation;
		const FVector Shift = Kind == EDLArrowWeaponKind::Bow ? Set->BowHeldOffset : Set->CrossbowHeldOffset;
		if (!Turn.IsNearlyZero())
		{
			Comp->AddLocalRotation(Turn);
		}
		if (!Shift.IsNearlyZero())
		{
			Comp->AddRelativeLocation(Shift);
		}
		// Fix pack "hand_pose": the anim turns the holding hand at the wrist (Bow/CrossbowWristRotation, bone space).
		// The model rides on that bone, so turn it back by the same amount: it keeps the held angle and its place in
		// the fingers, and the hand turns around it.
		if (Set->bGripFingers)
		{
			const bool bBow = Kind == EDLArrowWeaponKind::Bow;
			const FName WristBone = bBow ? FName(Set->bBowInLeftHand ? TEXT("hand_l") : TEXT("hand_r")) : FName(TEXT("hand_r"));
			const FRotator Wrist = bBow ? Set->BowWristRotation : Set->CrossbowWristRotation;
			if (!Wrist.IsNearlyZero() && Comp->GetAttachSocketName() == WristBone)
			{
				Comp->SetRelativeRotation(Wrist.Quaternion().Inverse() * Comp->GetRelativeRotation().Quaternion());
			}
		}
	};
	Adjust(Hero->MainHandMesh, Hero->GetEquippedInSlot(EDLEquipSlot::MainHand));
	Adjust(Hero->OffHandMesh, Hero->GetEquippedInSlot(EDLEquipSlot::OffHand));
}

float UDLRangedComponent::GetMoveInputScale() const
{
	if (!bDrawing)
	{
		return 1.f;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	return FMath::Clamp(bDrawHeavy ? Set->PowerShotMoveScale : Set->DrawMoveScale, 0.f, 1.f);
}

// ===================== Draw visuals =====================

UAnimSequenceBase* UDLRangedComponent::LoadCrossbowClip(ECrossbowClip Which) const
{
	// Fix pack "crossbow_aim": hand crossbows have their own clips where set, else the crossbow ones.
	const ADLHeroCharacter* Hero = GetHero();
	bool bHand = false;
	for (const EDLEquipSlot Slot : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
	{
		const FDLItem* Item = Hero ? Hero->GetEquippedInSlot(Slot) : nullptr;
		if (Item && Item->IsWeapon() && DLRanged::KindOf(Item->WeaponType) == EDLArrowWeaponKind::Crossbow)
		{
			bHand = Item->WeaponType == EDLWeaponType::HandCrossbow;
			break;
		}
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	const FSoftObjectPath& Own = Which == ECrossbowClip::Aim ? Set->CrossbowAimClip : Which == ECrossbowClip::Fire ? Set->CrossbowFireClip : Set->CrossbowPowerFireClip;
	const FSoftObjectPath& HandOwn = Which == ECrossbowClip::Aim ? Set->HandCrossbowAimClip : Which == ECrossbowClip::Fire ? Set->HandCrossbowFireClip : Set->HandCrossbowPowerFireClip;
	UAnimSequenceBase* Clip = (bHand && !HandOwn.IsNull()) ? UDLHeroAnimSettings::LoadClip(HandOwn) : nullptr;
	return Clip ? Clip : UDLHeroAnimSettings::LoadClip(Own);
}

void UDLRangedComponent::PlayUpper(UAnimSequenceBase* Clip, float Rate, bool bHoldLastFrame)
{
	ADLHeroCharacter* Hero = GetHero();
	USkeletalMeshComponent* Body = Hero ? Hero->GetMesh() : nullptr;
	UDLHeroAnimInstance* Anim = Body ? Cast<UDLHeroAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (Anim && Clip)
	{
		Anim->PlayUpperBodyOneShot(Clip, FMath::Clamp(Rate, 0.2f, 4.f), bHoldLastFrame);
	}
}

void UDLRangedComponent::EndDraw(bool bStopClip)
{
	bDrawing = false;
	if (NockedArrow)
	{
		NockedArrow->SetVisibility(false);
	}
	if (bStopClip)
	{
		ADLHeroCharacter* Hero = GetHero();
		USkeletalMeshComponent* Body = Hero ? Hero->GetMesh() : nullptr;
		if (UDLHeroAnimInstance* Anim = Body ? Cast<UDLHeroAnimInstance>(Body->GetAnimInstance()) : nullptr)
		{
			Anim->StopUpperBodyOneShot();
		}
	}
}

bool UDLRangedComponent::PlayRangedAction(FName ActionId, float Duration)
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || !GetWorld())
	{
		return false;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	const float Now = GetWorld()->GetTimeSeconds();

	if (ActionId == ActionDraw || ActionId == ActionAim)
	{
		bDrawing = true;
		bDrawHeavy = ActionId == ActionAim;
		DrawStartTime = Now;
		DrawFullSeconds = FMath::Max(0.05f, Duration);
		const EDLArrowWeaponKind Kind = GetHeldKind();
		if (Kind == EDLArrowWeaponKind::Crossbow)
		{
			// Fix pack "crossbow_aim": a crossbow is raised to the shoulder and held there until the shot.
			if (UAnimSequenceBase* Aim = LoadCrossbowClip(ECrossbowClip::Aim))
			{
				const float Raise = FMath::Clamp(Set->CrossbowRaiseSeconds, 0.05f, DrawFullSeconds);
				PlayUpper(Aim, Aim->GetPlayLength() / Raise, true);
			}
			return true;
		}
		UAnimSequenceBase* Clip = Kind == EDLArrowWeaponKind::Bow ? UDLHeroAnimSettings::LoadClip(Set->DrawClip) : nullptr;
		if (Clip)
		{
			// Fitted so the string is back when the draw is full, then held on the last frame until the release.
			PlayUpper(Clip, Clip->GetPlayLength() / DrawFullSeconds, true);
		}
		return true;
	}
	if (ActionId == ActionLoose)
	{
		const bool bWasHeavy = bDrawing && bDrawHeavy;   // crossbow_aim: a crossbow left click has no draw before it
		EndDraw(false);
		const EDLArrowWeaponKind Kind = GetHeldKind();
		UAnimSequenceBase* Clip = Kind == EDLArrowWeaponKind::Bow ? UDLHeroAnimSettings::LoadClip(Set->LooseClip)
			: Kind == EDLArrowWeaponKind::Crossbow ? LoadCrossbowClip(bWasHeavy ? ECrossbowClip::PowerFire : ECrossbowClip::Fire) : nullptr;
		if (Clip)
		{
			PlayUpper(Clip, 1.f, false);
		}
		else
		{
			// A crossbow, or the bow clips are not built yet: the weapon family's normal attack clip.
			Hero->PlayActionLocal(bWasHeavy ? FName(TEXT("HeavyAttack")) : FName(TEXT("LightAttack")), FMath::Max(0.3f, Duration));
		}
		return true;
	}
	if (ActionId == ActionCancel)
	{
		EndDraw(true);
		return true;
	}
	return false;
}

float UDLRangedComponent::GetChargeFraction() const
{
	if (!bDrawing || !GetWorld())
	{
		return 0.f;
	}
	return FMath::Clamp((GetWorld()->GetTimeSeconds() - DrawStartTime) / FMath::Max(0.05f, DrawFullSeconds), 0.f, 1.f);
}

void UDLRangedComponent::UpdateNockedArrow()
{
	ADLHeroCharacter* Hero = GetHero();
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	USkeletalMeshComponent* Body = Hero ? Hero->GetMesh() : nullptr;
	const FDLItem* Main = Hero ? Hero->GetEquippedInSlot(EDLEquipSlot::MainHand) : nullptr;
	const FDLArrowWeaponTuning* Tuning = Main ? Set->FindWeapon(Main->WeaponType) : nullptr;
	const bool bShow = bDrawing && Body && Set->bShowNockedArrow && Tuning && Tuning->Kind == EDLArrowWeaponKind::Bow
		&& GetWorld()->GetTimeSeconds() - DrawStartTime > 0.08f;
	if (!bShow)
	{
		if (NockedArrow && NockedArrow->IsVisible())
		{
			NockedArrow->SetVisibility(false);
		}
		return;
	}
	if (!NockRoot)
	{
		NockRoot = NewObject<USceneComponent>(Hero, TEXT("DLNockRoot"));
		NockRoot->SetupAttachment(Body);
		NockRoot->RegisterComponent();
		NockedArrow = NewObject<UStaticMeshComponent>(Hero, TEXT("DLNockedArrow"));
		NockedArrow->SetupAttachment(NockRoot);
		NockedArrow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		NockedArrow->SetCastShadow(false);
		NockedArrow->RegisterComponent();
	}
	ADLArrowProjectile::SetupArrowMesh(NockedArrow, Tuning->ArrowScale);

	// From the string hand towards the bow hand.
	const FVector StringHand = Body->GetSocketLocation(TEXT("hand_r"));
	const FVector BowHand = Body->GetSocketLocation(TEXT("hand_l"));
	const FVector Dir = (BowHand - StringHand).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		NockedArrow->SetVisibility(false);
		return;
	}
	const float Length = FMath::Max(10.f, Set->ArrowLength * Tuning->ArrowScale);
	NockRoot->SetWorldLocationAndRotation(StringHand + Dir * Length * 0.5f, Dir.Rotation());
	NockedArrow->SetVisibility(true);
}

void UDLRangedComponent::UpdateZoom(float DeltaTime)
{
	ADLHeroCharacter* Hero = GetHero();
	UCameraComponent* Camera = Hero ? Hero->FollowCamera.Get() : nullptr;
	if (!Camera)
	{
		return;
	}
	const float Want = IsPowerShot() ? 1.f : 0.f;
	if (ZoomAlpha <= 0.f && Want <= 0.f)
	{
		return;
	}
	if (ZoomAlpha <= 0.f)
	{
		BaseFOV = Camera->FieldOfView;   // whatever the player's settings chose
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	ZoomAlpha = FMath::FInterpTo(ZoomAlpha, Want, DeltaTime, FMath::Max(1.f, Set->ZoomInterpSpeed));
	if (Want <= 0.f && ZoomAlpha < 0.01f)
	{
		ZoomAlpha = 0.f;
	}
	Camera->SetFieldOfView(BaseFOV * FMath::Lerp(1.f, FMath::Clamp(Set->PowerShotFOVScale, 0.4f, 1.f), ZoomAlpha));
}

void UDLRangedComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ADLHeroCharacter* Hero = GetHero();
	UWorld* World = GetWorld();
	if (!Hero || !World)
	{
		return;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	const float Now = World->GetTimeSeconds();

	// A draw whose end never arrived (shot refused by the server, hero died) stops by itself.
	if (bDrawing && (Hero->IsDead() || Now - DrawStartTime > Set->MaxHoldSeconds + DrawFullSeconds + 2.f))
	{
		EndDraw(true);
	}
	if (bDrawing)
	{
		Hero->LastCombatVisualTime = Now;   // the bow stays out
	}
	UpdateNockedArrow();

	if (Hero->IsLocallyControlled())
	{
		if (bDrawing)
		{
			Hero->FaceDirection(GetFacingDirection(bDrawHeavy));
			// The button came up before the draw started (a buffered or very short click): let go now.
			if (!IsAttackHeld(bDrawHeavy) && Now - LastReleaseSent > 0.15f)
			{
				SendRelease(bDrawHeavy);
			}
		}
		UpdateZoom(DeltaTime);
	}
}

// ===================== Aim =====================

FVector UDLRangedComponent::GetFacingDirection(bool bCameraAim) const
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!Hero)
	{
		return FVector::ForwardVector;
	}
	if (!bCameraAim && UDLRangedSettings::Get()->bLightShotsAimAtTarget)
	{
		if (const ADLCharacterBase* Target = Hero->GetAimTarget())
		{
			const FVector ToTarget = (Target->GetActorLocation() - Hero->GetActorLocation()).GetSafeNormal2D();
			if (!ToTarget.IsNearlyZero())
			{
				return ToTarget;
			}
		}
	}
	return FRotator(0.f, Hero->GetControlRotation().Yaw, 0.f).Vector();
}

FVector UDLRangedComponent::GetCameraAimPoint(float MaxRange) const
{
	const ADLHeroCharacter* Hero = GetHero();
	const UWorld* World = GetWorld();
	if (!Hero || !World)
	{
		return FVector::ZeroVector;
	}
	// The camera's line of sight, rebuilt without the camera itself (a dedicated server has no view): the boom's
	// pivot plus its socket offset, along the control rotation. The arm length slides along that line, so zooming
	// in or out does not change it.
	const FRotator View = Hero->GetControlRotation();
	const FVector Dir = View.Vector();
	const USpringArmComponent* Boom = Hero->CameraBoom.Get();
	const FVector Origin = Boom ? Boom->GetComponentLocation() + View.RotateVector(Boom->SocketOffset) : Hero->GetActorLocation();

	// Start level with the hero, so nothing between the camera and the hero is picked.
	const float Along = FMath::Max(0.f, FVector::DotProduct(Hero->GetActorLocation() - Origin, Dir)) + 60.f;
	const FVector Start = Origin + Dir * Along;
	const FVector End = Start + Dir * FMath::Max(100.f, MaxRange);

	// Same channel the arrow's own collision moves on. Friends and dead bodies do not stop the line.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLRangedAim), false, Hero);
	for (int32 Try = 0; Try < 4; ++Try)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldDynamic, Params))
		{
			break;
		}
		const ADLCharacterBase* Other = Cast<ADLCharacterBase>(Hit.GetActor());
		if (Other && (!Hero->IsHostileTo(Other) || Other->IsDead()))
		{
			Params.AddIgnoredActor(Other);
			continue;
		}
		return Hit.ImpactPoint;
	}
	return End;
}

void UDLRangedComponent::ComputeShot(bool bCameraAim, float Speed, float GravityScale, float MaxRange, FVector& OutMuzzle, FVector& OutDirection) const
{
	const ADLHeroCharacter* Hero = GetHero();
	const UWorld* World = GetWorld();
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	if (!Hero || !World)
	{
		OutMuzzle = FVector::ZeroVector;
		OutDirection = FVector::ForwardVector;
		return;
	}
	const FVector Chest = Hero->GetActorLocation() + FVector(0.f, 0.f, Set->MuzzleUp);

	FVector AimPoint;
	const ADLCharacterBase* Target = (!bCameraAim && Set->bLightShotsAimAtTarget) ? Hero->GetAimTarget() : nullptr;
	if (Target)
	{
		// Centre of the body, moved to where the target will be when the arrow gets there.
		AimPoint = Target->GetActorLocation();
		if (const UCapsuleComponent* Capsule = Target->GetCapsuleComponent())
		{
			AimPoint.Z += Capsule->GetScaledCapsuleHalfHeight() * 0.2f;
		}
		const float FlightTime = FMath::Min(FVector::Dist(Chest, AimPoint) / FMath::Max(300.f, Speed), FMath::Max(0.f, Set->MaxLeadSeconds));
		const FVector Velocity = Target->GetVelocity();
		AimPoint += FVector(Velocity.X, Velocity.Y, 0.f) * FlightTime;
	}
	else
	{
		AimPoint = GetCameraAimPoint(MaxRange);
	}

	FVector Flat = (AimPoint - Chest).GetSafeNormal2D();
	if (Flat.IsNearlyZero())
	{
		Flat = Hero->GetActorForwardVector().GetSafeNormal2D();
	}
	OutMuzzle = Chest + Flat * Set->MuzzleForward;
	// Aiming at something closer than the bow itself: shoot straight ahead instead of backwards.
	if (FVector::DotProduct(AimPoint - OutMuzzle, Flat) < 20.f)
	{
		AimPoint = OutMuzzle + Flat * 200.f + FVector(0.f, 0.f, AimPoint.Z - OutMuzzle.Z);
	}
	OutDirection = DLRanged::SolveLaunchDirection(OutMuzzle, AimPoint, Speed, World->GetGravityZ() * GravityScale);
}

// ===================== HUD =====================

void UDLRangedComponent::DrawHUD(AHUD* HUD, float CenterX, float CenterY, float UIScale) const
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!HUD || !Hero || Hero->IsDead())
	{
		return;
	}
	// Only while a bow or crossbow is out.
	if (!bDrawing && (!Hero->bWeaponsDrawn || GetArrowWeapon() == EDLWeaponType::None))
	{
		return;
	}
	const float Scale = FMath::Max(0.5f, UIScale);
	const float Charge = GetChargeFraction();
	const bool bFull = bDrawing && Charge >= 1.f;
	const FLinearColor Mark = bFull ? FLinearColor(1.f, 0.82f, 0.35f, 1.f) : FLinearColor(0.93f, 0.88f, 0.76f, 0.9f);
	const float Gap = FMath::Lerp(20.f, 7.f, bDrawing ? Charge : 0.f) * Scale;
	const float Length = 8.f * Scale;
	const float Thick = FMath::Max(1.f, 2.f * Scale);

	// Four marks that close in as the draw fills.
	HUD->DrawLine(CenterX - Gap - Length, CenterY, CenterX - Gap, CenterY, Mark, Thick);
	HUD->DrawLine(CenterX + Gap, CenterY, CenterX + Gap + Length, CenterY, Mark, Thick);
	HUD->DrawLine(CenterX, CenterY - Gap - Length, CenterX, CenterY - Gap, Mark, Thick);
	HUD->DrawLine(CenterX, CenterY + Gap, CenterX, CenterY + Gap + Length, Mark, Thick);

	if (bDrawing)
	{
		// Draw meter under the crosshair.
		const float Width = 72.f * Scale;
		const float Height = 4.f * Scale;
		const float X = CenterX - Width * 0.5f;
		const float Y = CenterY + 34.f * Scale;
		HUD->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), X - 1.f, Y - 1.f, Width + 2.f, Height + 2.f);
		HUD->DrawRect(Mark, X, Y, Width * Charge, Height);
	}
}
