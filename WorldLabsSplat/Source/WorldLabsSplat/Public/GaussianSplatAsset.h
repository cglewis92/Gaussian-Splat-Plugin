#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "GaussianSplatAsset.generated.h"

/** CPU-side Gaussian splat cloud used during import and GPU upload. */
USTRUCT(BlueprintType)
struct WORLDLABSSPLAT_API FGaussianSplatCloud
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	int32 NumPoints = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	int32 SHDegree = 0;

	/** Positions XYZ interleaved. */
	UPROPERTY()
	TArray<FVector3f> Positions;

	/** Linear scales XYZ (not log). */
	UPROPERTY()
	TArray<FVector3f> Scales;

	/** Rotation quaternions XYZW. */
	UPROPERTY()
	TArray<FVector4f> Rotations;

	UPROPERTY()
	TArray<float> Opacities;

	/**
	 * SPZ mip-splatting / antialiased training flag. When true, the composite shader
	 * applies density compensation (opacity *= sqrt(detOrig/detBlur)), which is
	 * view-orientation dependent. False = classic Kerbl / Marble-solid default.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat")
	bool bAntialiased = false;

	/**
	 * SH coefficients packed as: for each point, (degree bands) * 3 channels.
	 * Degree 0 stores DC RGB (3 floats). Higher degrees append 3 * ( (d+1)^2 - 1 ) floats.
	 * Layout matches 3DGS PLY: f_dc_0/1/2 then f_rest_*.
	 */
	UPROPERTY()
	TArray<float> SHCoefficients;

	/** Optional baked normals (one per splat). Zero length means unlit / no relight. */
	UPROPERTY()
	TArray<FVector3f> Normals;

	UPROPERTY()
	FBoxSphereBounds LocalBounds = FBoxSphereBounds(ForceInit);
};

/**
 * Imported Gaussian splat asset holding CPU data and GPU buffer handles.
 * Created by the zip/PLY/SPZ importers.
 */
UCLASS(BlueprintType)
class WORLDLABSSPLAT_API UGaussianSplatAsset : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	FGaussianSplatCloud Cloud;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	FString SourceFormat;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	float MetricScaleFactor = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	float GroundPlaneOffset = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GaussianSplat")
	bool bHasBakedNormals = false;

	/** When true, Unlit path uses custom N·L on SH0. Default off for viewer-accurate baked SH. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat")
	bool bEnableRelighting = false;

	/** Rebuild local bounds from positions. */
	void RebuildBounds();

	/** Upload / refresh GPU resources on the render thread. */
	void InitResources();
	void ReleaseResources();

	virtual void BeginDestroy() override;
	virtual void PostLoad() override;
	virtual ~UGaussianSplatAsset();
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	class FGaussianSplatRenderData* GetRenderData() const { return RenderData; }

private:
	class FGaussianSplatRenderData* RenderData = nullptr;
};
