#include "WorldLabsSplatModule.h"
#include "Interfaces/IPluginManager.h"
#include "ShaderCore.h"
#include "Misc/Paths.h"
#include "Misc/CoreDelegates.h"
#include "WorldLabsSplatDeferred.h"

#define LOCTEXT_NAMESPACE "FWorldLabsSplatModule"

void FWorldLabsSplatModule::StartupModule()
{
	const FString PluginShaderDir = FPaths::Combine(
		IPluginManager::Get().FindPlugin(TEXT("WorldLabsSplat"))->GetBaseDir(),
		TEXT("Shaders"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/WorldLabsSplat"), PluginShaderDir);

	// SceneViewExtensions require GEngine — registering during plugin load ensures and can crash.
	PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
	{
		FWorldLabsSplatDeferredRegistry::Get().RegisterExtension();
	});
}

void FWorldLabsSplatModule::ShutdownModule()
{
	if (PostEngineInitHandle.IsValid())
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
		PostEngineInitHandle.Reset();
	}
	FWorldLabsSplatDeferredRegistry::Get().UnregisterExtension();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FWorldLabsSplatModule, WorldLabsSplat)
