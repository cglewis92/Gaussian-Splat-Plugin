using UnrealBuildTool;

public class WorldLabsSplatEditor : ModuleRules
{
	public WorldLabsSplatEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"WorldLabsSplat"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"EditorStyle",
			"ToolMenus",
			"AssetTools",
			"AssetRegistry",
			"ContentBrowser",
			"Json",
			"JsonUtilities",
			"Kismet",
			"KismetCompiler",
			"BlueprintGraph",
			"RenderCore",
			"RHI",
			"MeshDescription",
			"StaticMeshDescription"
		});
	}
}
