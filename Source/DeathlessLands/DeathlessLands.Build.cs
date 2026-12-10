// DeathlessLands.Build.cs: the union of every pack's Build.cs snippet (integration review, 4 Dec 2026).
// Replace the body of your existing file with this, but KEEP any module your grey-box code already listed
// (compare with the backup the install script makes). Modules listed twice are harmless.
using System.IO;
using UnrealBuildTool;

public class DeathlessLands : ModuleRules
{
	public DeathlessLands(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Packs include each other as "Loot/DLLootTypes.h", "Crafting/...", "HUD/...", so the module root must be on the path.
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "ApplicationCore", "RHI",
			"NetCore", "DeveloperSettings", "AnimationCore",
			"GameplayAbilities", "GameplayTags", "GameplayTasks",
			"AIModule", "NavigationSystem", "StateTreeModule", "GameplayStateTreeModule",
			"Niagara", "AudioMixer", "PhysicsCore",
			"ProceduralMeshComponent",	// melee_vfx2: blade-sized weapon trail ribbon (engine plugin, enabled by default)
			"UMG", "Slate", "SlateCore", "AssetRegistry",	// AssetRegistry: WorldSpawn / Townsfolk (IAssetRegistry); explicit, not only through Engine
			"EnhancedInput", "CommonInput", "CommonUI",
			"OnlineSubsystem", "OnlineSubsystemUtils"
		});

		// ---- Optional vendor plugins (settings pack). Compiled in only when the plugin folders exist. ----
		string ProjectPlugins = Path.Combine(ModuleDirectory, "..", "..", "Plugins");
		string EnginePlugins = Path.Combine(EngineDirectory, "Plugins", "Marketplace");
		bool HasPlugin(string Name) =>
			Directory.Exists(Path.Combine(ProjectPlugins, Name)) || Directory.Exists(Path.Combine(EnginePlugins, Name));

		bool bWithDLSS = HasPlugin("DLSS");
		// DLSS 8.x ships Streamline split into StreamlineCore / StreamlineDLSSG / StreamlineReflex (the old "Streamline"
		// folder is only a deprecated wrapper). DLUpscalerLibrary needs the DLSS-G and Reflex blueprint libraries.
		bool bWithStreamline = (HasPlugin("StreamlineDLSSG") && HasPlugin("StreamlineReflex") && HasPlugin("StreamlineCore"));
		bool bWithFSR = HasPlugin("FSR");
		PublicDefinitions.Add("DL_WITH_DLSS=" + (bWithDLSS ? "1" : "0"));
		PublicDefinitions.Add("DL_WITH_STREAMLINE=" + (bWithStreamline ? "1" : "0"));
		PublicDefinitions.Add("DL_WITH_FSR=" + (bWithFSR ? "1" : "0"));
		if (bWithDLSS) { PrivateDependencyModuleNames.Add("DLSSBlueprint"); }
		if (bWithStreamline) { PrivateDependencyModuleNames.AddRange(new string[] { "StreamlineBlueprint", "StreamlineDLSSGBlueprint", "StreamlineReflexBlueprint" }); }

		// ---- Optional Discord Social SDK (online pack). Never on the Server target. ----
		string DiscordModule = null;
		if (Target.Type != TargetType.Server && Target.ProjectFile != null)
		{
			string PluginsDir = Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins");
			foreach (string Name in new string[] { "DiscordSocialSDK", "DiscordPartnerSDK" })
			{
				if (Directory.Exists(Path.Combine(PluginsDir, Name))) { DiscordModule = Name; break; }
			}
		}
		if (DiscordModule != null)
		{
			PrivateDependencyModuleNames.Add(DiscordModule);
			PublicDefinitions.Add("WITH_DISCORD_SDK=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_DISCORD_SDK=0");
		}

		PrivateDependencyModuleNames.AddRange(new string[] { "Glitchless", "HairStrandsCore", "Water" }); // kept from your old Build.cs

		// Online pack: DLEOSSubsystem.cpp reads OSSEOS_BUCKET_ID_ATTRIBUTE_KEY from OnlineSubsystemEOSTypesPublic.h.
		PrivateDependencyModuleNames.Add("OnlineSubsystemEOS");
		// FUniqueNetIdWrapper::ToString (social + online packs) is exported by CoreOnline.
		PrivateDependencyModuleNames.Add("CoreOnline");

		// PerfP1: FShaderPipelineCache (Perf/DLShaderWarmupSubsystem) lives in RenderCore.
		PrivateDependencyModuleNames.Add("RenderCore");

		// R5 g8: loading screens (UI/Loading/DLLoadingSubsystem) use the engine MoviePlayer during map loads.
		PrivateDependencyModuleNames.Add("MoviePlayer");

		// far_views (8 Dec): main menu panorama video (FarView/DLMenuPanorama) plays through the engine media player.
		PrivateDependencyModuleNames.Add("MediaAssets");

		// Navmesh R8: DLNav counts built tiles with Detour (Detour/DetourNavMesh.h).
		PrivateDependencyModuleNames.Add("Navmesh");

		// NEW PACKS (inventory, social, paired ultimate, audio): add their Build.cs.snippet modules here.
	}
}
