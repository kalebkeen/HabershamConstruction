using UnrealBuildTool;

public class Habersham4DEditorTarget : TargetRules
{
	public Habersham4DEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Habersham4D");
	}
}
