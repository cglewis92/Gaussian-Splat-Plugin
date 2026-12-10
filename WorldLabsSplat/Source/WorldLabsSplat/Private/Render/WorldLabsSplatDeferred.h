#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RHIResources.h"
#include "SceneViewExtension.h"
#include "RenderGraphDefinitions.h"
#include "ScreenPass.h"
#include "Math/BoxSphereBounds.h"

/** Per-frame render-thread registration of a splat proxy for composite / deferred inject. */
struct FWorldLabsSplatDeferredDraw
{
	FRHIShaderResourceView* PositionSRV = nullptr;
	FRHIShaderResourceView* ScaleSRV = nullptr;
	FRHIShaderResourceView* RotationSRV = nullptr;
	FRHIShaderResourceView* OpacitySRV = nullptr;
	FRHIShaderResourceView* SHSRV = nullptr;
	FRHIShaderResourceView* NormalSRV = nullptr;
	FRHIShaderResourceView* SortedIndexSRV = nullptr;
	FRHIUniformBuffer* SplatVFUB = nullptr;
	FMatrix44f LocalToWorld = FMatrix44f::Identity;
	int32 NumPoints = 0;
	uint32 SHDegree = 3;
	float SplatScale = 1.0f;
	float OpacityScale = 1.0f;
	float AmbientResidual = 0.0f;
	float AmbientScale = 1.0f;
	float DirectionalScale = 1.5f;
	float LocalLightScale = 1.0f;
	bool bDeferredInject = false;
	/** Forward composite scene relight (Substrate-safe). Mutually exclusive with inject. */
	bool bSceneRelight = false;
	/** 0 = full view-dependent SH (Marble baked), 1 = SH0 albedo for deferred inject. */
	uint32 AlbedoMode = 0;
	bool bHasNormals = false;
	/** Mip-splat opacity compensation (SPZ antialiased flag). Off = solid classic 3DGS. */
	bool bAntialiased = false;
	/** Collision mesh GPU buffers for light-space shadow maps (forward relight). */
	FRHIShaderResourceView* CollisionPositionSRV = nullptr;
	FRHIShaderResourceView* CollisionIndexSRV = nullptr;
	uint32 CollisionNumIndices = 0;
	FMatrix44f CollisionLocalToWorld = FMatrix44f::Identity;
	FBoxSphereBounds CollisionLocalBounds = FBoxSphereBounds(ForceInit);
	bool bUseMeshShadows = false;
};

/**
 * Classic GBuffer inject (Emissive/A/B/C MRTs) is incompatible with Substrate material-buffer MRTs.
 * Returns false when r.Substrate is on so callers fall back to Marble after-tonemap composite.
 */
bool WorldLabsCanDeferredGBufferInject();

class FWorldLabsSplatDeferredRegistry
{
public:
	static FWorldLabsSplatDeferredRegistry& Get();

	void RegisterExtension();
	void UnregisterExtension();

	void BeginFrame_RenderThread();
	void AddDraw_RenderThread(const FWorldLabsSplatDeferredDraw& Draw);
	/** Returns this frame's draws only; clears stale entries if no proxy submitted. */
	const TArray<FWorldLabsSplatDeferredDraw>& GetDraws_RenderThread();

	float GetAmbientResidual() const { return AmbientResidual; }
	void SetAmbientResidual(float V) { AmbientResidual = V; }

private:
	TSharedPtr<class FWorldLabsSplatViewExtension, ESPMode::ThreadSafe> ViewExtension;
	TArray<FWorldLabsSplatDeferredDraw> Draws;
	uint32 DrawsFrameNumber = 0;
	float AmbientResidual = 0.0f;
};

class FWorldLabsSplatViewExtension : public FSceneViewExtensionBase
{
public:
	FWorldLabsSplatViewExtension(const FAutoRegister& AutoRegister);

	virtual void PreRenderBasePass_RenderThread(FRDGBuilder& GraphBuilder, bool bDepthBufferIsPopulated) override;
	virtual void PostRenderBasePassDeferred_RenderThread(
		FRDGBuilder& GraphBuilder,
		FSceneView& InView,
		const FRenderTargetBindingSlots& RenderTargets,
		TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures) override;
	virtual void PrePostProcessPass_RenderThread(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FPostProcessingInputs& Inputs) override;
	virtual void SubscribeToPostProcessingPass(
		EPostProcessingPass Pass,
		const FSceneView& InView,
		FPostProcessingPassDelegateArray& InOutPassCallbacks,
		bool bIsPassEnabled) override;

	TMap<uint32, FRDGTextureRef> ViewAlbedoTextures;

private:
	/** Composite after TSR/TAA (MotionBlur slot) so temporal AA cannot swim splat pixels. */
	FScreenPassTexture CompositeAfterTemporalAA_RenderThread(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		const FPostProcessMaterialInputs& Inputs);
};
