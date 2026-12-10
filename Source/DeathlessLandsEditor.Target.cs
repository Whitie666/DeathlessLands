using UnrealBuildTool;

public class DeathlessLandsEditorTarget : TargetRules
{
	public DeathlessLandsEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("DeathlessLands");
		ExtraModuleNames.Add("DeathlessLandsEditor");
	}
}
