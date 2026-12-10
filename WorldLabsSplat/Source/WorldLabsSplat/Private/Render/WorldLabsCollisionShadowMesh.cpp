#include "WorldLabsCollisionShadowMesh.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "RHICommandList.h"
#include "RHIResources.h"
#include "RHIUtilities.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsCollisionShadow, Log, All);

bool FWorldLabsCollisionShadowMesh::InitFromStaticMesh(UStaticMesh* Mesh)
{
	StagingPositions.Reset();
	StagingIndices.Reset();
	NumVertices = 0;
	NumIndices = 0;
	LocalBounds = FBoxSphereBounds(ForceInit);

	if (!Mesh || !Mesh->GetRenderData() || Mesh->GetRenderData()->LODResources.Num() == 0)
	{
		return false;
	}

	const FStaticMeshLODResources& LOD = Mesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosBuffer = LOD.VertexBuffers.PositionVertexBuffer;
	const FRawStaticIndexBuffer& IdxBuffer = LOD.IndexBuffer;

	const int32 VertCount = static_cast<int32>(PosBuffer.GetNumVertices());
	const int32 IndexCount = IdxBuffer.GetNumIndices();
	if (VertCount <= 0 || IndexCount < 3)
	{
		UE_LOG(LogWorldLabsCollisionShadow, Warning,
			TEXT("Collision shadow mesh '%s' has no LOD0 triangles (verts=%d indices=%d)."),
			*Mesh->GetName(), VertCount, IndexCount);
		return false;
	}

	StagingPositions.SetNumUninitialized(VertCount);
	FBox3f Bounds(ForceInit);
	for (int32 i = 0; i < VertCount; ++i)
	{
		const FVector3f P = PosBuffer.VertexPosition(i);
		StagingPositions[i] = P;
		Bounds += P;
	}

	StagingIndices.Reserve(IndexCount);
	for (int32 i = 0; i + 2 < IndexCount; i += 3)
	{
		const uint32 IA = IdxBuffer.GetIndex(i);
		const uint32 IB = IdxBuffer.GetIndex(i + 1);
		const uint32 IC = IdxBuffer.GetIndex(i + 2);
		if (IA >= static_cast<uint32>(VertCount)
			|| IB >= static_cast<uint32>(VertCount)
			|| IC >= static_cast<uint32>(VertCount))
		{
			continue;
		}
		const FVector3f A = StagingPositions[IA];
		const FVector3f B = StagingPositions[IB];
		const FVector3f C = StagingPositions[IC];
		if (FVector3f::CrossProduct(B - A, C - A).SizeSquared() < 1.0e-12f)
		{
			continue;
		}
		StagingIndices.Add(IA);
		StagingIndices.Add(IB);
		StagingIndices.Add(IC);
	}

	if (StagingIndices.Num() < 3)
	{
		StagingPositions.Reset();
		return false;
	}

	LocalBounds = FBoxSphereBounds(FBox(FVector(Bounds.Min), FVector(Bounds.Max)));
	UE_LOG(LogWorldLabsCollisionShadow, Log,
		TEXT("Collision shadow mesh '%s': verts=%d tris=%d radius=%.1fcm"),
		*Mesh->GetName(), VertCount, StagingIndices.Num() / 3, LocalBounds.SphereRadius);
	return true;
}

void FWorldLabsCollisionShadowMesh::InitRHI(FRHICommandListBase& RHICmdList)
{
	NumVertices = 0;
	NumIndices = 0;
	if (StagingPositions.Num() == 0 || StagingIndices.Num() < 3)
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

	CreateStaticStructured(
		StagingPositions.GetData(), sizeof(FVector3f), StagingPositions.Num(),
		TEXT("WL_CollisionShadowPos"), PositionBuffer, PositionSRV);
	CreateStaticStructured(
		StagingIndices.GetData(), sizeof(uint32), StagingIndices.Num(),
		TEXT("WL_CollisionShadowIdx"), IndexBuffer, IndexSRV);

	NumVertices = static_cast<uint32>(StagingPositions.Num());
	NumIndices = static_cast<uint32>(StagingIndices.Num());

	StagingPositions.Empty();
	StagingIndices.Empty();
}

void FWorldLabsCollisionShadowMesh::ReleaseRHI()
{
	PositionSRV.SafeRelease();
	PositionBuffer.SafeRelease();
	IndexSRV.SafeRelease();
	IndexBuffer.SafeRelease();
	NumVertices = 0;
	NumIndices = 0;
}
