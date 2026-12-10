#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

namespace WorldLabs
{
	/** Unlit translucent: VF custom lighting → VertexColor → Emissive (legacy / fallback path). */
	UMaterialInterface* GetSplatDisplayMaterial();

	/**
	 * Opaque DefaultLit black proxy mesh — writes continuous GBuffer normals/depth
	 * for Volinga-style deferred relighting while contributing negligible albedo.
	 */
	UMaterialInterface* GetProxyMeshMaterial();

	/**
	 * Opaque DefaultLit mid-gray receiver — stays visible under Substrate relight so Unreal
	 * lights/shadows it (same as placing the collision mesh alone). Splat albedo is multiplied
	 * by that per-pixel lighting.
	 */
	UMaterialInterface* GetShadowReceiverMaterial();

	/**
	 * Resolve the material used for drawing.
	 * Custom materials must be Unlit translucent, sample Vertex Color (RGB=lit color, A=opacity),
	 * and enable "Used with Niagara Sprites" (VF permutation gate).
	 */
	UMaterialInterface* ResolveSplatMaterial(UMaterialInterface* Requested);
}
