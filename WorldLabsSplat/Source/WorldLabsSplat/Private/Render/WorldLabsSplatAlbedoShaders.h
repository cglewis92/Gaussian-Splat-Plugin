#pragma once

#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

/** Max local lights evaluated in the forward composite relight path. */
#ifndef WORLDLABS_MAX_LOCAL_LIGHTS
#define WORLDLABS_MAX_LOCAL_LIGHTS 16
#endif

/** Local lights that receive collision-mesh cube shadows (atlas cost is 6 slices each). */
#ifndef WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS
#define WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS 4
#endif

#define WORLDLABS_SHADOW_CUBE_FACES 6
#define WORLDLABS_SHADOW_ATLAS_SLICES (1 + WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS * WORLDLABS_SHADOW_CUBE_FACES)

/** Combined VS+PS parameters so RDG tracks structured-buffer SRVs used by the albedo draw. */
BEGIN_SHADER_PARAMETER_STRUCT(FWorldLabsSplatAlbedoPassParameters, )
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, PositionBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, ScaleBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float4>, RotationBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float>, OpacityBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float>, SHBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, NormalBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<uint>, SortedIndexBuffer)
	SHADER_PARAMETER(uint32, NumPoints)
	SHADER_PARAMETER(uint32, SHDegree)
	SHADER_PARAMETER(float, SplatScale)
	SHADER_PARAMETER(float, OpacityScale)
	SHADER_PARAMETER(FMatrix44f, LocalToWorld)
	SHADER_PARAMETER(FMatrix44f, TranslatedWorldToClip)
	SHADER_PARAMETER(FMatrix44f, TranslatedWorldToView)
	SHADER_PARAMETER(FMatrix44f, ClipToTranslatedWorld)
	SHADER_PARAMETER(FVector3f, PreViewTranslation)
	SHADER_PARAMETER(FVector3f, TranslatedWorldCameraOrigin)
	SHADER_PARAMETER(FVector3f, ViewRight)
	SHADER_PARAMETER(FVector3f, ViewUp)
	SHADER_PARAMETER(FVector2f, ViewSize)
	SHADER_PARAMETER(FVector2f, FocalLength)
	SHADER_PARAMETER(float, Kernel2DSize)
	SHADER_PARAMETER(float, MinPixelRadius)
	SHADER_PARAMETER(float, CoverageBoost)
	SHADER_PARAMETER(float, MaxAnisotropy)
	SHADER_PARAMETER(uint32, Antialiased)
	SHADER_PARAMETER(uint32, UseJacobian)
	SHADER_PARAMETER(uint32, PremultiplyAlpha)
	/** 0 = full view-dependent SH (Marble), 1 = SH0 only (GBuffer inject albedo). */
	SHADER_PARAMETER(uint32, AlbedoMode)
	/** 1 = forward scene relight (SH0 × lights + AmbientResidual). */
	SHADER_PARAMETER(uint32, RelightMode)
	SHADER_PARAMETER(uint32, bHasNormals)
	SHADER_PARAMETER(float, AmbientResidual)
	SHADER_PARAMETER(float, AmbientScale)
	SHADER_PARAMETER(float, DirectionalScale)
	SHADER_PARAMETER(float, LocalLightScale)
	SHADER_PARAMETER(float, LightExposure)
	SHADER_PARAMETER(FVector3f, DirectionalLightDirection)
	SHADER_PARAMETER(FVector3f, DirectionalLightColor)
	SHADER_PARAMETER(FVector3f, SkyLightColor)
	SHADER_PARAMETER(uint32, NumLocalLights)
	SHADER_PARAMETER_ARRAY(FVector4f, LocalLightPosInvRadius, [WORLDLABS_MAX_LOCAL_LIGHTS])
	SHADER_PARAMETER_ARRAY(FVector4f, LocalLightColorFalloff, [WORLDLABS_MAX_LOCAL_LIGHTS])
	SHADER_PARAMETER_ARRAY(FVector4f, LocalLightSpotData, [WORLDLABS_MAX_LOCAL_LIGHTS])
	SHADER_PARAMETER_ARRAY(FVector4f, LocalLightRectData, [WORLDLABS_MAX_LOCAL_LIGHTS])
	/** Collision-mesh shadow atlas: slice 0 = directional, then 6 faces per local light. */
	SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, MeshShadowAtlas)
	SHADER_PARAMETER_SAMPLER(SamplerState, MeshShadowSampler)
	SHADER_PARAMETER(uint32, MeshShadowsEnabled)
	SHADER_PARAMETER(uint32, NumLocalShadowLights)
	SHADER_PARAMETER(float, ShadowBiasCm)
	SHADER_PARAMETER(float, ShadowNormalBiasCm)
	SHADER_PARAMETER(float, ShadowTexelSize)
	SHADER_PARAMETER(FMatrix44f, DirWorldToClip)
	SHADER_PARAMETER_ARRAY(FMatrix44f, LocalFaceWorldToClip, [WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS * WORLDLABS_SHADOW_CUBE_FACES])
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D, MeshLightingTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, MeshLightingSampler)
	SHADER_PARAMETER(uint32, MeshLightingMode)
	SHADER_PARAMETER(FVector2f, LightingViewRectMin)
	SHADER_PARAMETER(FVector2f, LightingInvViewSize)
	SHADER_PARAMETER(FVector3f, MeshAlbedo)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FWorldLabsSplatAlbedoVS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FWorldLabsSplatAlbedoVS);
	SHADER_USE_PARAMETER_STRUCT(FWorldLabsSplatAlbedoVS, FGlobalShader);

	using FParameters = FWorldLabsSplatAlbedoPassParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FWorldLabsSplatAlbedoPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FWorldLabsSplatAlbedoPS);
	SHADER_USE_PARAMETER_STRUCT(FWorldLabsSplatAlbedoPS, FGlobalShader);

	using FParameters = FWorldLabsSplatAlbedoPassParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
