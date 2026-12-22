using UnrealBuildTool;

public class Habersham4D : ModuleRules
{
	public Habersham4D(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Each .cpp builds on its own: several files share helper names (Str, G, Half)
		// that clash when Unreal merges them into one unity file.
		bUseUnity = false;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new string[] {
			"RHI", "RenderCore", "Core", "CoreUObject", "Engine", "InputCore", "Json",
			"ProceduralMeshComponent", "MeshDescription", "StaticMeshDescription",
			"Slate", "SlateCore", "AppFramework", "ImageCore", "ImageWrapper", "ApplicationCore", "Niagara"
		});
	}
}
