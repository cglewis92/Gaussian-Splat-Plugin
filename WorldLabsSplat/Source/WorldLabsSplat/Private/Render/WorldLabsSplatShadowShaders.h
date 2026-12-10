#pragma once

#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

BEGIN_SHADER_PARAMETER_STRUCT(FWorldLabsSplatShadowPassParameters, )
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, CollisionPositionBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<uint>, CollisionIndexBuffer)
	SHADER_PARAMETER(FMatrix44f, LocalToWorld)
	SHADER_PARAMETER(FMatrix44f, WorldToClip)
	SHADER_PARAMETER(FVector3f, LightWorldPos)
	SHADER_PARAMETER(float, LightInvRadius)
	SHADER_PARAMETER(uint32, ShadowDepthMode)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FWorldLabsSplatShadowVS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FWorldLabsSplatShadowVS);
	SHADER_USE_PARAMETER_STRUCT(FWorldLabsSplatShadowVS, FGlobalShader);

	using FParameters = FWorldLabsSplatShadowPassParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FWorldLabsSplatShadowPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FWorldLabsSplatShadowPS);
	SHADER_USE_PARAMETER_STRUCT(FWorldLabsSplatShadowPS, FGlobalShader);

	using FParameters = FWorldLabsSplatShadowPassParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
