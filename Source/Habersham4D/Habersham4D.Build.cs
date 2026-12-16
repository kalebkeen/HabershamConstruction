using UnrealBuildTool;

public class Habersham4D : ModuleRules
{
	public Habersham4D(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "Json",
			"ProceduralMeshComponent", "MeshDescription", "StaticMeshDescription",
			"Slate", "SlateCore", "ImageCore", "ApplicationCore", "Niagara"
		});
	}
}
