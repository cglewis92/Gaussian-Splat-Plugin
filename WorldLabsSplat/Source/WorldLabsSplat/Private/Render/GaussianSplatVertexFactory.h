#pragma once

#include "CoreMinimal.h"
#include "ShaderParameterMacros.h"
#include "VertexFactory.h"
#include "UniformBuffer.h"

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FGaussianSplatVertexFactoryParameters, )
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, PositionBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, ScaleBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float4>, RotationBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float>, OpacityBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float>, SHBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<float3>, NormalBuffer)
	SHADER_PARAMETER_SRV(StructuredBuffer<uint>, SortedIndexBuffer)
	SHADER_PARAMETER(uint32, NumPoints)
	SHADER_PARAMETER(uint32, SHDegree)
	SHADER_PARAMETER(uint32, MaxSHDegree)
	SHADER_PARAMETER(uint32, bHasNormals)
	SHADER_PARAMETER(uint32, bEnableRelighting)
	SHADER_PARAMETER(uint32, RelightDebug)
	SHADER_PARAMETER(float, SplatScale)
	SHADER_PARAMETER(float, OpacityScale)
	SHADER_PARAMETER(float, AmbientScale)
	SHADER_PARAMETER(float, DirectionalScale)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FGaussianSplatVertexFactoryParameters> FGaussianSplatVertexFactoryBufferRef;

class FGaussianSplatVertexFactory : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FGaussianSplatVertexFactory);

public:
	FGaussianSplatVertexFactory(ERHIFeatureLevel::Type InFeatureLevel)
		: FVertexFactory(InFeatureLevel)
	{
	}

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters);
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);

	void SetParameters(const FGaussianSplatVertexFactoryParameters& InParams, FRHICommandListBase& RHICmdList);

	FUniformBufferRHIRef GetUniformBuffer() const { return UniformBuffer; }

private:
	FUniformBufferRHIRef UniformBuffer;
};
