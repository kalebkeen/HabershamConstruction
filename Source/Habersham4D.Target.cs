using UnrealBuildTool;

public class Habersham4DTarget : TargetRules
{
	public Habersham4DTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Habersham4D");
	}
}
