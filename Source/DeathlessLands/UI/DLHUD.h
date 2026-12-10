#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Core/DLTypes.h"
#include "DLHUD.generated.h"

class ADLHeroCharacter;
class ADLCharacterBase;
class UFont;

struct FDLFloatingText
{
	FString Text;
	FLinearColor Color = FLinearColor::White;
	FVector WorldLocation = FVector::ZeroVector;
	float StartTime = 0.f;
};

/**
 * Dark fantasy overlay HUD, drawn straight to the canvas so the prototype needs no UI assets:
 * near-black panels with bronze trim, blood-red life, deep-blue mana, parchment text.
 * It will be rebuilt in UMG with real art once the systems settle.
 */
UCLASS()
class DEATHLESSLANDS_API ADLHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** 5.8: AHUD::Canvas is protected; HUD components (world events, defence placement) read it through this. */
	UCanvas* GetHUDCanvas() const { return Canvas; }

	void AddFloatingText(const FString& Text, FLinearColor Color, const FVector& WorldLocation);

protected:
	// Underwater camera look: darker, bluer-green and dimmer the further the camera is below the surface.
	void UpdateUnderwaterView(class ADLHeroCharacter* Hero);
	bool bUnderwaterViewActive = false;

	// Drawing helpers
	void Panel(float X, float Y, float W, float H, float Alpha = 0.85f);
	void Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness = 1.f);
	void Bar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill, const FLinearColor& Back);
	void Text(const FString& Str, float X, float Y, const FLinearColor& Color, float Scale = 1.f, bool bCentered = false, UFont* Font = nullptr);
	float TextWidth(const FString& Str, float Scale = 1.f, UFont* Font = nullptr) const;
	// Five-pointed star (enemy rank: 1 normal, 2 elite, 3 boss).
	void DrawStar(float CenterX, float CenterY, float Radius, const FLinearColor& Color);
	void DrawStars(float LeftX, float CenterY, int32 Count, float Radius);
	// Round badge with the rank stars arranged in a circle (1 in the middle, 2 opposite, 3 in a triangle...).
	void DrawStarBadge(float CenterX, float CenterY, float Radius, int32 Count, const FLinearColor& Rim);

	// Sections
	void DrawVitals(ADLHeroCharacter* Hero);
	void DrawSkillBar(ADLHeroCharacter* Hero);
	void DrawTargetFrame(ADLHeroCharacter* Hero);
	void DrawNameplates(ADLHeroCharacter* Hero);
	/** ui_modern: name + equipped title above a hero (your own hero too). */
	void DrawHeroNameTitle(ADLCharacterBase* Other, ADLHeroCharacter* Hero, bool bSelf);
	/** ui_modern: names (and service) above town NPCs: quest givers, vendors, smiths, boards. */
	void DrawNPCNames(ADLHeroCharacter* Hero);
	void DrawLootLabels(ADLHeroCharacter* Hero);
	// "F  Pick up <item>" (rarity colour, "+N more") bottom-centre above the skill bar while pack ground loot is in range.
	void DrawPickupPrompt(ADLHeroCharacter* Hero);
	void DrawFloatingTexts();
	void DrawLog(ADLHeroCharacter* Hero);
	void DrawItemTooltip(ADLHeroCharacter* Hero);
	void DrawCharacterPanel(ADLHeroCharacter* Hero);
	void DrawHelp();
	void DrawDeathScreen(ADLHeroCharacter* Hero);
	// Revive window (core-systems death component): countdown and the free revive key.
	void DrawDownedScreen(ADLHeroCharacter* Hero);
	void DrawWorldRings(ADLHeroCharacter* Hero);
	/** Red "!" over enemies joining the fight (assist aggro), clamped to the screen edge when off screen. */
	void DrawThreatMarkers();
	// Paired ultimate invite: Y / N answer it; draws a canvas prompt when no WBP_PairedInvite listens.
	void DrawPairedInvite(ADLHeroCharacter* Hero);

	TArray<FDLFloatingText> FloatingTexts;
	float UIScale = 1.f;
	// "F  Open grave" / "F  Trade" when no drop is in range: what UDLRoyalWindowSubsystem::FindInteractTarget found
	// (0 none, 1 grave, 2 vendor), re-checked every 0.25 s (it iterates actors).
	uint8 CachedRoyalPrompt = 0;
	float NextRoyalPromptProbe = 0.f;
};
