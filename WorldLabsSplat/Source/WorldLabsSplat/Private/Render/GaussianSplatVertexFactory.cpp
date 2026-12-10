#include "GaussianSplatVertexFactory.h"
#include "MeshMaterialShader.h"
#include "MaterialDomain.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "MeshDrawShaderBindings.h"
#include "RHIStaticStates.h"
#include "RenderResource.h"
#include "RHI.h"
#include "RHICommandList.h"

IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FGaussianSplatVertexFactoryParameters, "GaussianSplatVF");

class FGaussianSplatQuadVertexBuffer : public FVertexBuffer
{
public:
	virtual void InitRHI(FRHICommandListBase& RHICmdList) override
	{
		TResourceArray<FVector3f, VERTEXBUFFER_ALIGNMENT> Verts;
		Verts.SetNumUninitialized(4);
		// Triangle list corners: LL, LR, UL, UR
		Verts[0] = FVector3f(-1, -1, 0);
		Verts[1] = FVector3f(1, -1, 0);
		Verts[2] = FVector3f(-1, 1, 0);
		Verts[3] = FVector3f(1, 1, 0);

		const uint32 Size = sizeof(FVector3f) * 4;
		const FRHIBufferCreateDesc CreateDesc =
			FRHIBufferCreateDesc::CreateVertex(TEXT("GaussianSplatQuadVB"), Size)
			.AddUsage(EBufferUsageFlags::Static | EBufferUsageFlags::VertexBuffer)
			.SetInitialState(ERHIAccess::VertexOrIndexBuffer)
			.SetInitActionResourceArray(&Verts);

		VertexBufferRHI = RHICmdList.CreateBuffer(CreateDesc);
	}
};

class FGaussianSplatQuadIndexBuffer : public FIndexBuffer
{
public:
	virtual void InitRHI(FRHICommandListBase& RHICmdList) override
	{
		TResourceArray<uint16, INDEXBUFFER_ALIGNMENT> Indices;
		Indices.Add(0);
		Indices.Add(1);
		Indices.Add(2);
		Indices.Add(1);
		Indices.Add(3);
		Indices.Add(2);

		const uint32 Size = Indices.Num() * sizeof(uint16);
		const FRHIBufferCreateDesc CreateDesc =
			FRHIBufferCreateDesc::CreateIndex(TEXT("GaussianSplatQuadIB"), Size, sizeof(uint16))
			.AddUsage(EBufferUsageFlags::Static | EBufferUsageFlags::IndexBuffer)
			.SetInitialState(ERHIAccess::VertexOrIndexBuffer)
			.SetInitActionResourceArray(&Indices);

		IndexBufferRHI = RHICmdList.CreateBuffer(CreateDesc);
	}
};

TGlobalResource<FGaussianSplatQuadVertexBuffer> GGaussianSplatQuadVertexBuffer;
TGlobalResource<FGaussianSplatQuadIndexBuffer> GGaussianSplatQuadIndexBuffer;

FIndexBuffer* GetGaussianSplatQuadIndexBuffer()
{
	return &GGaussianSplatQuadIndexBuffer;
}

class FGaussianSplatVertexFactoryShaderParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FGaussianSplatVertexFactoryShaderParameters, NonVirtual);

public:
	void Bind(const FShaderParameterMap& ParameterMap)
	{
	}

	void GetElementShaderBindings(
		const FSceneInterface* Scene,
		const FSceneView* View,
		const FMeshMaterialShader* Shader,
		const EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel,
		const FVertexFactory* InVertexFactory,
		const FMeshBatchElement& BatchElement,
		FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		const FGaussianSplatVertexFactory* Factory = static_cast<const FGaussianSplatVertexFactory*>(InVertexFactory);
		FRHIUniformBuffer* UB = Factory->GetUniformBuffer();
		if (UB)
		{
			ShaderBindings.Add(Shader->GetUniformBufferParameter<FGaussianSplatVertexFactoryParameters>(), UB);
		}
	}
};

IMPLEMENT_TYPE_LAYOUT(FGaussianSplatVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FGaussianSplatVertexFactory, SF_Vertex, FGaussianSplatVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FGaussianSplatVertexFactory, SF_Pixel, FGaussianSplatVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(
	FGaussianSplatVertexFactory,
	"/Plugin/WorldLabsSplat/GaussianSplatVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials);

void FGaussianSplatVertexFactory::InitRHI(FRHICommandListBase& RHICmdList)
{
	FVertexFactory::InitRHI(RHICmdList);

	if (!GGaussianSplatQuadVertexBuffer.IsInitialized())
	{
		GGaussianSplatQuadVertexBuffer.InitResource(RHICmdList);
	}
	if (!GGaussianSplatQuadIndexBuffer.IsInitialized())
	{
		GGaussianSplatQuadIndexBuffer.InitResource(RHICmdList);
	}

	FVertexStream Stream;
	Stream.VertexBuffer = &GGaussianSplatQuadVertexBuffer;
	Stream.Offset = 0;
	Stream.Stride = sizeof(FVector3f);
	Streams.Add(Stream);

	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, sizeof(FVector3f), false));
	InitDeclaration(Elements);
}

void FGaussianSplatVertexFactory::ReleaseRHI()
{
	UniformBuffer.SafeRelease();
	FVertexFactory::ReleaseRHI();
}

bool FGaussianSplatVertexFactory::ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters)
{
	// Keep permutations narrow: only materials we intentionally draw with.
	// User overrides must enable "Used with Niagara Sprites" (and sample Vertex Color for SH).
	const bool bAllowedMaterial =
		Parameters.MaterialParameters.bIsDefaultMaterial
		|| Parameters.MaterialParameters.bIsSpecialEngineMaterial
		|| Parameters.MaterialParameters.bIsUsedWithNiagaraSprites;

	return bAllowedMaterial
		&& Parameters.MaterialParameters.MaterialDomain == MD_Surface
		&& IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
}

void FGaussianSplatVertexFactory::ModifyCompilationEnvironment(
	const FVertexFactoryShaderPermutationParameters& Parameters,
	FShaderCompilerEnvironment& OutEnvironment)
{
	OutEnvironment.SetDefine(TEXT("WORLD_LABS_GAUSSIAN_SPLAT"), 1);
	// Bump to force material shader DDC invalidation when splat VF math changes.
	OutEnvironment.SetDefine(TEXT("WORLD_LABS_SPLAT_SHADER_REV"), 5);
	OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_SPEEDTREE_WIND"), 0);
}

void FGaussianSplatVertexFactory::SetParameters(const FGaussianSplatVertexFactoryParameters& InParams, FRHICommandListBase& RHICmdList)
{
	UniformBuffer = FGaussianSplatVertexFactoryBufferRef::CreateUniformBufferImmediate(InParams, UniformBuffer_MultiFrame);
}
