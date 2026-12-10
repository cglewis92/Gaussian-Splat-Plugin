using UnrealBuildTool;
using System.IO;

public class WorldLabsSplat : ModuleRules
{
	public WorldLabsSplat(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		bEnableExceptions = true;
		CppStandard = CppStandardVersion.Cpp20;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"RenderCore",
			"RHI",
			"Renderer",
			"Projects"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore"
		});

		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public"));
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "Render"));
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "Import"));
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "Relight"));
		// FPostProcessingInputs lives under Renderer/Internal.
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Source", "Runtime", "Renderer", "Internal"));
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Source", "Runtime", "Renderer", "Private"));

		string PluginRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", ".."));
		string SpzSrc = Path.Combine(PluginRoot, "ThirdParty", "spz", "src", "cc");
		string ZstdLib = Path.Combine(PluginRoot, "ThirdParty", "zstd", "lib");

		PublicIncludePaths.Add(SpzSrc);
		PrivateIncludePaths.Add(SpzSrc);
		PrivateIncludePaths.Add(ZstdLib);
		PrivateIncludePaths.Add(Path.Combine(PluginRoot, "ThirdParty", "zstd", "build", "single_file_libs"));
		PrivateIncludePaths.Add(Path.Combine(ZstdLib, "common"));
		PrivateIncludePaths.Add(Path.Combine(ZstdLib, "decompress"));

		PrivateDefinitions.Add("WORLD_LABS_WITH_SPZ=1");
		PrivateDefinitions.Add("ZSTD_DISABLE_ASM=1");
		PrivateDefinitions.Add("WORLDLABS_MESH_LIGHTING=1");

		AddEngineThirdPartyPrivateStaticDependencies(Target, "zlib");
	}
}
