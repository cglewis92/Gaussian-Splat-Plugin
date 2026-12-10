#include "GaussianSplatSort.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "ShaderCompilerCore.h"
#include "RHICommandList.h"

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatBuildSortKeysCS, "/Plugin/WorldLabsSplat/GaussianSplatSort.usf", "BuildSortKeysCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FGaussianSplatBitonicSortCS, "/Plugin/WorldLabsSplat/GaussianSplatSort.usf", "BitonicSortCS", SF_Compute);

namespace WorldLabsSplatSort
{
	void DispatchSort(
		FRHICommandList& RHICmdList,
		FRHIShaderResourceView* PositionSRV,
		FRHIUnorderedAccessView* SortKeyUAV,
		FRHIUnorderedAccessView* SortedIndexUAV,
		int32 NumPoints,
		int32 SortCapacity,
		const FVector3f& CameraLocalPos)
	{
		if (NumPoints <= 0 || SortCapacity < NumPoints || !PositionSRV || !SortKeyUAV || !SortedIndexUAV)
		{
			return;
		}

		const uint32 Capacity = static_cast<uint32>(SortCapacity);

		TShaderMapRef<FGaussianSplatBuildSortKeysCS> BuildShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		FGaussianSplatBuildSortKeysCS::FParameters BuildParams;
		BuildParams.PositionBuffer = PositionSRV;
		BuildParams.SortKeys = SortKeyUAV;
		BuildParams.SortedIndices = SortedIndexUAV;
		BuildParams.CameraWorldPosition = CameraLocalPos;
		BuildParams.NumPoints = static_cast<uint32>(NumPoints);
		BuildParams.SortCapacity = Capacity;

		FComputeShaderUtils::Dispatch(
			RHICmdList,
			BuildShader,
			BuildParams,
			FIntVector(FMath::DivideAndRoundUp(static_cast<int32>(Capacity), 256), 1, 1));

		TShaderMapRef<FGaussianSplatBitonicSortCS> SortShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		for (uint32 Stage = 2; Stage <= Capacity; Stage <<= 1)
		{
			for (uint32 Pass = Stage >> 1; Pass > 0; Pass >>= 1)
			{
				FGaussianSplatBitonicSortCS::FParameters SortParams;
				SortParams.SortKeys = SortKeyUAV;
				SortParams.SortedIndices = SortedIndexUAV;
				SortParams.SortCapacity = Capacity;
				SortParams.Stage = Stage;
				SortParams.Pass = Pass;

				FComputeShaderUtils::Dispatch(
					RHICmdList,
					SortShader,
					SortParams,
					FIntVector(FMath::DivideAndRoundUp(static_cast<int32>(Capacity), 256), 1, 1));
			}
		}
	}
}
