#pragma once

#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

class FWorldLabsSplatGBufferInjectPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FWorldLabsSplatGBufferInjectPS);
	SHADER_USE_PARAMETER_STRUCT(FWorldLabsSplatGBufferInjectPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SplatAlbedoTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SplatAlbedoSampler)
		SHADER_PARAMETER(FVector2f, ViewRectMin)
		SHADER_PARAMETER(FVector2f, InvViewSize)
		SHADER_PARAMETER(float, AmbientResidual)
		SHADER_PARAMETER(float, MinAlpha)
		SHADER_PARAMETER(uint32, DebugMode)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
