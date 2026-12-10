using UnrealBuildTool;

// Dedicated server build. The owner hosts all sessions from their own PC (or a spare PC).
// Building this target needs a source-built engine; the launcher engine can't build servers.
public class DeathlessLandsServerTarget : TargetRules
{
	public DeathlessLandsServerTarget(TargetInfo Target) : base(Target)
	{
		CustomConfig = "Server"; // online pack: server-only EOS secrets
		Type = TargetType.Server;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("DeathlessLands");
	}
}
