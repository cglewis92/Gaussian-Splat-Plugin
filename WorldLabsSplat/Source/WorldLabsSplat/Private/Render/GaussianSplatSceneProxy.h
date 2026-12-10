#pragma once

#include "PrimitiveSceneProxy.h"
#include "GaussianSplatRenderData.h"
#include "GaussianSplatVertexFactory.h"
#include "WorldLabsCollisionShadowMesh.h"

class UGaussianSplatComponent;

/** Shared quad index buffer for splat billboards. */
FIndexBuffer* GetGaussianSplatQuadIndexBuffer();

class FGaussianSplatSceneProxy : public FPrimitiveSceneProxy
{
public:
	FGaussianSplatSceneProxy(UGaussianSplatComponent* InComponent);
	virtual ~FGaussianSplatSceneProxy();

	virtual SIZE_T GetTypeHash() const override;
	virtual void GetDynamicMeshElements(
		const TArray<const FSceneView*>& Views,
		const FSceneViewFamily& ViewFamily,
		uint32 VisibilityMap,
		FMeshElementCollector& Collector) const override;
	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override;
	virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }
	virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override;
	virtual void DestroyRenderThreadResources() override;

private:
	void UpdateVertexFactoryParameters(FRHICommandListBase& RHICmdList) const;

	FGaussianSplatRenderData* RenderData = nullptr;
	FGaussianSplatVertexFactory* VertexFactory = nullptr;
	UMaterialInterface* Material = nullptr;
	FMaterialRelevance MaterialRelevance;
	float SplatScale = 1.0f;
	float OpacityScale = 1.0f;
	float AmbientScale = 1.0f;
	float DirectionalScale = 1.0f;
	float LocalLightScale = 1.0f;
	float AmbientResidual = 0.0f;
	bool bEnableRelighting = false;
	bool bDeferredRelighting = false;
	bool bAntialiased = false;
	int32 MaxSHDegree = 3;
	int32 NumPoints = 0;

	TUniquePtr<FWorldLabsCollisionShadowMesh> CollisionShadow;
	FMatrix CollisionRelativeToSplat = FMatrix::Identity;
	bool bUseMeshShadows = true;

	/** Last camera used for GPU sort — skip resort when nearly stationary. */
	mutable FVector3f LastSortCameraLocal = FVector3f(TNumericLimits<float>::Max());
	mutable FVector3f LastSortCameraFwdLocal = FVector3f(0, 0, 1);
	mutable bool bHasSortCamera = false;
};
