// Fix pack "bows": everything a hero needs to use a bow or crossbow that is not the arrow itself.
// Lives on ADLHeroCharacter (created in its constructor). The hero calls in through a few one-line hooks; the two
// shot abilities (GAS/DLRangedAbilities) use it for aim and for the draw state.
//  - input: which attack button is down, and sending the release to the ability on the server
//  - aim: tab target (with lead) or the camera crosshair, solved for the arrow's drop
//  - visuals: draw / hold / loose clips on the upper body, arrow on the string, bow in the left hand, zoom
//  - HUD: aim marks and draw meter around the crosshair
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/DLTypes.h"
#include "Combat/DLRangedSettings.h"
#include "DLRangedComponent.generated.h"

class ADLHeroCharacter;
class AHUD;
class UAbilitySystemComponent;
class UAnimSequenceBase;
class USceneComponent;
class UStaticMeshComponent;
struct FDLItem;

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLRangedComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRangedComponent();

	static UDLRangedComponent* Get(const AActor* Actor);

	// Ability input ids of the two arrow shots (150 / 151 are the melee light / heavy attack).
	static constexpr int32 InputArrowShot = 152;
	static constexpr int32 InputArrowPowerShot = 153;

	// Action ids sent through ADLCharacterBase::PlayAction, so every client sees the draw.
	static const FName ActionDraw;     // left click draw started; Duration = time to full draw
	static const FName ActionAim;      // right click power shot draw started
	static const FName ActionLoose;    // arrow left the string
	static const FName ActionCancel;   // draw broken off

	// ---------------- hooks called by ADLHeroCharacter ----------------

	/** Attack button went down / up (left click = light, right click = heavy). */
	void SetAttackHeld(bool bHeavy, bool bDown);

	/** 150 / 151 become the arrow shot ids while the attacking hand holds a bow or crossbow. */
	int32 RemapAttackInput(int32 InputId) const;

	/** Server: gives the two arrow abilities. */
	void GrantAbilities(UAbilitySystemComponent* ASC);

	/** True when the main-hand weapon is a bow (shown in the left hand). */
	bool MainWeaponInLeftHand() const;

	/** After the hero placed the weapon models: the settings' extra turn for bows and crossbows. */
	void OnWeaponVisualsUpdated();

	/** Draw / loose actions. Returns true when the action was one of ours. */
	bool PlayRangedAction(FName ActionId, float Duration);

	/** Movement input scale: below 1 while a draw is held. */
	float GetMoveInputScale() const;

	// ---------------- used by the shot abilities ----------------

	bool IsAttackHeld(bool bHeavy) const { return bHeavy ? bHeavyDown : bLightDown; }

	/** Owning client: tells the ability (here and on the server) that the button is up. */
	void SendRelease(bool bHeavy);

	/**
	 * Where a shot starts and which way it leaves so that it lands on the aim point.
	 * bCameraAim = false uses the tab target when there is one (with lead); otherwise the camera crosshair.
	 * Works on the server: the camera line is rebuilt from the control rotation the client sends with its movement.
	 */
	void ComputeShot(bool bCameraAim, float Speed, float GravityScale, float MaxRange, FVector& OutMuzzle, FVector& OutDirection) const;

	/** The point under the crosshair (world or a hostile), at most MaxRange away. */
	FVector GetCameraAimPoint(float MaxRange) const;

	/** Flat direction the hero should face for a shot. */
	FVector GetFacingDirection(bool bCameraAim) const;

	/** The weapon in the hand that attacks next (None when it is not a bow or crossbow). */
	EDLWeaponType GetArrowWeapon() const;

	/** Bow or crossbow the hero carries (main hand first, then off hand). Works on every machine. */
	EDLArrowWeaponKind GetHeldKind() const;

	/** Fix pack "weapon_grip": which hands close on the weapon while it is out (0 none, 1 fist, 2 bow string hook). */
	void GetGripHands(uint8& OutLeft, uint8& OutRight) const;

	// ---------------- HUD ----------------

	bool IsDrawing() const { return bDrawing; }
	bool IsPowerShot() const { return bDrawing && bDrawHeavy; }
	/** 0..1 while drawing (1 = full draw), else 0. */
	float GetChargeFraction() const;
	/** Called by ADLHUD for the local hero, before the crosshair dot. Centre = the crosshair, in canvas pixels. */
	void DrawHUD(AHUD* HUD, float CenterX, float CenterY, float UIScale) const;

	// ---------------- test scaffolding (fix pack "bows_gallery", bodies in Combat/DLBowGallery.cpp) ----------------
	// Console: DL.Bow.Equip <Type>, DL.Bow.Hold <light|heavy> <1|0>, DL.Bow.Camera <yaw> [pitch] [dist] | reset, DL.Bow.Gallery.

	/** Local hero: presses or lets go of left (light) / right (heavy) click, as the player would. */
	void DebugAttackInput(bool bHeavy, bool bDown);
	/** Keeps the weapons in the hands (true) or lets them go back to the back / hip after the usual 5 s (false). */
	void DebugKeepDrawn(bool bKeep);
	/** Camera from YawDeg around the hero (0 = behind, 90 = right side, 180 = front, 270 = left side), without turning
	 *  the aim (the hero keeps facing its control rotation). bReset gives the normal follow camera back. */
	void DebugGalleryCamera(bool bReset, float YawDeg = 0.f, float PitchDeg = -8.f, float Distance = 260.f);
	/** Test: sets BowHeldRotation / CrossbowHeldRotation for this session (not saved) and re-places the weapons. */
	void DebugSetHeldRotation(bool bCrossbow, const FRotator& Rotation);
	/** Fix pack "weapon_grip": BowHeldOffset / CrossbowHeldOffset for this session, re-places the weapons. */
	void DebugSetHeldOffset(bool bCrossbow, const FVector& Offset);
	/** Fix pack "weapon_grip": close-up camera on a bone (hand_l / hand_r), YawDeg around the hero as in DebugGalleryCamera. */
	void DebugHandCamera(FName Bone, float YawDeg, float PitchDeg, float Distance);
	/** Fix pack "hand_pose": BowWristRotation / CrossbowWristRotation for this session, re-places the weapons. */
	void DebugSetWrist(bool bCrossbow, const FRotator& Rotation);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	ADLHeroCharacter* GetHero() const;
	void PlayUpper(UAnimSequenceBase* Clip, float Rate, bool bHoldLastFrame);
	void EndDraw(bool bStopClip);

	// Fix pack "crossbow_aim"
	enum class ECrossbowClip : uint8 { Aim, Fire, PowerFire };
	UAnimSequenceBase* LoadCrossbowClip(ECrossbowClip Which) const;
	void UpdateNockedArrow();
	void UpdateZoom(float DeltaTime);

	// Local input.
	bool bLightDown = false;
	bool bHeavyDown = false;
	float LastReleaseSent = -10.f;

	// Draw shown on this machine (owner: predicted; others: from the multicast action).
	bool bDrawing = false;
	bool bDrawHeavy = false;
	float DrawStartTime = 0.f;
	float DrawFullSeconds = 1.f;

	// Zoom while aiming a power shot (local player).
	float ZoomAlpha = 0.f;
	float BaseFOV = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> NockRoot;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> NockedArrow;
};
