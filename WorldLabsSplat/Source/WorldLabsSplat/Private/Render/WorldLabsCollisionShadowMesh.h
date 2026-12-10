#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RHIResources.h"
#include "RenderResource.h"

class UStaticMesh;

/**
 * GPU copy of collision-mesh LOD0 (positions + indices) for custom light-space
 * shadow maps. The splat composite cannot receive Unreal VSM/Lumen shadows, so
 * we rasterize this mesh from each light and sample it in the relight shader.
 */
class FWorldLabsCollisionShadowMesh : public FRenderResource
{
public:
	bool InitFromStaticMesh(UStaticMesh* Mesh);

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;

	bool IsEmpty() const { return StagingIndices.Num() < 3 && NumIndices < 3; }

	FBufferRHIRef PositionBuffer;
	FShaderResourceViewRHIRef PositionSRV;
	FBufferRHIRef IndexBuffer;
	FShaderResourceViewRHIRef IndexSRV;
	uint32 NumVertices = 0;
	uint32 NumIndices = 0;
	FBoxSphereBounds LocalBounds = FBoxSphereBounds(ForceInit);

private:
	TArray<FVector3f> StagingPositions;
	TArray<uint32> StagingIndices;
};
