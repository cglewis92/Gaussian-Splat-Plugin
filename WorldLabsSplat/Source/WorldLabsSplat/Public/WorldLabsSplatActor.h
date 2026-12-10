#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GaussianSplatComponent.h"
#include "Components/StaticMeshComponent.h"
#include "WorldLabsSplatActor.generated.h"

/**
 * Pairs Gaussian splat rendering with a collision / shadow proxy mesh.
 * Relight off: after-tonemap baked SH composite (Marble look).
 * Relight on (Substrate): collision mesh stays visible and is lit by Unreal (same shadows
 *   as placing the mesh alone). Splat albedo is multiplied by that per-pixel lighting.
 * Relight on (classic GBuffer, no Substrate): Volinga-style visible proxy + GBuffer inject.
 */
UCLASS(Blueprintable)
class WORLDLABSSPLAT_API AWorldLabsSplatActor : public AActor
{
	GENERATED_BODY()

public:
	AWorldLabsSplatActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldLabs")
	TObjectPtr<UGaussianSplatComponent> SplatComponent;

	/** Physics + shadow proxy (and GBuffer normals when classic deferred inject is available). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldLabs")
	TObjectPtr<UStaticMeshComponent> CollisionMeshComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WorldLabs",
		meta = (ToolTip = "Rasterize this mesh into light-space shadow maps so the splat is occluded by cave walls / arches. Also casts onto other Unreal primitives when hidden."))
	bool bUseMeshAsShadowProxy = true;

	/**
	 * Hide the collision mesh visually (physics/shadows only).
	 * When classic GBuffer inject is active the mesh stays visible for normals.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WorldLabs")
	bool bHideCollisionMesh = true;

	/**
	 * Enable scene-light relighting (requires CollisionMesh + baked normals from zip).
	 * Under Substrate: collision mesh is Unreal-lit (same shadows as the mesh alone);
	 *   splat albedo is multiplied by that per-pixel lighting.
	 * Off: full view-dependent Marble SH composite.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WorldLabs",
		meta = (DisplayName = "Enable Scene Relighting",
			ToolTip = "When on, splat responds to Directional, Sky, Point, Spot, and Rect lights using baked normals."))
	bool bDeferredRelighting = false;

	UFUNCTION(BlueprintCallable, Category = "WorldLabs")
	void ConfigureFromAssets(UGaussianSplatAsset* InSplat, UStaticMesh* InCollisionMesh);

	UFUNCTION(BlueprintCallable, Category = "WorldLabs")
	void ApplyShadowProxySettings();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
};
