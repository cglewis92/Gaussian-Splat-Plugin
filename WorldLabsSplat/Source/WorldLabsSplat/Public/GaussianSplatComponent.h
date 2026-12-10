#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "GaussianSplatAsset.h"
#include "GaussianSplatComponent.generated.h"

/**
 * Renders a UGaussianSplatAsset via a custom scene proxy.
 * Scene relight: SH0 × Directional/Sky/Point/Spot (Substrate-safe forward composite).
 */
UCLASS(ClassGroup = (WorldLabs), meta = (BlueprintSpawnableComponent))
class WORLDLABSSPLAT_API UGaussianSplatComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UGaussianSplatComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat")
	TObjectPtr<UGaussianSplatAsset> SplatAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0"))
	float SplatScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "4.0"))
	float OpacityScale = 1.0f;

	/**
	 * Off: Marble baked SH look (no scene lights).
	 * On: SH0 albedo lit only by scene lights (black where unlit). Needs baked normals from zip mesh.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat",
		meta = (DisplayName = "Enable Scene Relighting",
			ToolTip = "Off = Marble baked look. On = lit only by scene lights (Point/Spot/Directional/Sky)."))
	bool bDeferredRelighting = false;

	/** Internal mirror for legacy VF path; not shown in Details. */
	UPROPERTY()
	bool bEnableRelighting = false;

	/** Baked SH residual added on top of scene lights when relight is on (0 = pure scene lighting). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float AmbientResidual = 0.0f;

	/** Scales Sky Light contribution when scene relight is on (0 = ignore sky). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0"))
	float AmbientScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0"))
	float DirectionalScale = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (ClampMin = "0.0"))
	float LocalLightScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat")
	int32 MaxSHDegree = 3;

	UFUNCTION(BlueprintCallable, Category = "GaussianSplat")
	void SetSplatAsset(UGaussianSplatAsset* InAsset);

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual void GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials = false) const override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat",
		meta = (ToolTip = "Legacy Unlit path: Vertex Color → Emissive. Leave empty for plugin material."))
	TObjectPtr<UMaterialInterface> SplatMaterial;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
};
