#include "GaussianSplatAsset.h"
#include "GaussianSplatRenderData.h"
#include "MarbleTransform.h"
#include "RenderingThread.h"

UGaussianSplatAsset::~UGaussianSplatAsset()
{
	ReleaseResources();
}

void UGaussianSplatAsset::RebuildBounds()
{
	WorldLabs::RebuildSplatLocalBounds(Cloud, 3.0f);
}

void UGaussianSplatAsset::InitResources()
{
	ReleaseResources();
	if (Cloud.NumPoints <= 0)
	{
		return;
	}

	RebuildBounds();
	RenderData = new FGaussianSplatRenderData();
	RenderData->InitFromCloud(Cloud);
	// Ensure GPU buffers exist before any scene proxy reads SRVs.
	FlushRenderingCommands();
}

void UGaussianSplatAsset::ReleaseResources()
{
	if (RenderData)
	{
		BeginReleaseResource(RenderData);
		FlushRenderingCommands();
		delete RenderData;
		RenderData = nullptr;
	}
}

void UGaussianSplatAsset::BeginDestroy()
{
	ReleaseResources();
	Super::BeginDestroy();
}

void UGaussianSplatAsset::PostLoad()
{
	Super::PostLoad();
	if (Cloud.NumPoints > 0)
	{
		InitResources();
	}
}

#if WITH_EDITOR
void UGaussianSplatAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	InitResources();
}
#endif
