#include "GaussianSplatRenderData.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RHIResources.h"
#include "RHIUtilities.h"
#include "RenderUtils.h"
#include "DataDrivenShaderPlatformInfo.h"

void FGaussianSplatRenderData::InitFromCloud(const FGaussianSplatCloud& Cloud)
{
	NumPoints = Cloud.NumPoints;
	SHDegree = Cloud.SHDegree;
	bHasNormals = Cloud.Normals.Num() == Cloud.NumPoints && Cloud.NumPoints > 0;
	LocalBounds = Cloud.LocalBounds;

	StagingPositions = Cloud.Positions;
	StagingScales = Cloud.Scales;
	StagingRotations = Cloud.Rotations;
	StagingOpacities = Cloud.Opacities;
	StagingSH = Cloud.SHCoefficients;
	StagingNormals = Cloud.Normals;

	if (StagingNormals.Num() != NumPoints)
	{
		StagingNormals.SetNum(NumPoints);
		for (int32 i = 0; i < NumPoints; ++i)
		{
			StagingNormals[i] = FVector3f(0, 0, 1);
		}
		bHasNormals = false;
	}

	BeginInitResource(this);
}

void FGaussianSplatRenderData::InitRHI(FRHICommandListBase& RHICmdList)
{
	if (NumPoints <= 0)
	{
		return;
	}

	auto CreateStaticStructured = [&](const void* Data, uint32 BytesPerElement, uint32 NumElements, const TCHAR* DebugName, FBufferRHIRef& OutBuf, FShaderResourceViewRHIRef& OutSRV)
	{
		const uint32 Size = BytesPerElement * NumElements;
		TResourceArray<uint8, VERTEXBUFFER_ALIGNMENT> ResourceArray;
		ResourceArray.SetNumUninitialized(Size);
		FMemory::Memcpy(ResourceArray.GetData(), Data, Size);

		const FRHIBufferCreateDesc CreateDesc =
			FRHIBufferCreateDesc::CreateStructured(DebugName, Size, BytesPerElement)
			.AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::Static)
			.SetInitialState(ERHIAccess::SRVMask)
			.SetInitActionResourceArray(&ResourceArray);

		OutBuf = RHICmdList.CreateBuffer(CreateDesc);
		OutSRV = RHICmdList.CreateShaderResourceView(OutBuf, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(OutBuf));
	};

	CreateStaticStructured(StagingPositions.GetData(), sizeof(FVector3f), NumPoints, TEXT("WL_Positions"), PositionBuffer, PositionSRV);
	CreateStaticStructured(StagingScales.GetData(), sizeof(FVector3f), NumPoints, TEXT("WL_Scales"), ScaleBuffer, ScaleSRV);
	CreateStaticStructured(StagingRotations.GetData(), sizeof(FVector4f), NumPoints, TEXT("WL_Rotations"), RotationBuffer, RotationSRV);
	CreateStaticStructured(StagingOpacities.GetData(), sizeof(float), NumPoints, TEXT("WL_Opacities"), OpacityBuffer, OpacitySRV);
	CreateStaticStructured(StagingNormals.GetData(), sizeof(FVector3f), NumPoints, TEXT("WL_Normals"), NormalBuffer, NormalSRV);

	if (StagingSH.Num() > 0)
	{
		CreateStaticStructured(StagingSH.GetData(), sizeof(float), StagingSH.Num(), TEXT("WL_SH"), SHBuffer, SHSRV);
	}
	else
	{
		float Dummy = 0.0f;
		CreateStaticStructured(&Dummy, sizeof(float), 1, TEXT("WL_SH"), SHBuffer, SHSRV);
	}

	// Sorted indices + sort keys: UAV for GPU bitonic sort, SRV for the vertex factory.
	// Sized to next power of two so bitonic is correct for non-PoT splat counts.
	{
		SortCapacity = 1;
		while (SortCapacity < NumPoints)
		{
			SortCapacity <<= 1;
		}

		TArray<uint32> Identity;
		Identity.SetNum(SortCapacity);
		for (int32 i = 0; i < NumPoints; ++i)
		{
			Identity[i] = static_cast<uint32>(i);
		}
		for (int32 i = NumPoints; i < SortCapacity; ++i)
		{
			Identity[i] = 0;
		}

		const uint32 IndexBytes = static_cast<uint32>(sizeof(uint32) * SortCapacity);
		TResourceArray<uint8, VERTEXBUFFER_ALIGNMENT> IndexArray;
		IndexArray.SetNumUninitialized(IndexBytes);
		FMemory::Memcpy(IndexArray.GetData(), Identity.GetData(), IndexBytes);

		const FRHIBufferCreateDesc IndexDesc =
			FRHIBufferCreateDesc::CreateStructured(TEXT("WL_SortedIndex"), IndexBytes, sizeof(uint32))
			.AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::UnorderedAccess)
			.SetInitialState(ERHIAccess::SRVMask)
			.SetInitActionResourceArray(&IndexArray);

		SortedIndexBuffer = RHICmdList.CreateBuffer(IndexDesc);
		SortedIndexSRV = RHICmdList.CreateShaderResourceView(
			SortedIndexBuffer, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(SortedIndexBuffer));
		SortedIndexUAV = RHICmdList.CreateUnorderedAccessView(
			SortedIndexBuffer, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(SortedIndexBuffer));

		const uint32 KeyBytes = static_cast<uint32>(sizeof(float) * SortCapacity);
		const FRHIBufferCreateDesc KeyDesc =
			FRHIBufferCreateDesc::CreateStructured(TEXT("WL_SortKeys"), KeyBytes, sizeof(float))
			.AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::UnorderedAccess)
			.SetInitialState(ERHIAccess::UAVMask);

		SortKeyBuffer = RHICmdList.CreateBuffer(KeyDesc);
		SortKeyUAV = RHICmdList.CreateUnorderedAccessView(
			SortKeyBuffer, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(SortKeyBuffer));
	}

	StagingPositions.Empty();
	StagingScales.Empty();
	StagingRotations.Empty();
	StagingOpacities.Empty();
	StagingSH.Empty();
	StagingNormals.Empty();
}

void FGaussianSplatRenderData::ReleaseRHI()
{
	PositionSRV.SafeRelease();
	PositionBuffer.SafeRelease();
	ScaleSRV.SafeRelease();
	ScaleBuffer.SafeRelease();
	RotationSRV.SafeRelease();
	RotationBuffer.SafeRelease();
	OpacitySRV.SafeRelease();
	OpacityBuffer.SafeRelease();
	SHSRV.SafeRelease();
	SHBuffer.SafeRelease();
	NormalSRV.SafeRelease();
	NormalBuffer.SafeRelease();
	SortedIndexUAV.SafeRelease();
	SortedIndexSRV.SafeRelease();
	SortedIndexBuffer.SafeRelease();
	SortKeyUAV.SafeRelease();
	SortKeyBuffer.SafeRelease();
	SortCapacity = 0;
}
