#pragma once

#include "CoreMinimal.h"
#include "GaussianSplatAsset.h"

class UStaticMesh;

namespace WorldLabs
{
	/**
	 * Bake per-splat normals from a static mesh into Cloud.Normals.
	 * Uses a spatial grid over LOD0 triangles; prefers interpolated vertex normals.
	 */
	WORLDLABSSPLAT_API bool BakeNormalsFromStaticMesh(
		FGaussianSplatCloud& Cloud,
		UStaticMesh* StaticMesh,
		float MaxSearchDistance = 0.0f);
}
