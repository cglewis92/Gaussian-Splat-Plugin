#pragma once

#include "CoreMinimal.h"
#include "GaussianSplatAsset.h"

namespace WorldLabs
{
	struct FMarbleImportOptions
	{
		/** Extra scale from Marble semantics_metadata (applied on top of meters→cm). */
		float MetricScaleFactor = 1.0f;
		/** Ground plane offset in meters along source Y (up), before axis remap. */
		float GroundPlaneOffset = 0.0f;
		/** Marble meters → Unreal centimeters. */
		float MetersToCentimeters = 100.0f;
		/**
		 * True if source splat is legacy OpenCV (+Y down, +Z forward).
		 * Modern Marble defaults to OpenGL; glTF mesh import already assumes Y-up.
		 * Always remaps OpenGL → Unreal Z-up so splat matches the collision mesh.
		 */
		bool bSourceIsOpenCV = false;
	};

	/** Apply Marble semantics scale + axis conversion in-place. */
	WORLDLABSSPLAT_API void ApplyMarbleTransform(FGaussianSplatCloud& Cloud, const FMarbleImportOptions& Options);

	/**
	 * Rebuild LocalBounds from positions, padded by max axis scale * CoverageSigma
	 * so ellipsoid wings (default 3σ draw extent) are not frustum-culled.
	 */
	WORLDLABSSPLAT_API void RebuildSplatLocalBounds(FGaussianSplatCloud& Cloud, float CoverageSigma = 3.0f);

	/** Same transform for a single position (mesh vertices). */
	WORLDLABSSPLAT_API FVector3f TransformMarblePosition(const FVector3f& Position, const FMarbleImportOptions& Options);

	/** Transform a direction / normal (no ground offset). */
	WORLDLABSSPLAT_API FVector3f TransformMarbleDirection(const FVector3f& Direction, const FMarbleImportOptions& Options);
}
