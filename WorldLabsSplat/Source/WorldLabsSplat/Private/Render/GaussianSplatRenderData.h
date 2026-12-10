#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RHIResources.h"
#include "RenderResource.h"
#include "GaussianSplatAsset.h"

/** GPU buffers for one splat asset. Owned by UGaussianSplatAsset. */
class FGaussianSplatRenderData : public FRenderResource
{
public:
	FGaussianSplatRenderData() = default;

	void InitFromCloud(const FGaussianSplatCloud& Cloud);
	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;

	int32 NumPoints = 0;
	/** Power-of-two capacity for bitonic sort buffers (>= NumPoints). */
	int32 SortCapacity = 0;
	int32 SHDegree = 0;
	bool bHasNormals = false;

	FBufferRHIRef PositionBuffer;
	FShaderResourceViewRHIRef PositionSRV;

	FBufferRHIRef ScaleBuffer;
	FShaderResourceViewRHIRef ScaleSRV;

	FBufferRHIRef RotationBuffer;
	FShaderResourceViewRHIRef RotationSRV;

	FBufferRHIRef OpacityBuffer;
	FShaderResourceViewRHIRef OpacitySRV;

	FBufferRHIRef SHBuffer;
	FShaderResourceViewRHIRef SHSRV;

	FBufferRHIRef NormalBuffer;
	FShaderResourceViewRHIRef NormalSRV;

	/** Sorted instance index buffer updated each frame by the scene proxy. */
	FBufferRHIRef SortedIndexBuffer;
	FUnorderedAccessViewRHIRef SortedIndexUAV;
	FShaderResourceViewRHIRef SortedIndexSRV;

	FBufferRHIRef SortKeyBuffer;
	FUnorderedAccessViewRHIRef SortKeyUAV;

	FBoxSphereBounds LocalBounds = FBoxSphereBounds(ForceInit);

private:
	TArray<FVector3f> StagingPositions;
	TArray<FVector3f> StagingScales;
	TArray<FVector4f> StagingRotations;
	TArray<float> StagingOpacities;
	TArray<float> StagingSH;
	TArray<FVector3f> StagingNormals;
};
