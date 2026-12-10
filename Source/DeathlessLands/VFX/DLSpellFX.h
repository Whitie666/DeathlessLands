// Spell visuals. Every cast sends one FDLSpellCue (skill id, shape, element, final radius) to all
// clients, and this draws it:
//   1. Plays the skill's own animation montage if it has one.
//   2. Spawns a Niagara system, looked up in this order:
//        /Game/VFX/Spells/NS_<SkillId>           (unique effect for one spell)
//        /Game/VFX/Elements/NS_<Element>_<Shape> (shared effect, e.g. NS_Cold_SelfAoE)
//      and passes it user parameters: Radius (cm, already includes Area bonuses), Color,
//      Element (int), EndPoint (vector), Duration. So a bigger Area stat makes the effect bigger,
//      and a fire spell converted to cold picks the cold colour and the cold effect.
//   3. If no Niagara asset exists yet, draws a coloured debug shape so the game is still readable.
#pragma once

#include "CoreMinimal.h"
#include "Core/DLTypes.h"

class ADLCharacterBase;

namespace DLSpellFX
{
	void PlayCue(ADLCharacterBase* Caster, const FDLSpellCue& Cue);

	// Ring on the ground, used by cues and by the HUD's aggro indicators.
	// Pie slice on the ground: HalfAngleDeg either side of Forward (used for cone aggro).
	void DrawGroundCone(const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FColor& Color, float Duration, float Thickness);

	void DrawGroundRing(const UWorld* World, const FVector& Center, float Radius, const FColor& Color, float Duration, float Thickness, int32 Segments = 48);
}
