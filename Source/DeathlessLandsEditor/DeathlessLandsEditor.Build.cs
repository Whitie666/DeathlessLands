using UnrealBuildTool;

public class DeathlessLandsEditor : ModuleRules
{
	public DeathlessLandsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd", "EditorFramework", "LevelEditor", "Landscape", "LandscapeEditor",
			"MaterialEditor", "Json", "AssetRegistry", "AssetTools", "RenderCore", "RHI",
			"ImageWrapper", "ImageCore", "DeathlessLands", "Water", "SkeletalMeshDescription", "StaticMeshDescription", "MeshDescription", "AnimationCore", "HairStrandsCore", "PCG", "MeshMergeUtilities", "UMG", "UMGEditor", "Kismet", "Slate", "SlateCore", "SkeletalMeshUtilitiesCommon", "DeveloperSettings",
			"Localization"   // localization_sk: DLLocSetup commandlet (Localization Dashboard target + step configs)
		});
	}
}
