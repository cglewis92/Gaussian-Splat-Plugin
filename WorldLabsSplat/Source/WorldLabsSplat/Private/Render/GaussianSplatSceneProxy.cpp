#include "GaussianSplatSceneProxy.h"
#include "GaussianSplatComponent.h"
#include "GaussianSplatMaterialUtils.h"
#include "GaussianSplatSort.h"
#include "WorldLabsSplatDeferred.h"
#include "WorldLabsSplatActor.h"
#include "WorldLabsCollisionShadowMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshElementCollector.h"
#include "SceneManagement.h"
#include "EngineModule.h"
#include "RHICommandList.h"
#include "RHITransition.h"
#include "HAL/IConsoleManager.h"
#include "PrimitiveUniformShaderParametersBuilder.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsSplatProxy, Log, All);

static TAutoConsoleVariable<int32> CVarWorldLabsSplatSort(
	TEXT("r.WorldLabs.SplatSort"),
	1,
	TEXT("GPU back-to-front splat sort before translucent draw (0=off, 1=on)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsSplatSortMaxPoints(
	TEXT("r.WorldLabs.SplatSort.MaxPoints"),
	3000000,
	TEXT("Skip GPU sort when NumPoints exceeds this (0 = never skip). Raised for ~2M Marble assets."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsSplatRelightDebug(
	TEXT("r.WorldLabs.SplatRelightDebug"),
	0,
	TEXT("0=off, 1=world normals RGB (VF), 2=N·L grayscale (VF), 3=inject albedo alpha, 4=inject basecolor."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsSortMoveEpsilon(
	TEXT("r.WorldLabs.SortMoveEpsilon"),
	0.05f,
	TEXT("Skip GPU resort when camera moves less than this (cm, local space). Reduces idle boiling."),
	ECVF_RenderThreadSafe);

SIZE_T FGaussianSplatSceneProxy::GetTypeHash() const
{
	static size_t Unique;
	return reinterpret_cast<size_t>(&Unique);
}

FGaussianSplatSceneProxy::FGaussianSplatSceneProxy(UGaussianSplatComponent* InComponent)
	: FPrimitiveSceneProxy(InComponent)
{
	bVFRequiresPrimitiveUniformBuffer = true;
	bSupportsGPUScene = false;

	SplatScale = InComponent->SplatScale;
	OpacityScale = InComponent->OpacityScale;
	AmbientScale = InComponent->AmbientScale;
	DirectionalScale = InComponent->DirectionalScale;
	LocalLightScale = InComponent->LocalLightScale;
	AmbientResidual = InComponent->AmbientResidual;
	bEnableRelighting = InComponent->bEnableRelighting;
	bDeferredRelighting = InComponent->bDeferredRelighting;
	MaxSHDegree = InComponent->MaxSHDegree;
	bAntialiased = false;

	if (InComponent->SplatAsset)
	{
		bAntialiased = InComponent->SplatAsset->Cloud.bAntialiased;
		RenderData = InComponent->SplatAsset->GetRenderData();
		if (RenderData)
		{
			NumPoints = RenderData->NumPoints;
		}
	}

	const UMaterialInterface* Requested = InComponent->SplatMaterial;
	Material = WorldLabs::ResolveSplatMaterial(InComponent->SplatMaterial);
	if (Requested && Material != Requested)
	{
		UE_LOG(LogWorldLabsSplatProxy, Warning,
			TEXT("Splat material '%s' rejected (need Unlit translucent + NiagaraSprites + VertexColor→Emissive). Using plugin material."),
			*Requested->GetName());
	}
	else if (!Requested && Material)
	{
		const UMaterial* BaseMat = Material->GetMaterial();
		if (BaseMat && BaseMat->IsDefaultMaterial())
		{
			UE_LOG(LogWorldLabsSplatProxy, Warning,
				TEXT("Splat falling back to default surface material — plugin Unlit emissive material missing/failed."));
		}
	}

	MaterialRelevance = Material->GetRelevance_Concurrent(GetScene().GetShaderPlatform());

	if (AWorldLabsSplatActor* Owner = Cast<AWorldLabsSplatActor>(InComponent->GetOwner()))
	{
		bUseMeshShadows = Owner->bUseMeshAsShadowProxy;
		if (UStaticMeshComponent* CollisionComp = Owner->CollisionMeshComponent)
		{
			CollisionRelativeToSplat = CollisionComp->GetRelativeTransform().ToMatrixWithScale();
			if (UStaticMesh* CollisionMesh = CollisionComp->GetStaticMesh())
			{
				CollisionShadow = MakeUnique<FWorldLabsCollisionShadowMesh>();
				if (!CollisionShadow->InitFromStaticMesh(CollisionMesh))
				{
					CollisionShadow.Reset();
				}
			}
		}
	}
}

FGaussianSplatSceneProxy::~FGaussianSplatSceneProxy()
{
}

void FGaussianSplatSceneProxy::UpdateVertexFactoryParameters(FRHICommandListBase& RHICmdList) const
{
	if (!VertexFactory || !RenderData || NumPoints <= 0)
	{
		return;
	}

	if (!RenderData->IsInitialized())
	{
		RenderData->InitResource(RHICmdList);
	}

	if (!RenderData->PositionSRV || !RenderData->SortedIndexSRV)
	{
		return;
	}

	FGaussianSplatVertexFactoryParameters Params;
	Params.PositionBuffer = RenderData->PositionSRV;
	Params.ScaleBuffer = RenderData->ScaleSRV;
	Params.RotationBuffer = RenderData->RotationSRV;
	Params.OpacityBuffer = RenderData->OpacitySRV;
	Params.SHBuffer = RenderData->SHSRV;
	Params.NormalBuffer = RenderData->NormalSRV;
	Params.SortedIndexBuffer = RenderData->SortedIndexSRV;
	Params.NumPoints = static_cast<uint32>(NumPoints);
	Params.SHDegree = static_cast<uint32>(FMath::Max(0, RenderData->SHDegree));
	Params.MaxSHDegree = static_cast<uint32>(FMath::Clamp(MaxSHDegree, 0, 3));
	Params.bHasNormals = RenderData->bHasNormals ? 1u : 0u;
	Params.bEnableRelighting = bEnableRelighting ? 1u : 0u;
	Params.RelightDebug = static_cast<uint32>(FMath::Clamp(CVarWorldLabsSplatRelightDebug.GetValueOnRenderThread(), 0, 2));
	Params.SplatScale = SplatScale;
	Params.OpacityScale = OpacityScale;
	Params.AmbientScale = AmbientScale;
	Params.DirectionalScale = DirectionalScale;
	const_cast<FGaussianSplatVertexFactory*>(VertexFactory)->SetParameters(Params, RHICmdList);
}

void FGaussianSplatSceneProxy::CreateRenderThreadResources(FRHICommandListBase& RHICmdList)
{
	if (RenderData && !RenderData->IsInitialized())
	{
		RenderData->InitResource(RHICmdList);
	}

	VertexFactory = new FGaussianSplatVertexFactory(GetScene().GetFeatureLevel());
	VertexFactory->InitResource(RHICmdList);
	UpdateVertexFactoryParameters(RHICmdList);

	if (CollisionShadow)
	{
		CollisionShadow->InitResource(RHICmdList);
	}
}

void FGaussianSplatSceneProxy::DestroyRenderThreadResources()
{
	if (VertexFactory)
	{
		VertexFactory->ReleaseResource();
		delete VertexFactory;
		VertexFactory = nullptr;
	}
	if (CollisionShadow)
	{
		CollisionShadow->ReleaseResource();
	}
}

FPrimitiveViewRelevance FGaussianSplatSceneProxy::GetViewRelevance(const FSceneView* View) const
{
	FPrimitiveViewRelevance Result;
	Result.bDrawRelevance = IsShown(View) && NumPoints > 0;
	Result.bShadowRelevance = false;
	Result.bDynamicRelevance = true;
	Result.bRenderInMainPass = true;
	Result.bUsesLightingChannels = false;
	Result.bRenderCustomDepth = ShouldRenderCustomDepth();
	Result.bTranslucentSelfShadow = false;
	MaterialRelevance.SetPrimitiveViewRelevance(Result);
	if (Material)
	{
		const EBlendMode BlendMode = Material->GetBlendMode();
		if (IsTranslucentBlendMode(BlendMode))
		{
			Result.bNormalTranslucency = true;
		}
	}
	Result.bVelocityRelevance = false;
	return Result;
}

void FGaussianSplatSceneProxy::GetDynamicMeshElements(
	const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily,
	uint32 VisibilityMap,
	FMeshElementCollector& Collector) const
{
	if (!RenderData || !VertexFactory || NumPoints <= 0 || !RenderData->PositionSRV)
	{
		return;
	}

	FRHICommandListBase& RHICmdListBase = Collector.GetRHICommandList();
	UpdateVertexFactoryParameters(RHICmdListBase);

	static const auto CVarDeferredInject = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.WorldLabs.DeferredRelight"));
	static const auto CVarSplatComposite = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.WorldLabs.SplatComposite"));
	// Actor bDeferredRelighting is the sole toggle for composite scene relight (do not OR
	// bEnableRelighting — that was stuck true from the asset and blocked turning relight off).
	const bool bInject = bDeferredRelighting
		&& WorldLabsCanDeferredGBufferInject()
		&& CVarDeferredInject
		&& CVarDeferredInject->GetValueOnRenderThread() != 0;
	const bool bSceneRelight = bDeferredRelighting && !bInject;
	const bool bComposite = !bInject
		&& (!CVarSplatComposite || CVarSplatComposite->GetValueOnRenderThread() != 0);

	const int32 SortMax = CVarWorldLabsSplatSortMaxPoints.GetValueOnRenderThread();
	const bool bWantSort = CVarWorldLabsSplatSort.GetValueOnRenderThread() != 0
		&& (SortMax <= 0 || NumPoints <= SortMax)
		&& RenderData->SortedIndexUAV
		&& RenderData->SortKeyUAV;

	if (bWantSort)
	{
		const FSceneView* SortView = nullptr;
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			if (VisibilityMap & (1 << ViewIndex))
			{
				SortView = Views[ViewIndex];
				break;
			}
		}

		if (SortView)
		{
			FRHICommandList& RHICmdList = static_cast<FRHICommandList&>(RHICmdListBase);
			const FMatrix WorldToLocal = GetLocalToWorld().Inverse();
			const FVector CamLocal = WorldToLocal.TransformPosition(SortView->ViewLocation);
			const FVector3f CameraLocal(static_cast<float>(CamLocal.X), static_cast<float>(CamLocal.Y), static_cast<float>(CamLocal.Z));
			const FVector FwdLocal = WorldToLocal.TransformVector(SortView->GetViewDirection()).GetSafeNormal();
			const FVector3f CameraFwdLocal(static_cast<float>(FwdLocal.X), static_cast<float>(FwdLocal.Y), static_cast<float>(FwdLocal.Z));

			const float MoveEps = CVarWorldLabsSortMoveEpsilon.GetValueOnRenderThread();
			const bool bCameraMoved = !bHasSortCamera
				|| FVector3f::DistSquared(CameraLocal, LastSortCameraLocal) > (MoveEps * MoveEps)
				|| (1.0f - FVector3f::DotProduct(CameraFwdLocal, LastSortCameraFwdLocal)) > 1.0e-4f;

			if (bCameraMoved)
			{
				RHICmdList.Transition({
					FRHITransitionInfo(RenderData->SortedIndexBuffer, ERHIAccess::Unknown, ERHIAccess::UAVCompute),
					FRHITransitionInfo(RenderData->SortKeyBuffer, ERHIAccess::Unknown, ERHIAccess::UAVCompute),
				});

				WorldLabsSplatSort::DispatchSort(
					RHICmdList,
					RenderData->PositionSRV,
					RenderData->SortKeyUAV,
					RenderData->SortedIndexUAV,
					NumPoints,
					RenderData->SortCapacity,
					CameraLocal);

				RHICmdList.Transition({
					FRHITransitionInfo(RenderData->SortedIndexBuffer, ERHIAccess::UAVCompute, ERHIAccess::SRVMask),
					FRHITransitionInfo(RenderData->SortKeyBuffer, ERHIAccess::UAVCompute, ERHIAccess::SRVMask),
				});

				LastSortCameraLocal = CameraLocal;
				LastSortCameraFwdLocal = CameraFwdLocal;
				bHasSortCamera = true;
			}
		}
	}

	// SceneColor composite (default) or deferred GBuffer inject — both use the albedo pass.
	if (bInject || bComposite)
	{
		FWorldLabsSplatDeferredDraw Draw;
		Draw.PositionSRV = RenderData->PositionSRV;
		Draw.ScaleSRV = RenderData->ScaleSRV;
		Draw.RotationSRV = RenderData->RotationSRV;
		Draw.OpacitySRV = RenderData->OpacitySRV;
		Draw.SHSRV = RenderData->SHSRV;
		Draw.NormalSRV = RenderData->NormalSRV;
		Draw.SortedIndexSRV = RenderData->SortedIndexSRV;
		Draw.SplatVFUB = VertexFactory->GetUniformBuffer();
		Draw.LocalToWorld = FMatrix44f(GetLocalToWorld());
		Draw.NumPoints = NumPoints;
		Draw.SHDegree = static_cast<uint32>(FMath::Max(0, RenderData->SHDegree));
		Draw.SplatScale = SplatScale;
		Draw.OpacityScale = OpacityScale;
		Draw.AmbientResidual = AmbientResidual;
		Draw.AmbientScale = AmbientScale;
		Draw.DirectionalScale = DirectionalScale;
		Draw.LocalLightScale = LocalLightScale;
		Draw.bDeferredInject = bInject;
		Draw.bSceneRelight = bSceneRelight;
		Draw.AlbedoMode = bInject ? 1u : 0u;
		Draw.bHasNormals = RenderData->bHasNormals;
		Draw.bAntialiased = bAntialiased;
		Draw.bUseMeshShadows = bUseMeshShadows && bSceneRelight;
		if (CollisionShadow && CollisionShadow->IndexSRV && CollisionShadow->NumIndices >= 3)
		{
			Draw.CollisionPositionSRV = CollisionShadow->PositionSRV;
			Draw.CollisionIndexSRV = CollisionShadow->IndexSRV;
			Draw.CollisionNumIndices = CollisionShadow->NumIndices;
			Draw.CollisionLocalToWorld = FMatrix44f(CollisionRelativeToSplat * GetLocalToWorld());
			Draw.CollisionLocalBounds = CollisionShadow->LocalBounds;
		}
		FWorldLabsSplatDeferredRegistry::Get().AddDraw_RenderThread(Draw);
		// Skip Substrate Unlit mesh — composite owns the visible path.
		return;
	}

	const FMaterialRenderProxy* MaterialProxy = Material ? Material->GetRenderProxy() : nullptr;
	FIndexBuffer* IndexBuffer = GetGaussianSplatQuadIndexBuffer();
	if (!MaterialProxy || !IndexBuffer || !IndexBuffer->IsInitialized())
	{
		return;
	}

	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		if (!(VisibilityMap & (1 << ViewIndex)))
		{
			continue;
		}

		FMeshBatch& Mesh = Collector.AllocateMesh();
		FMeshBatchElement& BatchElement = Mesh.Elements[0];

		BatchElement.IndexBuffer = IndexBuffer;
		BatchElement.FirstIndex = 0;
		BatchElement.NumPrimitives = 2;
		BatchElement.MinVertexIndex = 0;
		BatchElement.MaxVertexIndex = 3;
		BatchElement.NumInstances = static_cast<uint32>(NumPoints);

		FPrimitiveUniformShaderParametersBuilder Builder =
			FPrimitiveUniformShaderParametersBuilder()
			.LocalToWorld(GetLocalToWorld())
			.PreviousLocalToWorld(GetLocalToWorld())
			.WorldBounds(GetBounds())
			.LocalBounds(GetLocalBounds())
			.ReceivesDecals(true)
			.OutputVelocity(false)
			.LightingChannelMask(GetLightingChannelMask());

		FDynamicPrimitiveUniformBuffer& DynamicPrimitiveUniformBuffer = Collector.AllocateOneFrameResource<FDynamicPrimitiveUniformBuffer>();
		DynamicPrimitiveUniformBuffer.Set(RHICmdListBase, Builder);
		BatchElement.PrimitiveUniformBuffer = DynamicPrimitiveUniformBuffer.UniformBuffer.GetUniformBufferRHI();
		BatchElement.PrimitiveUniformBufferResource = nullptr;

		Mesh.bWireframe = AllowDebugViewmodes() && ViewFamily.EngineShowFlags.Wireframe;
		Mesh.VertexFactory = VertexFactory;
		Mesh.MaterialRenderProxy = MaterialProxy;
		Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
		Mesh.Type = PT_TriangleList;
		Mesh.DepthPriorityGroup = SDPG_World;
		Mesh.bCanApplyViewModeOverrides = false;
		Mesh.CastShadow = false;

		Collector.AddMesh(ViewIndex, Mesh);
	}
}
