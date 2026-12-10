using UnrealBuildTool;

public class DeathlessLandsTarget : TargetRules
{
	public DeathlessLandsTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("DeathlessLands");
	}
}
