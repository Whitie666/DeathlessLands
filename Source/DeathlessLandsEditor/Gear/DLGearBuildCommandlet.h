// DeathlessLands - DLGearBuild commandlet: turns the armor models into pieces that fit every body the creator can make.
//
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -run=DLGearBuild [-Steps=sockets,rigid,soft] [-Townsfolk] [-Only=GL_a,GL_b]
//       [-Sex=F|M|Both] [-BodyF=/Game/..] [-BodyM=/Game/..] [-HeadF=..] [-HeadM=..] [-DryRun] [-Report=<file.json>]
//
// What it does (all in place, safe to run again; nothing is deleted):
//  sockets  Measures both creator bodies and puts the 15 DLG_* sockets on them (mesh sockets, one frame per armor kind),
//           then writes DT_GearSocketFit: how far each socket moves / grows per body slider morph.
//  rigid    Hard parts (helmets, pauldrons, vambraces, gorgets, greaves, cuisses, knee cops, tassets, belts, mantles):
//           reads the raw imports /Game/DL/Gear/_Raw/SM_Raw_<part> made by dlgear_ue_import.py, scales and turns each one
//           onto the female body (the male body's socket carries the size difference) and writes the look rows'
//           RigidMesh assets. Owned-pack helmets (Warrior, Assassin girl) are moved onto the head by their bones.
//  soft     Chest, legs, gloves, boots, coats as skeletal meshes that follow the body (leader pose):
//           - Shell: cut from the body surface by bone region and pushed out a few mm. Same skin weights and every DL_*
//             slider / DLJ_* jiggle morph as the body, so it cannot clip. Also the stand-in for every look without a model.
//             A shell takes over whole creator hide regions (chest: torso, and the upper arms under a full sleeve; gloves:
//             hands; trousers: hips, thighs, shins; boots: feet), and pieces overlap with fixed distances from the skin.
//           - Fitted: an owned-pack piece moved onto the body by its bones, pushed out of the skin, pulled in where it floats,
//             then given the body's skin weights (coats keep their own) and every body morph from the nearest skin point.
//           One mesh per body: SK_Gear_<Slot>_<Class>_<Style>_F / _M.
//           HideBodyRegions of every soft row is WRITTEN here: only the hide regions its piece covers completely on both
//           bodies (read from the regions DLCreatorBuild paints into the body's vertex colour). Hidden skin that is not
//           covered would be a hole in the character. Run it again after every DLCreatorBuild run: shapes and regions change.
// Then it fills the look rows (MeshFemale/MeshMale/RigidMesh/sockets/Status/HideBodyRegions) in DT_GearLooks and writes a report
// (default <Project>/Saved/DLGear/gear_build_report.json) that patch_looks_csv.py folds back into the pack CSV.
#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "DLGearBuildCommandlet.generated.h"

UCLASS()
class UDLGearBuildCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UDLGearBuildCommandlet();
	virtual int32 Main(const FString& Params) override;
};
