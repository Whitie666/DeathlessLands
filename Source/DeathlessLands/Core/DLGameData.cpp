#include "Core/DLGameData.h"

namespace
{
	using ES = EDLSkillShape;
	using EE = EDLElement;
	using EC = EDLSkillCategory;

	struct FSkillDB
	{
		TMap<FName, FDLSkillDef> Skills;
		TArray<FName> Personal;
		TArray<FName> Ultimates;
		TArray<FName> Legendaries;

		FDLSkillDef& Add(const TCHAR* Name, EC Cat, ES Shape, EE Element, float Mana, float Cooldown, float Mult, float Range, float Radius = 0.f)
		{
			FString IdStr(Name);
			IdStr.ReplaceInline(TEXT(" "), TEXT(""));
			IdStr.ReplaceInline(TEXT("'"), TEXT(""));
			const FName Id(*IdStr);

			FDLSkillDef& D = Skills.Add(Id);
			D.Id = Id;
			D.DisplayName = Name;
			D.Category = Cat;
			D.Shape = Shape;
			D.Element = Element;
			D.ManaCost = Mana;
			D.Cooldown = Cooldown;
			D.DamageMult = Mult;
			D.Range = Range;
			D.Radius = Radius;

			switch (Shape)
			{
			case ES::MeleeArc:   D.Windup = 0.15f; break;
			case ES::SelfAoE:    D.Windup = 0.25f; break;
			case ES::GroundAoE:  D.Windup = 0.6f;  break;
			case ES::Projectile: D.Windup = 0.15f; if (D.Range <= 0.f) { D.Range = 2500.f; } break;
			case ES::Dash:       D.Windup = 0.25f; if (D.Radius <= 0.f) { D.Radius = 150.f; } break;
			}
			// Weapon swings and rushes scale with Attack Power; everything else is a spell.
			D.bSpell = !(Cat == EC::Weapon && (Shape == ES::MeleeArc || Shape == ES::Dash || Shape == ES::SelfAoE) && Element == EE::Physical);

			if (Cat == EC::Personal) { Personal.Add(Id); }
			if (Cat == EC::Ultimate) { Ultimates.Add(Id); }
			if (Cat == EC::Legendary) { Legendaries.Add(Id); }
			return D;
		}

		FSkillDB()
		{
			// ---------------- Personal skills (12 per hero, rolled from this pool) ----------------
			Add(TEXT("Fireball"),       EC::Personal, ES::Projectile, EE::Fire,      15, 3.f,  1.6f, 2500, 180);
			Add(TEXT("Frost Nova"),     EC::Personal, ES::SelfAoE,    EE::Cold,      25, 8.f,  1.4f, 0,    500);
			Add(TEXT("Chain Spark"),    EC::Personal, ES::Projectile, EE::Lightning, 20, 5.f,  0.9f, 2500).Projectiles = 3;
			Add(TEXT("Blink Strike"),   EC::Personal, ES::Dash,       EE::Shadow,    20, 6.f,  1.8f, 0,    180).DashDistance = 750;
			Add(TEXT("Earth Spike"),    EC::Personal, ES::GroundAoE,  EE::Physical,  25, 6.f,  2.2f, 1200, 250);
			Add(TEXT("Blade Fury"),     EC::Personal, ES::SelfAoE,    EE::Physical,  20, 5.f,  1.5f, 0,    350).bSpell = false;
			Add(TEXT("Venom Spit"),     EC::Personal, ES::Projectile, EE::Poison,    10, 2.f,  1.2f, 2000);
			Add(TEXT("Holy Smite"),     EC::Personal, ES::GroundAoE,  EE::Holy,      30, 8.f,  2.8f, 1200, 300);
			{ FDLSkillDef& D = Add(TEXT("Leap Slam"), EC::Personal, ES::Dash, EE::Physical, 25, 8.f, 2.0f, 0, 350); D.DashDistance = 850; D.Knockback = 600; D.bSpell = false; }
			Add(TEXT("Ice Lance"),      EC::Personal, ES::Projectile, EE::Cold,      15, 2.5f, 1.8f, 3000);
			Add(TEXT("Thunder Strike"), EC::Personal, ES::GroundAoE,  EE::Lightning, 35, 9.f,  3.2f, 1500, 220);
			Add(TEXT("Whirlwind"),      EC::Personal, ES::SelfAoE,    EE::Physical,  30, 7.f,  2.2f, 0,    400).bSpell = false;
			Add(TEXT("Shadow Bolt"),    EC::Personal, ES::Projectile, EE::Shadow,    20, 4.f,  2.0f, 2500);
			Add(TEXT("Soul Drain"),     EC::Personal, ES::Projectile, EE::Shadow,    25, 6.f,  1.5f, 2000).LifeLeechPct = 30;
			Add(TEXT("Inferno Ring"),   EC::Personal, ES::SelfAoE,    EE::Fire,      40, 12.f, 3.0f, 0,    600);
			Add(TEXT("Storm Lash"),     EC::Personal, ES::MeleeArc,   EE::Lightning, 15, 3.f,  2.0f, 380);

			// ---------------- Ultimates (R) ----------------
			Add(TEXT("Cataclysm"),      EC::Ultimate, ES::SelfAoE,    EE::Fire,      80, 45.f, 8.0f, 0,    900).Windup = 0.6f;
			Add(TEXT("Avalanche"),      EC::Ultimate, ES::GroundAoE,  EE::Cold,      70, 40.f, 9.0f, 1500, 700);
			Add(TEXT("Wrath of Storms"),EC::Ultimate, ES::GroundAoE,  EE::Lightning, 70, 40.f, 9.0f, 1800, 600);
			{ FDLSkillDef& D = Add(TEXT("Blood Moon"), EC::Ultimate, ES::SelfAoE, EE::Shadow, 70, 50.f, 6.0f, 0, 800); D.LifeLeechPct = 50; D.Windup = 0.5f; }

			// ---------------- Legendary weapon spells (9; F until R4) ----------------
			Add(TEXT("Meteor Fall"),     EC::Legendary, ES::GroundAoE, EE::Fire,      60, 25.f, 7.0f, 1500, 600).Windup = 1.0f;
			{ FDLSkillDef& D = Add(TEXT("Blood Maelstrom"), EC::Legendary, ES::SelfAoE, EE::Shadow, 40, 30.f, 4.0f, 0, 500); D.LifeLeechPct = 5; }
			{ FDLSkillDef& D = Add(TEXT("Avatar of War"), EC::Legendary, ES::SelfAoE, EE::Physical, 80, 60.f, 3.0f, 0, 600); D.Knockback = 900; D.bSpell = false; }
			Add(TEXT("Chain of Kings"),  EC::Legendary, ES::Projectile,EE::Lightning, 45, 15.f, 2.2f, 3000).Projectiles = 5;
			Add(TEXT("Time Rend"),       EC::Legendary, ES::MeleeArc,  EE::Cold,      70, 35.f, 5.0f, 700);
			Add(TEXT("Hungering Swarm"), EC::Legendary, ES::Projectile,EE::Shadow,    55, 40.f, 1.5f, 3000).Projectiles = 8;

			// ---------------- Weapon spells: 3 per weapon type ----------------
			// Sword
			Add(TEXT("Dash Strike"),    EC::Weapon, ES::Dash,      EE::Physical, 15, 5.f, 1.8f, 0, 150).DashDistance = 700;
			Add(TEXT("Riposte"),        EC::Weapon, ES::MeleeArc,  EE::Physical, 10, 4.f, 2.2f, 250);
			Add(TEXT("Whirling Blade"), EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 6.f, 1.6f, 0, 350);
			// Axe
			Add(TEXT("Cleave Wave"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 5.f, 2.0f, 450);
			Add(TEXT("Bleeding Throw"), EC::Weapon, ES::Projectile,EE::Physical, 12, 4.f, 1.6f, 1800);
			Add(TEXT("Rend"),           EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 6.f, 2.6f, 250);
			// Mace
			Add(TEXT("Ground Slam"),    EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 7.f, 2.0f, 0, 350).Knockback = 500;
			Add(TEXT("Concussive Bash"),EC::Weapon, ES::MeleeArc,  EE::Physical, 12, 5.f, 2.4f, 220);
			Add(TEXT("Shockwave"),      EC::Weapon, ES::Projectile,EE::Physical, 18, 6.f, 1.5f, 1500, 200);
			// Dagger
			Add(TEXT("Shadow Step"),    EC::Weapon, ES::Dash,      EE::Shadow,   12, 4.f, 1.6f, 0, 150).DashDistance = 600;
			Add(TEXT("Poison Flurry"),  EC::Weapon, ES::MeleeArc,  EE::Poison,   15, 4.f, 2.4f, 200);
			Add(TEXT("Fan of Knives"),  EC::Weapon, ES::Projectile,EE::Physical, 20, 6.f, 0.8f, 1500).Projectiles = 7;
			// Shield
			{ FDLSkillDef& D = Add(TEXT("Shield Charge"), EC::Weapon, ES::Dash, EE::Physical, 15, 6.f, 1.4f, 0, 180); D.DashDistance = 800; D.Knockback = 700; }
			Add(TEXT("Bulwark"),        EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 10.f, 1.0f, 0, 300);
			Add(TEXT("Reflect Wall"),   EC::Weapon, ES::SelfAoE,   EE::Holy,     20, 9.f, 1.2f, 0, 400);
			// Greatsword
			Add(TEXT("Earthsplitter"),  EC::Weapon, ES::GroundAoE, EE::Physical, 25, 7.f, 2.8f, 600, 250).Windup = 0.4f;
			Add(TEXT("Spinning Storm"), EC::Weapon, ES::SelfAoE,   EE::Physical, 30, 8.f, 2.4f, 0, 450);
			Add(TEXT("Executioner"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 25, 8.f, 4.0f, 300);
			// Great Hammer
			Add(TEXT("Quake"),          EC::Weapon, ES::SelfAoE,   EE::Physical, 30, 9.f, 2.6f, 0, 550).Knockback = 600;
			Add(TEXT("Thunderclap"),    EC::Weapon, ES::SelfAoE,   EE::Lightning,25, 7.f, 2.0f, 0, 450);
			Add(TEXT("Meteor Drop"),    EC::Weapon, ES::GroundAoE, EE::Fire,     35, 10.f, 3.5f, 900, 350);
			// Polearm
			Add(TEXT("Vault Strike"),   EC::Weapon, ES::Dash,      EE::Physical, 20, 6.f, 2.0f, 0, 250).DashDistance = 800;
			Add(TEXT("Sweeping Arc"),   EC::Weapon, ES::MeleeArc,  EE::Physical, 18, 5.f, 1.8f, 400);
			Add(TEXT("Impale"),         EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 6.f, 2.8f, 450);
			// Battle Staff
			Add(TEXT("Arc Nova"),       EC::Weapon, ES::SelfAoE,   EE::Lightning,25, 6.f, 2.0f, 0, 450);
			Add(TEXT("Frost Ring"),     EC::Weapon, ES::SelfAoE,   EE::Cold,     25, 7.f, 1.8f, 0, 500);
			Add(TEXT("Flame Pillar"),   EC::Weapon, ES::GroundAoE, EE::Fire,     25, 6.f, 2.6f, 1000, 200);
			// Rapier
			Add(TEXT("Lunge"),          EC::Weapon, ES::Dash,      EE::Physical, 12, 4.f, 1.8f, 0, 120).DashDistance = 500;
			Add(TEXT("Flurry of Thrusts"),EC::Weapon,ES::MeleeArc, EE::Physical, 15, 5.f, 2.6f, 280);
			Add(TEXT("Parry Counter"),  EC::Weapon, ES::MeleeArc,  EE::Physical, 10, 6.f, 3.0f, 250);
			// Scimitar
			Add(TEXT("Crescent Slash"), EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 4.f, 2.0f, 350);
			Add(TEXT("Dervish Spin"),   EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 6.f, 1.8f, 0, 350);
			Add(TEXT("Sand Veil"),      EC::Weapon, ES::SelfAoE,   EE::Physical, 15, 8.f, 1.0f, 0, 400);
			// Hatchet
			Add(TEXT("Hatchet Toss"),   EC::Weapon, ES::Projectile,EE::Physical, 10, 3.f, 1.6f, 1800);
			Add(TEXT("Frenzy Chop"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 5.f, 2.4f, 200);
			Add(TEXT("Boomerang Axe"),  EC::Weapon, ES::Projectile,EE::Physical, 15, 5.f, 2.0f, 1500);
			// War Pick
			Add(TEXT("Armor Breaker"),  EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 5.f, 2.6f, 220);
			Add(TEXT("Puncture"),       EC::Weapon, ES::MeleeArc,  EE::Physical, 12, 4.f, 2.2f, 220);
			Add(TEXT("Rock Spike"),     EC::Weapon, ES::GroundAoE, EE::Physical, 20, 6.f, 2.4f, 800, 200);
			// Flail
			Add(TEXT("Chain Sweep"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 5.f, 1.8f, 400);
			Add(TEXT("Skull Crack"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 6.f, 2.8f, 260);
			Add(TEXT("Whirling Chain"), EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 7.f, 1.8f, 0, 400);
			// Whip
			Add(TEXT("Lash Pull"),      EC::Weapon, ES::MeleeArc,  EE::Physical, 12, 5.f, 1.6f, 600).Knockback = -600; // negative pulls in
			Add(TEXT("Thunder Crack"),  EC::Weapon, ES::MeleeArc,  EE::Lightning,18, 5.f, 2.2f, 550);
			Add(TEXT("Entangle"),       EC::Weapon, ES::GroundAoE, EE::Poison,   18, 8.f, 1.2f, 800, 250);
			// Claws
			Add(TEXT("Pounce"),         EC::Weapon, ES::Dash,      EE::Physical, 12, 4.f, 1.8f, 0, 140).DashDistance = 600;
			Add(TEXT("Rake Frenzy"),    EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 4.f, 2.6f, 160);
			Add(TEXT("Feral Leap"),     EC::Weapon, ES::Dash,      EE::Physical, 18, 6.f, 2.2f, 0, 250).DashDistance = 900;
			// Gauntlets
			Add(TEXT("Uppercut"),       EC::Weapon, ES::MeleeArc,  EE::Physical, 12, 4.f, 2.4f, 170).Knockback = 500;
			Add(TEXT("Rapid Jabs"),     EC::Weapon, ES::MeleeArc,  EE::Physical, 12, 3.f, 2.0f, 170);
			Add(TEXT("Ground Punch"),   EC::Weapon, ES::SelfAoE,   EE::Physical, 18, 6.f, 2.0f, 0, 350);
			// Sickle
			Add(TEXT("Reap"),           EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 4.f, 2.0f, 220).LifeLeechPct = 10;
			Add(TEXT("Harvest Soul"),   EC::Weapon, ES::SelfAoE,   EE::Shadow,   20, 7.f, 1.8f, 0, 350).LifeLeechPct = 15;
			Add(TEXT("Venom Hook"),     EC::Weapon, ES::Projectile,EE::Poison,   12, 4.f, 1.6f, 1500);
			// Short Spear
			Add(TEXT("Javelin Throw"),  EC::Weapon, ES::Projectile,EE::Physical, 12, 3.f, 2.2f, 2500);
			Add(TEXT("Skewer"),         EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 5.f, 2.4f, 400);
			Add(TEXT("Phalanx Stance"), EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 8.f, 1.4f, 0, 300);
			// Chakram
			Add(TEXT("Ricochet"),       EC::Weapon, ES::Projectile,EE::Physical, 12, 4.f, 1.4f, 2000).Projectiles = 3;
			Add(TEXT("Ring of Blades"), EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 6.f, 1.8f, 0, 400);
			Add(TEXT("Returning Arc"),  EC::Weapon, ES::Projectile,EE::Physical, 15, 4.f, 2.0f, 2000);
			// Wand
			Add(TEXT("Arc Bolt"),       EC::Weapon, ES::Projectile,EE::Lightning,10, 2.f, 1.6f, 2800);
			Add(TEXT("Blink"),          EC::Weapon, ES::Dash,      EE::Shadow,   15, 5.f, 0.5f, 0, 120).DashDistance = 700;
			Add(TEXT("Mana Burst"),     EC::Weapon, ES::SelfAoE,   EE::Holy,     25, 6.f, 2.2f, 0, 400);
			// Torch
			Add(TEXT("Fire Breath"),    EC::Weapon, ES::MeleeArc,  EE::Fire,     15, 4.f, 2.0f, 450);
			Add(TEXT("Flame Wave"),     EC::Weapon, ES::Projectile,EE::Fire,     20, 5.f, 1.4f, 1500).Projectiles = 3;
			Add(TEXT("Ignite Ground"),  EC::Weapon, ES::GroundAoE, EE::Fire,     20, 6.f, 2.0f, 900, 300);
			// Buckler
			Add(TEXT("Parry"),          EC::Weapon, ES::SelfAoE,   EE::Physical, 8,  5.f, 0.8f, 0, 200);
			Add(TEXT("Riposte Bash"),   EC::Weapon, ES::MeleeArc,  EE::Physical, 10, 4.f, 2.2f, 200);
			Add(TEXT("Deflect"),        EC::Weapon, ES::SelfAoE,   EE::Holy,     12, 6.f, 1.0f, 0, 300);
			// Greataxe
			Add(TEXT("Decapitate"),     EC::Weapon, ES::MeleeArc,  EE::Physical, 25, 8.f, 4.0f, 280);
			Add(TEXT("Bloodstorm"),     EC::Weapon, ES::SelfAoE,   EE::Physical, 30, 8.f, 2.4f, 0, 450).LifeLeechPct = 8;
			Add(TEXT("Leaping Chop"),   EC::Weapon, ES::Dash,      EE::Physical, 25, 7.f, 2.8f, 0, 300).DashDistance = 800;
			// Katana
			Add(TEXT("Iaido Draw"),     EC::Weapon, ES::Dash,      EE::Physical, 20, 5.f, 2.6f, 0, 160).DashDistance = 700;
			Add(TEXT("Crescent Moon"),  EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 5.f, 2.6f, 400);
			Add(TEXT("Blade Dance"),    EC::Weapon, ES::SelfAoE,   EE::Physical, 25, 7.f, 2.2f, 0, 400);
			// Scythe
			Add(TEXT("Soul Reap"),      EC::Weapon, ES::MeleeArc,  EE::Shadow,   20, 5.f, 2.4f, 400).LifeLeechPct = 10;
			Add(TEXT("Death Spiral"),   EC::Weapon, ES::SelfAoE,   EE::Shadow,   30, 8.f, 2.4f, 0, 500);
			Add(TEXT("Grim Harvest"),   EC::Weapon, ES::GroundAoE, EE::Shadow,   30, 9.f, 3.0f, 900, 350).LifeLeechPct = 10;
			// Halberd
			Add(TEXT("Cleaving Thrust"),EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 5.f, 2.4f, 450);
			Add(TEXT("Hook and Pull"),  EC::Weapon, ES::MeleeArc,  EE::Physical, 15, 6.f, 1.6f, 500).Knockback = -700;
			Add(TEXT("Guard Breaker"),  EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 6.f, 3.0f, 360);
			// Twinblade
			Add(TEXT("Rotor Spin"),     EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 5.f, 2.0f, 0, 350);
			Add(TEXT("Dual Arc"),       EC::Weapon, ES::MeleeArc,  EE::Physical, 18, 4.f, 2.2f, 350);
			Add(TEXT("Blade Vortex"),   EC::Weapon, ES::SelfAoE,   EE::Physical, 30, 8.f, 2.6f, 0, 450);
			// Lance
			{ FDLSkillDef& D = Add(TEXT("Charge"), EC::Weapon, ES::Dash, EE::Physical, 20, 6.f, 2.8f, 0, 200); D.DashDistance = 1100; D.Knockback = 800; }
			Add(TEXT("Impaling Rush"),  EC::Weapon, ES::Dash,      EE::Physical, 25, 7.f, 3.0f, 0, 180).DashDistance = 900;
			Add(TEXT("Joust"),          EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 5.f, 2.6f, 500);
			// Greatclub
			Add(TEXT("Home Run"),       EC::Weapon, ES::MeleeArc,  EE::Physical, 25, 7.f, 3.2f, 300).Knockback = 1500;
			Add(TEXT("Earthshaker"),    EC::Weapon, ES::SelfAoE,   EE::Physical, 30, 9.f, 2.6f, 0, 550);
			Add(TEXT("Crush"),          EC::Weapon, ES::GroundAoE, EE::Physical, 25, 7.f, 3.0f, 400, 250);
			// Chainblade
			Add(TEXT("Rev Up"),         EC::Weapon, ES::SelfAoE,   EE::Physical, 20, 6.f, 1.8f, 0, 300);
			Add(TEXT("Grind"),          EC::Weapon, ES::MeleeArc,  EE::Physical, 20, 4.f, 2.6f, 250);
			Add(TEXT("Overheat"),       EC::Weapon, ES::SelfAoE,   EE::Fire,     30, 9.f, 2.8f, 0, 450);
			// War Scepter
			Add(TEXT("Meteor"),         EC::Weapon, ES::GroundAoE, EE::Fire,     35, 8.f, 3.2f, 1500, 350);
			Add(TEXT("Chain Lightning"),EC::Weapon, ES::Projectile,EE::Lightning,25, 5.f, 1.6f, 2500).Projectiles = 3;
			Add(TEXT("Frost Wall"),     EC::Weapon, ES::GroundAoE, EE::Cold,     25, 8.f, 1.8f, 1000, 400);
			// Anchor
			Add(TEXT("Anchor Drop"),    EC::Weapon, ES::GroundAoE, EE::Physical, 30, 8.f, 3.6f, 600, 300);
			Add(TEXT("Tidal Sweep"),    EC::Weapon, ES::SelfAoE,   EE::Cold,     30, 8.f, 2.4f, 0, 550);
			Add(TEXT("Drag Under"),     EC::Weapon, ES::GroundAoE, EE::Shadow,   30, 9.f, 2.6f, 700, 350);
			// Fix pack "bows": the starting spells of the four arrow weapons (ids match DT_Skills.csv). Projectile ones fly
			// as real arrows (UDLGA_Skill::OnSkillFire), with pierce / speed from UDLRangedSettings::SkillArrows.
			// Shortbow
			{ FDLSkillDef& D = Add(TEXT("Rapid Fire"), EC::Weapon, ES::Projectile, EE::Physical, 20, 6.f, 0.75f, 2500); D.Projectiles = 3; D.bSpell = false; }
			{ FDLSkillDef& D = Add(TEXT("Tumble Shot"), EC::Weapon, ES::Dash, EE::Physical, 25, 9.f, 1.5f, 0, 220); D.DashDistance = 650; D.bSpell = false; }
			Add(TEXT("Arrow Rain"),     EC::Weapon, ES::GroundAoE, EE::Physical, 40, 12.f,2.6f, 2000, 500).bSpell = false;
			// Longbow
			Add(TEXT("Piercing Shot"),  EC::Weapon, ES::Projectile,EE::Physical, 30, 8.f, 2.6f, 3500).bSpell = false;
			Add(TEXT("Sniper's Mark"),  EC::Weapon, ES::Projectile,EE::Shadow,   40, 14.f,3.4f, 3500);
			{ FDLSkillDef& D = Add(TEXT("Volley"), EC::Weapon, ES::Projectile, EE::Physical, 25, 7.f, 0.9f, 3000); D.Projectiles = 5; D.bSpell = false; }
			// Crossbow
			Add(TEXT("Explosive Bolt"), EC::Weapon, ES::Projectile,EE::Fire,     20, 5.f, 1.7f, 2500, 300);
			Add(TEXT("Pinning Shot"),   EC::Weapon, ES::Projectile,EE::Physical, 20, 5.f, 1.6f, 2500).bSpell = false;
			{ FDLSkillDef& D = Add(TEXT("Siege Bolt"), EC::Weapon, ES::Projectile, EE::Physical, 25, 6.f, 2.8f, 2800, 220); D.Knockback = 900; D.bSpell = false; }
			// Hand crossbow
			{ FDLSkillDef& D = Add(TEXT("Quick Draw"), EC::Weapon, ES::Projectile, EE::Physical, 30, 9.f, 1.3f, 1500); D.Projectiles = 2; D.bSpell = false; }
			Add(TEXT("Smoke Bolt"),     EC::Weapon, ES::Projectile,EE::Shadow,   20, 5.f, 1.4f, 1500, 350);
			{ FDLSkillDef& D = Add(TEXT("Bounce Bolt"), EC::Weapon, ES::Projectile, EE::Physical, 25, 7.f, 0.8f, 1500); D.Projectiles = 3; D.bSpell = false; }
		}
	};

	const FSkillDB& GetSkillDB()
	{
		static FSkillDB DB;
		return DB;
	}

	FName SkillId(const TCHAR* Name)
	{
		FString S(Name);
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("'"), TEXT(""));
		return FName(*S);
	}

	struct FWeaponDB
	{
		TArray<FDLWeaponTypeDef> Types; // indexed by EDLWeaponType
		TArray<EDLWeaponType> All;

		void Add(EDLWeaponType Type, const TCHAR* Name, bool b2H, float Damage, float Speed, float Crit, float ReachMeters,
			const TCHAR* S1, const TCHAR* S2, const TCHAR* S3, EE Element = EE::Physical, bool bRanged = false, bool bOffHand = false)
		{
			FDLWeaponTypeDef& D = Types[(int32)Type];
			D.Type = Type;
			D.DisplayName = Name;
			D.bTwoHanded = b2H;
			D.BaseDamage = Damage;
			D.SpeedMult = Speed;
			D.BaseCrit = Crit;
			D.Reach = ReachMeters * 100.f;
			D.Element = Element;
			D.bRanged = bRanged;
			D.bOffHandOnly = bOffHand;
			D.SpellPool = { SkillId(S1), SkillId(S2), SkillId(S3) };
			All.Add(Type);
		}

		FWeaponDB()
		{
			Types.SetNum((int32)EDLWeaponType::Count);
			// Numbers from the loot doc's "Base stats per weapon type" tables (all guesses there).
			Add(EDLWeaponType::Sword,       TEXT("Sword"),        false, 10, 1.0f,  5, 2.0f, TEXT("Dash Strike"), TEXT("Riposte"), TEXT("Whirling Blade"));
			Add(EDLWeaponType::Axe,         TEXT("Axe"),          false, 12, 0.9f,  5, 2.0f, TEXT("Cleave Wave"), TEXT("Bleeding Throw"), TEXT("Rend"));
			Add(EDLWeaponType::Mace,        TEXT("Mace"),         false, 13, 0.8f,  4, 1.8f, TEXT("Ground Slam"), TEXT("Concussive Bash"), TEXT("Shockwave"));
			Add(EDLWeaponType::Dagger,      TEXT("Dagger"),       false,  7, 1.4f, 10, 1.2f, TEXT("Shadow Step"), TEXT("Poison Flurry"), TEXT("Fan of Knives"));
			Add(EDLWeaponType::Shield,      TEXT("Shield"),       false,  5, 0.8f,  3, 1.5f, TEXT("Shield Charge"), TEXT("Bulwark"), TEXT("Reflect Wall"), EE::Physical, false, true);
			Add(EDLWeaponType::Rapier,      TEXT("Rapier"),       false,  8, 1.25f, 8, 2.2f, TEXT("Lunge"), TEXT("Flurry of Thrusts"), TEXT("Parry Counter"));
			Add(EDLWeaponType::Scimitar,    TEXT("Scimitar"),     false,  9, 1.1f,  6, 1.9f, TEXT("Crescent Slash"), TEXT("Dervish Spin"), TEXT("Sand Veil"));
			Add(EDLWeaponType::Hatchet,     TEXT("Hatchet"),      false,  9, 1.15f, 5, 1.6f, TEXT("Hatchet Toss"), TEXT("Frenzy Chop"), TEXT("Boomerang Axe"));
			Add(EDLWeaponType::WarPick,     TEXT("War Pick"),     false, 14, 0.7f,  5, 1.7f, TEXT("Armor Breaker"), TEXT("Puncture"), TEXT("Rock Spike"));
			Add(EDLWeaponType::Flail,       TEXT("Flail"),        false, 12, 0.85f, 4, 2.3f, TEXT("Chain Sweep"), TEXT("Skull Crack"), TEXT("Whirling Chain"));
			Add(EDLWeaponType::Whip,        TEXT("Whip"),         false,  6, 1.2f,  5, 5.0f, TEXT("Lash Pull"), TEXT("Thunder Crack"), TEXT("Entangle"));
			Add(EDLWeaponType::Claws,       TEXT("Claws"),        false,  5, 1.8f,  8, 1.0f, TEXT("Pounce"), TEXT("Rake Frenzy"), TEXT("Feral Leap"));
			Add(EDLWeaponType::Gauntlets,   TEXT("Gauntlets"),    false,  8, 1.3f,  5, 1.0f, TEXT("Uppercut"), TEXT("Rapid Jabs"), TEXT("Ground Punch"));
			Add(EDLWeaponType::Sickle,      TEXT("Sickle"),       false,  8, 1.2f,  7, 1.5f, TEXT("Reap"), TEXT("Harvest Soul"), TEXT("Venom Hook"), EE::Poison);
			Add(EDLWeaponType::ShortSpear,  TEXT("Short Spear"),  false,  9, 1.0f,  5, 3.0f, TEXT("Javelin Throw"), TEXT("Skewer"), TEXT("Phalanx Stance"));
			Add(EDLWeaponType::Chakram,     TEXT("Chakram"),      false,  7, 1.1f,  7, 6.0f, TEXT("Ricochet"), TEXT("Ring of Blades"), TEXT("Returning Arc"), EE::Physical, true);
			Add(EDLWeaponType::Wand,        TEXT("Wand"),         false,  6, 1.2f,  5, 8.0f, TEXT("Arc Bolt"), TEXT("Blink"), TEXT("Mana Burst"), EE::Lightning, true);
			Add(EDLWeaponType::Torch,       TEXT("Torch"),        false,  8, 1.0f,  4, 1.6f, TEXT("Fire Breath"), TEXT("Flame Wave"), TEXT("Ignite Ground"), EE::Fire);
			Add(EDLWeaponType::Buckler,     TEXT("Buckler"),      false,  3, 1.0f,  3, 1.2f, TEXT("Parry"), TEXT("Riposte Bash"), TEXT("Deflect"), EE::Physical, false, true);
			Add(EDLWeaponType::Greatsword,  TEXT("Greatsword"),   true,  20, 0.8f,  5, 2.8f, TEXT("Earthsplitter"), TEXT("Spinning Storm"), TEXT("Executioner"));
			Add(EDLWeaponType::GreatHammer, TEXT("Great Hammer"), true,  26, 0.6f,  4, 2.5f, TEXT("Quake"), TEXT("Thunderclap"), TEXT("Meteor Drop"));
			Add(EDLWeaponType::Polearm,     TEXT("Polearm"),      true,  18, 0.9f,  5, 3.5f, TEXT("Vault Strike"), TEXT("Sweeping Arc"), TEXT("Impale"));
			Add(EDLWeaponType::BattleStaff, TEXT("Battle Staff"), true,  14, 1.1f,  6, 3.0f, TEXT("Arc Nova"), TEXT("Frost Ring"), TEXT("Flame Pillar"));
			Add(EDLWeaponType::MagicStaff,  TEXT("Magic Staff"),  true,  12, 1.0f,  6, 14.0f, TEXT("Arcane Missile"), TEXT("Frost Nova"), TEXT("Fireball"), EE::Fire, true);
			Add(EDLWeaponType::Greataxe,    TEXT("Greataxe"),     true,  24, 0.7f,  5, 2.6f, TEXT("Decapitate"), TEXT("Bloodstorm"), TEXT("Leaping Chop"));
			Add(EDLWeaponType::Katana,      TEXT("Katana"),       true,  15, 1.1f,  9, 2.4f, TEXT("Iaido Draw"), TEXT("Crescent Moon"), TEXT("Blade Dance"));
			Add(EDLWeaponType::Scythe,      TEXT("Scythe"),       true,  19, 0.85f, 6, 3.2f, TEXT("Soul Reap"), TEXT("Death Spiral"), TEXT("Grim Harvest"));
			Add(EDLWeaponType::Halberd,     TEXT("Halberd"),      true,  21, 0.75f, 5, 3.6f, TEXT("Cleaving Thrust"), TEXT("Hook and Pull"), TEXT("Guard Breaker"));
			Add(EDLWeaponType::Twinblade,   TEXT("Twinblade"),    true,  13, 1.3f,  6, 2.6f, TEXT("Rotor Spin"), TEXT("Dual Arc"), TEXT("Blade Vortex"));
			Add(EDLWeaponType::Lance,       TEXT("Lance"),        true,  22, 0.7f,  5, 4.0f, TEXT("Charge"), TEXT("Impaling Rush"), TEXT("Joust"));
			Add(EDLWeaponType::Greatclub,   TEXT("Greatclub"),    true,  28, 0.55f, 3, 2.4f, TEXT("Home Run"), TEXT("Earthshaker"), TEXT("Crush"));
			Add(EDLWeaponType::Chainblade,  TEXT("Chainblade"),   true,   9, 1.8f,  4, 2.2f, TEXT("Rev Up"), TEXT("Grind"), TEXT("Overheat"));
			Add(EDLWeaponType::WarScepter,  TEXT("War Scepter"),  true,  12, 1.0f,  5, 10.0f, TEXT("Meteor"), TEXT("Chain Lightning"), TEXT("Frost Wall"), EE::Fire, true);
			Add(EDLWeaponType::Anchor,      TEXT("Anchor"),       true,  32, 0.5f,  4, 3.0f, TEXT("Anchor Drop"), TEXT("Tidal Sweep"), TEXT("Drag Under"));
			// Fix pack "bows": numbers from DT_ItemBases.csv (Base_Weapon_Shortbow ...). Reach is the arrow's range.
			// bRanged stays true so the old bolt attack still works if the arrow abilities are ever missing.
			Add(EDLWeaponType::Shortbow,    TEXT("Shortbow"),     true,   9, 1.4f,  7, 18.0f, TEXT("Rapid Fire"), TEXT("Tumble Shot"), TEXT("Arrow Rain"), EE::Physical, true);
			Add(EDLWeaponType::Longbow,     TEXT("Longbow"),      true,  20, 0.65f, 8, 30.0f, TEXT("Piercing Shot"), TEXT("Sniper's Mark"), TEXT("Volley"), EE::Physical, true);
			Add(EDLWeaponType::Crossbow,    TEXT("Crossbow"),     true,  26, 0.5f,  6, 25.0f, TEXT("Explosive Bolt"), TEXT("Pinning Shot"), TEXT("Siege Bolt"), EE::Physical, true);
			Add(EDLWeaponType::HandCrossbow,TEXT("Hand Crossbow"),false,  6, 1.3f,  6, 12.0f, TEXT("Quick Draw"), TEXT("Smoke Bolt"), TEXT("Bounce Bolt"), EE::Physical, true);

			// Rebuild (Dec 2026): only 10 weapon types drop or spawn. The other 28 keep their
			// definitions above so old items and table rows still load, but nothing rolls them.
			// Bow uses the Longbow slot. See the rebuild plan, "Ten weapons".
			Types[(int32)EDLWeaponType::Longbow].DisplayName = TEXT("Bow");
			All = {
				EDLWeaponType::Sword, EDLWeaponType::Axe, EDLWeaponType::Mace, EDLWeaponType::Dagger,
				EDLWeaponType::Shield,
				EDLWeaponType::Greatsword, EDLWeaponType::GreatHammer, EDLWeaponType::Polearm,
				EDLWeaponType::BattleStaff, EDLWeaponType::Longbow, EDLWeaponType::MagicStaff };
		}
	};

	const FWeaponDB& GetWeaponDB()
	{
		static FWeaponDB DB;
		return DB;
	}

	const TCHAR* MaterialTier(int32 ItemLevel)
	{
		if (ItemLevel < 5)  { return TEXT("Rusty"); }
		if (ItemLevel < 12) { return TEXT("Iron"); }
		if (ItemLevel < 25) { return TEXT("Steel"); }
		if (ItemLevel < 45) { return TEXT("Mithril"); }
		if (ItemLevel < 70) { return TEXT("Adamant"); }
		return TEXT("Voidforged");
	}
}

namespace DLGameData
{
	const FDLWeaponTypeDef& GetWeaponType(EDLWeaponType Type)
	{
		const FWeaponDB& DB = GetWeaponDB();
		const int32 Index = FMath::Clamp((int32)Type, 0, DB.Types.Num() - 1);
		return DB.Types[Index];
	}

	const TArray<EDLWeaponType>& GetAllWeaponTypes()
	{
		return GetWeaponDB().All;
	}

	const FDLSkillDef* FindSkill(FName Id)
	{
		if (Id.IsNone()) { return nullptr; }
		return GetSkillDB().Skills.Find(Id);
	}

	const TArray<FName>& GetPersonalSkillPool()  { return GetSkillDB().Personal; }
	const TArray<FName>& GetUltimatePool()       { return GetSkillDB().Ultimates; }
	const TArray<FName>& GetLegendarySpellPool() { return GetSkillDB().Legendaries; }

	FString MakeWeaponName(EDLWeaponType Type, int32 ItemLevel)
	{
		return FString::Printf(TEXT("%s %s"), MaterialTier(ItemLevel), *GetWeaponType(Type).DisplayName);
	}

	FString MakeArmorName(EDLItemSlot Slot, int32 ItemLevel)
	{
		// Light / medium / heavy base types unlock with item level (Plate from ilvl 20, as in the doc).
		const int32 Tier = ItemLevel < 8 ? 0 : (ItemLevel < 20 ? 1 : 2);
		static const TCHAR* Names[7][3] =
		{
			{ TEXT("Leather Cap"),     TEXT("Iron Helm"),        TEXT("Plate Helm") },
			{ TEXT("Padded Mantle"),   TEXT("Chain Pauldrons"),  TEXT("Plate Pauldrons") },
			{ TEXT("Leather Vest"),    TEXT("Chain Hauberk"),    TEXT("Plate Chest") },
			{ TEXT("Leather Gloves"),  TEXT("Chain Gauntlets"),  TEXT("Plate Gauntlets") },
			{ TEXT("Leather Leggings"),TEXT("Chain Greaves"),    TEXT("Plate Legguards") },
			{ TEXT("Leather Boots"),   TEXT("Chain Boots"),      TEXT("Plate Sabatons") },
			{ TEXT("Travel Cloak"),    TEXT("Battle Coat"),      TEXT("Warlord's Mantle") },
		};
		const int32 Row = FMath::Clamp((int32)Slot - (int32)EDLItemSlot::Helmet, 0, 6);
		return Names[Row][Tier];
	}
}
