#pragma once

#include "CoreMinimal.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

class FGaussianSplatBuildSortKeysCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatBuildSortKeysCS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatBuildSortKeysCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_SRV(StructuredBuffer<float3>, PositionBuffer)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<float>, SortKeys)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint>, SortedIndices)
		SHADER_PARAMETER(FVector3f, CameraWorldPosition)
		SHADER_PARAMETER(uint32, NumPoints)
		SHADER_PARAMETER(uint32, SortCapacity)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FGaussianSplatBitonicSortCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatBitonicSortCS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatBitonicSortCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_UAV(RWStructuredBuffer<float>, SortKeys)
		SHADER_PARAMETER_UAV(RWStructuredBuffer<uint>, SortedIndices)
		SHADER_PARAMETER(uint32, SortCapacity)
		SHADER_PARAMETER(uint32, Stage)
		SHADER_PARAMETER(uint32, Pass)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

namespace WorldLabsSplatSort
{
	/** CameraLocalPos must be in the same space as PositionBuffer (component local).
	 *  SortCapacity must be the power-of-two buffer size (>= NumPoints). */
	void DispatchSort(
		FRHICommandList& RHICmdList,
		FRHIShaderResourceView* PositionSRV,
		FRHIUnorderedAccessView* SortKeyUAV,
		FRHIUnorderedAccessView* SortedIndexUAV,
		int32 NumPoints,
		int32 SortCapacity,
		const FVector3f& CameraLocalPos);
}
