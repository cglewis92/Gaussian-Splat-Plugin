#include "MeshNormalTransfer.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "Async/ParallelFor.h"
#include "Math/Box.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsNormals, Log, All);

namespace WorldLabs
{
	namespace
	{
		struct FTri
		{
			FVector3f A, B, C;
			FVector3f NA, NB, NC;
			FVector3f FaceNormal;
			FVector3f Centroid;
			FBox3f Bounds;
		};

		static FVector3f ClosestPointOnTriangle(const FVector3f& P, const FTri& Tri, float& OutU, float& OutV, float& OutW)
		{
			const FVector3f AB = Tri.B - Tri.A;
			const FVector3f AC = Tri.C - Tri.A;
			const FVector3f AP = P - Tri.A;

			const float D1 = FVector3f::DotProduct(AB, AP);
			const float D2 = FVector3f::DotProduct(AC, AP);
			if (D1 <= 0.0f && D2 <= 0.0f)
			{
				OutU = 1.0f;
				OutV = 0.0f;
				OutW = 0.0f;
				return Tri.A;
			}

			const FVector3f BP = P - Tri.B;
			const float D3 = FVector3f::DotProduct(AB, BP);
			const float D4 = FVector3f::DotProduct(AC, BP);
			if (D3 >= 0.0f && D4 <= D3)
			{
				OutU = 0.0f;
				OutV = 1.0f;
				OutW = 0.0f;
				return Tri.B;
			}

			const float VC = D1 * D4 - D3 * D2;
			if (VC <= 0.0f && D1 >= 0.0f && D3 <= 0.0f)
			{
				const float V = D1 / (D1 - D3);
				OutU = 1.0f - V;
				OutV = V;
				OutW = 0.0f;
				return Tri.A + V * AB;
			}

			const FVector3f CP = P - Tri.C;
			const float D5 = FVector3f::DotProduct(AB, CP);
			const float D6 = FVector3f::DotProduct(AC, CP);
			if (D6 >= 0.0f && D5 <= D6)
			{
				OutU = 0.0f;
				OutV = 0.0f;
				OutW = 1.0f;
				return Tri.C;
			}

			const float VB = D5 * D2 - D1 * D6;
			if (VB <= 0.0f && D2 >= 0.0f && D6 <= 0.0f)
			{
				const float W = D2 / (D2 - D6);
				OutU = 1.0f - W;
				OutV = 0.0f;
				OutW = W;
				return Tri.A + W * AC;
			}

			const float VA = D3 * D6 - D5 * D4;
			if (VA <= 0.0f && (D4 - D3) >= 0.0f && (D5 - D6) >= 0.0f)
			{
				const float W = (D4 - D3) / ((D4 - D3) + (D5 - D6));
				OutU = 0.0f;
				OutV = 1.0f - W;
				OutW = W;
				return Tri.B + W * (Tri.C - Tri.B);
			}

			const float Denom = 1.0f / (VA + VB + VC);
			const float V = VB * Denom;
			const float W = VC * Denom;
			OutU = 1.0f - V - W;
			OutV = V;
			OutW = W;
			return Tri.A + AB * V + AC * W;
		}

		struct FSpatialGrid
		{
			FVector3f Origin = FVector3f::ZeroVector;
			float InvCellSize = 1.0f;
			TMap<FIntVector, TArray<int32>> Cells;

			FIntVector CellOf(const FVector3f& P) const
			{
				const FVector3f R = (P - Origin) * InvCellSize;
				return FIntVector(
					FMath::FloorToInt(R.X),
					FMath::FloorToInt(R.Y),
					FMath::FloorToInt(R.Z));
			}

			void Insert(int32 TriIndex, const FBox3f& Bounds)
			{
				const FIntVector MinC = CellOf(Bounds.Min);
				const FIntVector MaxC = CellOf(Bounds.Max);
				for (int32 Z = MinC.Z; Z <= MaxC.Z; ++Z)
				{
					for (int32 Y = MinC.Y; Y <= MaxC.Y; ++Y)
					{
						for (int32 X = MinC.X; X <= MaxC.X; ++X)
						{
							Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(TriIndex);
						}
					}
				}
			}

			void GatherCandidates(const FVector3f& P, TArray<int32>& Out) const
			{
				Out.Reset();
				const FIntVector C = CellOf(P);
				for (int32 Z = C.Z - 1; Z <= C.Z + 1; ++Z)
				{
					for (int32 Y = C.Y - 1; Y <= C.Y + 1; ++Y)
					{
						for (int32 X = C.X - 1; X <= C.X + 1; ++X)
						{
							if (const TArray<int32>* Bucket = Cells.Find(FIntVector(X, Y, Z)))
							{
								Out.Append(*Bucket);
							}
						}
					}
				}
			}
		};
	}

	bool BakeNormalsFromStaticMesh(FGaussianSplatCloud& Cloud, UStaticMesh* StaticMesh, float MaxSearchDistance)
	{
		if (!StaticMesh || Cloud.NumPoints <= 0)
		{
			return false;
		}

		if (!StaticMesh->GetRenderData() || StaticMesh->GetRenderData()->LODResources.Num() == 0)
		{
			return false;
		}

		const FStaticMeshLODResources& LOD = StaticMesh->GetRenderData()->LODResources[0];
		const FPositionVertexBuffer& PosBuffer = LOD.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& VertBuffer = LOD.VertexBuffers.StaticMeshVertexBuffer;
		const FRawStaticIndexBuffer& IndexBuffer = LOD.IndexBuffer;

		const int32 IndexCount = IndexBuffer.GetNumIndices();
		const int32 NumVerts = PosBuffer.GetNumVertices();
		if (IndexCount < 3 || NumVerts == 0)
		{
			return false;
		}

		const bool bHasVertexNormals = VertBuffer.GetNumVertices() == static_cast<uint32>(NumVerts);

		TArray<FTri> Tris;
		Tris.Reserve(IndexCount / 3);
		FBox3f MeshBounds(ForceInit);

		for (int32 i = 0; i + 2 < IndexCount; i += 3)
		{
			const uint32 IA = IndexBuffer.GetIndex(i);
			const uint32 IB = IndexBuffer.GetIndex(i + 1);
			const uint32 IC = IndexBuffer.GetIndex(i + 2);

			FTri Tri;
			Tri.A = PosBuffer.VertexPosition(IA);
			Tri.B = PosBuffer.VertexPosition(IB);
			Tri.C = PosBuffer.VertexPosition(IC);
			Tri.FaceNormal = FVector3f::CrossProduct(Tri.B - Tri.A, Tri.C - Tri.A).GetSafeNormal();
			if (Tri.FaceNormal.IsNearlyZero())
			{
				continue;
			}

			if (bHasVertexNormals)
			{
				Tri.NA = FVector3f(VertBuffer.VertexTangentZ(IA));
				Tri.NB = FVector3f(VertBuffer.VertexTangentZ(IB));
				Tri.NC = FVector3f(VertBuffer.VertexTangentZ(IC));
			}
			else
			{
				Tri.NA = Tri.NB = Tri.NC = Tri.FaceNormal;
			}

			Tri.Centroid = (Tri.A + Tri.B + Tri.C) * (1.0f / 3.0f);
			Tri.Bounds = FBox3f(ForceInit);
			Tri.Bounds += Tri.A;
			Tri.Bounds += Tri.B;
			Tri.Bounds += Tri.C;
			MeshBounds += Tri.Bounds;
			Tris.Add(Tri);
		}

		if (Tris.Num() == 0)
		{
			return false;
		}

		const FVector3f Ext = MeshBounds.GetExtent();
		const float AvgExtent = (Ext.X + Ext.Y + Ext.Z) / 3.0f;
		const float CellSize = FMath::Max(AvgExtent / 32.0f, 5.0f);

		FSpatialGrid Grid;
		Grid.Origin = MeshBounds.Min;
		Grid.InvCellSize = 1.0f / CellSize;
		for (int32 t = 0; t < Tris.Num(); ++t)
		{
			Grid.Insert(t, Tris[t].Bounds);
		}

		const float MaxDistSq = MaxSearchDistance > 0.0f
			? MaxSearchDistance * MaxSearchDistance
			: FMath::Square(CellSize * 4.0f);

		Cloud.Normals.SetNumUninitialized(Cloud.NumPoints);

		TArray<float> HitDistances;
		HitDistances.SetNumZeroed(Cloud.NumPoints);
		TArray<uint8> HitFlags;
		HitFlags.SetNumZeroed(Cloud.NumPoints);

		const int32 TriCount = Tris.Num();
		ParallelFor(Cloud.NumPoints, [&](int32 PointIndex)
		{
			const FVector3f P = Cloud.Positions[PointIndex];
			float BestDistSq = MaxDistSq;
			FVector3f BestNormal(0, 0, 1);

			TArray<int32> Candidates;
			Grid.GatherCandidates(P, Candidates);

			// Deduplicate candidate indices (triangles span multiple cells).
			Candidates.Sort();
			{
				int32 Write = 0;
				for (int32 Read = 0; Read < Candidates.Num(); ++Read)
				{
					if (Write == 0 || Candidates[Read] != Candidates[Write - 1])
					{
						Candidates[Write++] = Candidates[Read];
					}
				}
				Candidates.SetNum(Write);
			}

			if (Candidates.Num() == 0)
			{
				// Fallback: scan all tris (small meshes) or keep default up.
				if (TriCount <= 4096)
				{
					for (int32 t = 0; t < TriCount; ++t)
					{
						Candidates.Add(t);
					}
				}
			}

			for (const int32 t : Candidates)
			{
				float U = 0, V = 0, W = 0;
				const FVector3f Closest = ClosestPointOnTriangle(P, Tris[t], U, V, W);
				const float DistSq = FVector3f::DistSquared(P, Closest);
				if (DistSq < BestDistSq)
				{
					BestDistSq = DistSq;
					BestNormal = (Tris[t].NA * U + Tris[t].NB * V + Tris[t].NC * W).GetSafeNormal();
					if (BestNormal.IsNearlyZero())
					{
						BestNormal = Tris[t].FaceNormal;
					}
				}
			}

			Cloud.Normals[PointIndex] = BestNormal;
			if (BestDistSq < MaxDistSq)
			{
				HitFlags[PointIndex] = 1;
				HitDistances[PointIndex] = FMath::Sqrt(BestDistSq);
			}
		});

		int32 HitCount = 0;
		TArray<float> HitDistList;
		HitDistList.Reserve(Cloud.NumPoints);
		for (int32 i = 0; i < Cloud.NumPoints; ++i)
		{
			if (HitFlags[i])
			{
				++HitCount;
				HitDistList.Add(HitDistances[i]);
			}
		}

		const float HitRate = Cloud.NumPoints > 0 ? static_cast<float>(HitCount) / static_cast<float>(Cloud.NumPoints) : 0.0f;
		float MedianDist = 0.0f;
		if (HitDistList.Num() > 0)
		{
			HitDistList.Sort();
			MedianDist = HitDistList[HitDistList.Num() / 2];
		}

		UE_LOG(LogWorldLabsNormals, Log,
			TEXT("Normal bake: points=%d tris=%d cell=%.1fcm hitRate=%.1f%% medianDist=%.2fcm vertexNormals=%s"),
			Cloud.NumPoints,
			Tris.Num(),
			CellSize,
			HitRate * 100.0f,
			MedianDist,
			bHasVertexNormals ? TEXT("yes") : TEXT("no"));

		if (HitRate < 0.05f)
		{
			UE_LOG(LogWorldLabsNormals, Warning,
				TEXT("Normal bake hit rate %.1f%% is very low — mesh/splat spaces are likely misaligned."),
				HitRate * 100.0f);
			return false;
		}

		return true;
	}
}
