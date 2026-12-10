#include "WorldLabsSplatDeferred.h"
#include "WorldLabsSplatGBufferInjectShaders.h"
#include "WorldLabsSplatAlbedoShaders.h"
#include "WorldLabsSplatShadowShaders.h"
#include "SceneView.h"
#include "Engine/Engine.h"
#include "PixelShaderUtils.h"
#include "CommonRenderResources.h"
#include "RenderGraphUtils.h"
#include "HAL/IConsoleManager.h"
#include "RHIStaticStates.h"
#include "PipelineStateCache.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "PostProcess/PostProcessInputs.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "ScreenPass.h"
#include "SceneTexturesConfig.h"
#include "SceneRendering.h"
#include "ScenePrivate.h"
#include "LightSceneInfo.h"
#include "SceneManagement.h"
#include "Math/Matrix.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsDeferred, Log, All);

static TAutoConsoleVariable<int32> CVarWorldLabsDeferredRelight(
	TEXT("r.WorldLabs.DeferredRelight"),
	1,
	TEXT("Allow classic GBuffer inject when actor bDeferredRelighting=1 and Substrate is off (0=force off, 1=allow). Substrate projects use forward composite relight instead."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsSplatComposite(
	TEXT("r.WorldLabs.SplatComposite"),
	1,
	TEXT("1=draw splats via SceneColor composite with explicit alpha blend (GaussianSplats3D-style). 0=legacy Substrate Unlit mesh."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsKernel2D(
	TEXT("r.WorldLabs.Kernel2D"),
	0.3f,
	TEXT("Screen-space covariance low-pass (px^2). Kerbl/GS3D default 0.3. Higher = softer."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsMinPixelRadius(
	TEXT("r.WorldLabs.MinPixelRadius"),
	0.0f,
	TEXT("Optional minimum splat sigma in pixels (0=off). Raises thin coverage but softens detail."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsCoverageBoost(
	TEXT("r.WorldLabs.CoverageBoost"),
	1.0f,
	TEXT("Isotropic screen-covariance scale (1=Kerbl/Marble/Spark). Values >>1 cause soft shredded ellipses."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsAntialiased(
	TEXT("r.WorldLabs.Antialiased"),
	-1,
	TEXT("Mip-splat opacity compensation: -1=use asset SPZ flag, 0=off (classic solid), 1=on (view-dependent density)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsUseJacobian(
	TEXT("r.WorldLabs.UseJacobian"),
	1,
	TEXT("1=Spark/Kerbl projective Jacobian (solid Marble coverage). 0=legacy camera-plane only (patchy needles)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsPremultiplyAlpha(
	TEXT("r.WorldLabs.PremultiplyAlpha"),
	1,
	TEXT("1=Spark/Marble premul blend (One, InvSrcAlpha). 0=non-premul SrcAlpha/InvSrcAlpha."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsCompositeAfterTAA(
	TEXT("r.WorldLabs.CompositeAfterTAA"),
	2,
	TEXT("Splat composite slot: 0=PrePostProcess (swims under TAA), 1=after TAA/before bloom (auto-exposure fades splat), 2=after tonemap (stable with AE, default)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsMaxAnisotropy(
	TEXT("r.WorldLabs.MaxAnisotropy"),
	0.0f,
	TEXT("Clamp projected ellipse aspect (major/minor). 0=off (Marble default). Try 8 only if needles remain."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsFocalScale(
	TEXT("r.WorldLabs.FocalScale"),
	1.0f,
	TEXT("Multiply pixel focal length (1=default). >1 enlarges projected splats to fill holes; try 1.25–1.5."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsSplatDepthTest(
	TEXT("r.WorldLabs.SplatDepthTest"),
	0,
	TEXT("1=depth-test composite against view depth (occlude behind opaque). 0=always draw (fewer holes)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsDeferredMinAlpha(
	TEXT("r.WorldLabs.DeferredMinAlpha"),
	1.0f / 255.0f,
	TEXT("Discard splat albedo below this alpha during GBuffer inject."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsLightExposure(
	TEXT("r.WorldLabs.LightExposure"),
	0.02f,
	TEXT("After-tonemap scale for splat local lights (Unreal candela already includes /cm^2). 0.02 keeps 8 cd readable at ~1m without clipping."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsMeshLighting(
	TEXT("r.WorldLabs.MeshLighting"),
	0,
	TEXT("1=sample Unreal-lit collision mesh as lighting (ignores light color/intensity after tonemap). 0=evaluate scene lights on the splat."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsMeshShadows(
	TEXT("r.WorldLabs.MeshShadows"),
	1,
	TEXT("1=cast accurate shadows from the collision mesh onto the splat (forward relight). 0=N·L only."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsMeshShadowSize(
	TEXT("r.WorldLabs.MeshShadowSize"),
	512,
	TEXT("Collision-mesh shadow atlas resolution per slice (cube face / directional)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWorldLabsMeshShadowLights(
	TEXT("r.WorldLabs.MeshShadowLights"),
	4,
	TEXT("Max local lights that receive collision-mesh cube shadows (0-4)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsMeshShadowBias(
	TEXT("r.WorldLabs.MeshShadowBias"),
	4.0f,
	TEXT("World-space shadow bias in cm (reduces acne from splat centers vs mesh)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWorldLabsMeshShadowNormalBias(
	TEXT("r.WorldLabs.MeshShadowNormalBias"),
	6.0f,
	TEXT("Offset receivers along the splat normal in cm before the shadow test."),
	ECVF_RenderThreadSafe);

bool WorldLabsCanDeferredGBufferInject()
{
	// Substrate replaces classic GBuffer MRTs with packed material uint slices (+ top layer).
	// Injecting float4 albedo/emissive into those slots corrupts shading (shredded neon blowout).
	static const auto CVarSubstrate = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.Substrate"));
	if (CVarSubstrate && CVarSubstrate->GetValueOnAnyThread() > 0)
	{
		return false;
	}
	return true;
}

FWorldLabsSplatDeferredRegistry& FWorldLabsSplatDeferredRegistry::Get()
{
	static FWorldLabsSplatDeferredRegistry G;
	return G;
}

void FWorldLabsSplatDeferredRegistry::RegisterExtension()
{
	if (ViewExtension.IsValid())
	{
		return;
	}
	if (!GEngine)
	{
		UE_LOG(LogWorldLabsDeferred, Warning,
			TEXT("Skipping splat view extension register (GEngine not ready)."));
		return;
	}
	ViewExtension = FSceneViewExtensions::NewExtension<FWorldLabsSplatViewExtension>();
	UE_LOG(LogWorldLabsDeferred, Log, TEXT("Registered WorldLabs splat view extension."));
}

void FWorldLabsSplatDeferredRegistry::UnregisterExtension()
{
	ViewExtension.Reset();
	Draws.Reset();
	DrawsFrameNumber = 0;
}

void FWorldLabsSplatDeferredRegistry::BeginFrame_RenderThread()
{
	Draws.Reset();
	DrawsFrameNumber = GFrameNumberRenderThread;
}

void FWorldLabsSplatDeferredRegistry::AddDraw_RenderThread(const FWorldLabsSplatDeferredDraw& Draw)
{
	const uint32 Frame = GFrameNumberRenderThread;
	if (Frame != DrawsFrameNumber)
	{
		Draws.Reset();
		DrawsFrameNumber = Frame;
	}

	if (Draw.NumPoints > 0 && Draw.PositionSRV && Draw.SortedIndexSRV)
	{
		Draws.Add(Draw);
	}
}

const TArray<FWorldLabsSplatDeferredDraw>& FWorldLabsSplatDeferredRegistry::GetDraws_RenderThread()
{
	// No proxy submitted this frame (deleted actor / empty level) → do not keep
	// last frame's SRVs or the splat "ghosts" forever across levels.
	if (DrawsFrameNumber != GFrameNumberRenderThread)
	{
		Draws.Reset();
		DrawsFrameNumber = GFrameNumberRenderThread;
	}
	return Draws;
}

FWorldLabsSplatViewExtension::FWorldLabsSplatViewExtension(const FAutoRegister& AutoRegister)
	: FSceneViewExtensionBase(AutoRegister)
{
}

void FWorldLabsSplatViewExtension::PreRenderBasePass_RenderThread(FRDGBuilder& GraphBuilder, bool bDepthBufferIsPopulated)
{
	ViewAlbedoTextures.Reset();
}

namespace
{
	struct FWorldLabsRelightLights
	{
		FVector3f DirDirection = FVector3f(0.f, 0.f, 1.f);
		FVector3f DirColor = FVector3f::ZeroVector;
		FVector3f SkyColor = FVector3f::ZeroVector;
		uint32 NumLocal = 0;
		FVector4f LocalPosInvRadius[WORLDLABS_MAX_LOCAL_LIGHTS];
		FVector4f LocalColorFalloff[WORLDLABS_MAX_LOCAL_LIGHTS];
		FVector4f LocalSpotData[WORLDLABS_MAX_LOCAL_LIGHTS];
		FVector4f LocalRectData[WORLDLABS_MAX_LOCAL_LIGHTS];
		FVector3f LocalWorldPos[WORLDLABS_MAX_LOCAL_LIGHTS];
	};

	struct FWorldLabsMeshShadowResources
	{
		FRDGTextureRef Atlas = nullptr;
		uint32 NumLocalShadowLights = 0;
		bool bEnabled = false;
		FMatrix44f DirWorldToClip = FMatrix44f::Identity;
		FMatrix44f LocalFaceWorldToClip[WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS * WORLDLABS_SHADOW_CUBE_FACES];
	};

	static FMatrix MakeNonReversedPerspective(float HalfFovRad, float Near, float Far)
	{
		const float Sy = 1.0f / FMath::Tan(HalfFovRad);
		FMatrix Proj = FMatrix::Identity;
		Proj.M[0][0] = Sy;
		Proj.M[1][1] = Sy;
		Proj.M[2][2] = Far / FMath::Max(Far - Near, 1.0e-3f);
		Proj.M[2][3] = 1.0f;
		Proj.M[3][2] = (-Near * Far) / FMath::Max(Far - Near, 1.0e-3f);
		Proj.M[3][3] = 0.0f;
		return Proj;
	}

	static FMatrix MakeNonReversedOrtho(float HalfExtent, float Near, float Far)
	{
		FMatrix Proj = FMatrix::Identity;
		const float Inv = 1.0f / FMath::Max(HalfExtent, 1.0f);
		Proj.M[0][0] = Inv;
		Proj.M[1][1] = Inv;
		Proj.M[2][2] = 1.0f / FMath::Max(Far - Near, 1.0e-3f);
		Proj.M[3][2] = -Near / FMath::Max(Far - Near, 1.0e-3f);
		Proj.M[3][3] = 1.0f;
		return Proj;
	}

	static FVector FaceForward(int32 Face)
	{
		static const FVector Axes[6] = {
			FVector(1, 0, 0), FVector(-1, 0, 0),
			FVector(0, 1, 0), FVector(0, -1, 0),
			FVector(0, 0, 1), FVector(0, 0, -1)
		};
		return Axes[Face];
	}

	static FVector FaceUp(int32 Face)
	{
		static const FVector Ups[6] = {
			FVector(0, -1, 0), FVector(0, -1, 0),
			FVector(0, 0, 1), FVector(0, 0, -1),
			FVector(0, -1, 0), FVector(0, -1, 0)
		};
		return Ups[Face];
	}

	static FWorldLabsRelightLights GatherRelightLights(const FSceneView& View, bool bSceneRelight)
	{
		FWorldLabsRelightLights Lights;
		FMemory::Memzero(&Lights, sizeof(Lights));
		Lights.DirDirection = FVector3f(0.f, 0.f, 1.f);
		for (int32 i = 0; i < WORLDLABS_MAX_LOCAL_LIGHTS; ++i)
		{
			Lights.LocalSpotData[i] = FVector4f(0.f, 0.f, 0.f, -1.f);
			Lights.LocalRectData[i] = FVector4f::Zero();
		}

		if (!View.bIsViewInfo)
		{
			return Lights;
		}

		const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(View);
		if (ViewInfo.CachedViewUniformShaderParameters)
		{
			const FViewUniformShaderParameters& VP = *ViewInfo.CachedViewUniformShaderParameters;
			Lights.DirDirection = VP.DirectionalLightDirection;
			Lights.DirColor = FVector3f(VP.DirectionalLightColor);
			Lights.SkyColor = FVector3f(VP.SkyLightColor);
		}

		if (!bSceneRelight || !View.Family || !View.Family->Scene)
		{
			return Lights;
		}

		FScene* Scene = View.Family->Scene->GetRenderScene();
		if (!Scene)
		{
			return Lights;
		}

		const FVector PreViewTranslation = View.ViewMatrices.GetPreViewTranslation();

		struct FLocalLightCand
		{
			float DistSq = 0.f;
			FVector4f PosInvRadius = FVector4f::Zero();
			FVector4f ColorFalloff = FVector4f::Zero();
			FVector4f SpotData = FVector4f(0.f, 0.f, 0.f, -1.f);
			FVector4f RectData = FVector4f::Zero();
			FVector3f WorldPos = FVector3f::ZeroVector;
		};
		TArray<FLocalLightCand, TInlineAllocator<32>> Cands;

		for (const FLightSceneInfoCompact& Compact : Scene->Lights)
		{
			const FLightSceneInfo* LightInfo = Compact.LightSceneInfo;
			if (!LightInfo)
			{
				continue;
			}
			const FLightSceneProxy* Proxy = LightInfo->Proxy;
			if (!Proxy)
			{
				continue;
			}
			const uint8 Type = Proxy->GetLightType();
			if (Type == LightType_Directional)
			{
				continue;
			}

			FLightRenderParameters LP;
			Proxy->GetLightShaderParameters(LP);
			if (LP.InvRadius <= 0.0f)
			{
				continue;
			}

			const FVector Translated = LP.WorldPosition + PreViewTranslation;
			FLocalLightCand Cand;
			Cand.DistSq = FVector::DistSquared(LP.WorldPosition, View.ViewLocation);
			Cand.PosInvRadius = FVector4f(FVector3f(Translated), LP.InvRadius);
			const float Falloff = Proxy->IsInverseSquared() ? 0.0f : LP.FalloffExponent;
			const float DiffuseScale = FMath::Max(LP.DiffuseScale, 0.0f);
			Cand.ColorFalloff = FVector4f(
				FVector3f(LP.Color.R, LP.Color.G, LP.Color.B) * DiffuseScale,
				Falloff);
			if (Type == LightType_Spot)
			{
				const float CosOuter = LP.SpotAngles.X;
				const float InvCone = FMath::Max(LP.SpotAngles.Y, 1.0e-3f);
				Cand.SpotData = FVector4f(LP.Direction * InvCone, CosOuter);
			}
			else if (Type == LightType_Rect)
			{
				const float HalfW = FMath::Max(LP.SourceRadius, 1.0f);
				const float HalfH = FMath::Max(LP.SourceLength, 1.0f);
				const FVector3f Dir = LP.Direction.GetSafeNormal();
				FVector3f Tan = LP.Tangent.GetSafeNormal();
				if (Tan.IsNearlyZero())
				{
					Tan = FVector3f::CrossProduct(Dir, FVector3f::UpVector).GetSafeNormal();
					if (Tan.IsNearlyZero())
					{
						Tan = FVector3f::CrossProduct(Dir, FVector3f::ForwardVector).GetSafeNormal();
					}
				}
				Cand.SpotData = FVector4f(Dir, -2.f);
				Cand.RectData = FVector4f(Tan * HalfW, HalfH);
				// GetLightShaderParameters divides color by 0.5*W*H; undo so closest-point 1/r^2 matches point lights.
				const float AreaDenom = FMath::Max(2.0f * HalfW * HalfH, 1.0f);
				Cand.ColorFalloff = FVector4f(
					FVector3f(LP.Color.R, LP.Color.G, LP.Color.B) * DiffuseScale * AreaDenom,
					Falloff);
			}
			Cand.WorldPos = FVector3f(LP.WorldPosition);
			Cands.Add(Cand);
		}

		Cands.Sort([](const FLocalLightCand& A, const FLocalLightCand& B)
		{
			return A.DistSq < B.DistSq;
		});

		Lights.NumLocal = FMath::Min(static_cast<uint32>(Cands.Num()), static_cast<uint32>(WORLDLABS_MAX_LOCAL_LIGHTS));
		for (uint32 i = 0; i < Lights.NumLocal; ++i)
		{
			Lights.LocalPosInvRadius[i] = Cands[i].PosInvRadius;
			Lights.LocalColorFalloff[i] = Cands[i].ColorFalloff;
			Lights.LocalSpotData[i] = Cands[i].SpotData;
			Lights.LocalRectData[i] = Cands[i].RectData;
			Lights.LocalWorldPos[i] = Cands[i].WorldPos;
		}
		return Lights;
	}

	static void RasterizeCollisionShadowSlice(
		FRDGBuilder& GraphBuilder,
		FRDGTextureRef Atlas,
		FRDGTextureRef ScratchDepth,
		int32 Slice,
		const FWorldLabsSplatDeferredDraw& Draw,
		const FMatrix44f& WorldToClip,
		const FVector3f& LightWorldPos,
		float LightInvRadius,
		uint32 ShadowDepthMode,
		int32 ShadowSize,
		uint32 NumTriangles)
	{
		FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIFeatureLevel);
		TShaderMapRef<FWorldLabsSplatShadowVS> VertexShader(ShaderMap);
		TShaderMapRef<FWorldLabsSplatShadowPS> PixelShader(ShaderMap);

		FWorldLabsSplatShadowPassParameters* PassParameters =
			GraphBuilder.AllocParameters<FWorldLabsSplatShadowPassParameters>();
		PassParameters->CollisionPositionBuffer = Draw.CollisionPositionSRV;
		PassParameters->CollisionIndexBuffer = Draw.CollisionIndexSRV;
		PassParameters->LocalToWorld = Draw.CollisionLocalToWorld;
		PassParameters->WorldToClip = WorldToClip;
		PassParameters->LightWorldPos = LightWorldPos;
		PassParameters->LightInvRadius = LightInvRadius;
		PassParameters->ShadowDepthMode = ShadowDepthMode;
		PassParameters->RenderTargets.Output[0] = FRenderTargetBinding(
			Atlas, ERenderTargetLoadAction::ELoad, 0, Slice);
		PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(
			ScratchDepth,
			ERenderTargetLoadAction::EClear,
			ERenderTargetLoadAction::ENoAction,
			FExclusiveDepthStencil::DepthWrite_StencilNop);

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("WorldLabsSplat_MeshShadowSlice(%d)", Slice),
			PassParameters,
			ERDGPassFlags::Raster,
			[VertexShader, PixelShader, PassParameters, ShadowSize, NumTriangles](FRHICommandList& RHICmdList)
			{
				RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, static_cast<float>(ShadowSize), static_cast<float>(ShadowSize), 1.0f);

				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<true, CF_LessEqual>::GetRHI();
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				GraphicsPSOInit.PrimitiveType = PT_TriangleList;
				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *PassParameters);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *PassParameters);
				RHICmdList.DrawPrimitive(0, NumTriangles, 1);
			});
	}

	static FWorldLabsMeshShadowResources RenderCollisionMeshShadows(
		FRDGBuilder& GraphBuilder,
		const FSceneView& View,
		const FWorldLabsSplatDeferredDraw& Draw,
		const FWorldLabsRelightLights& Lights)
	{
		FWorldLabsMeshShadowResources Out;
		for (int32 i = 0; i < WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS * WORLDLABS_SHADOW_CUBE_FACES; ++i)
		{
			Out.LocalFaceWorldToClip[i] = FMatrix44f::Identity;
		}

		const bool bWant = Draw.bSceneRelight
			&& Draw.bUseMeshShadows
			&& Draw.CollisionPositionSRV
			&& Draw.CollisionIndexSRV
			&& Draw.CollisionNumIndices >= 3
			&& CVarWorldLabsMeshShadows.GetValueOnRenderThread() != 0
			&& CVarWorldLabsMeshLighting.GetValueOnRenderThread() == 0;

		const int32 ShadowSize = FMath::Clamp(CVarWorldLabsMeshShadowSize.GetValueOnRenderThread(), 64, 2048);
		const uint32 MaxLocalShadow = FMath::Clamp<uint32>(
			static_cast<uint32>(CVarWorldLabsMeshShadowLights.GetValueOnRenderThread()),
			0u,
			static_cast<uint32>(WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS));

		if (!bWant)
		{
			FRDGTextureDesc DummyDesc = FRDGTextureDesc::Create2DArray(
				FIntPoint(1, 1),
				PF_R16F,
				FClearValueBinding(FLinearColor::White),
				TexCreate_ShaderResource | TexCreate_RenderTargetable | TexCreate_TargetArraySlicesIndependently,
				/*ArraySize=*/1);
			Out.Atlas = GraphBuilder.CreateTexture(DummyDesc, TEXT("WL_DummyMeshShadow"));
			AddClearRenderTargetPass(GraphBuilder, Out.Atlas, FLinearColor::White);
			return Out;
		}

		FRDGTextureDesc AtlasDesc = FRDGTextureDesc::Create2DArray(
			FIntPoint(ShadowSize, ShadowSize),
			PF_R16F,
			FClearValueBinding(FLinearColor::White),
			TexCreate_ShaderResource | TexCreate_RenderTargetable | TexCreate_TargetArraySlicesIndependently,
			static_cast<uint16>(WORLDLABS_SHADOW_ATLAS_SLICES));
		Out.Atlas = GraphBuilder.CreateTexture(AtlasDesc, TEXT("WL_CollisionMeshShadowAtlas"));
		{
			FRDGTextureClearInfo ClearInfo;
			ClearInfo.ClearColor = FLinearColor::White;
			ClearInfo.FirstSliceIndex = 0;
			ClearInfo.NumSlices = static_cast<uint32>(WORLDLABS_SHADOW_ATLAS_SLICES);
			AddClearRenderTargetPass(GraphBuilder, Out.Atlas, ClearInfo);
		}

		FRDGTextureDesc DepthDesc = FRDGTextureDesc::Create2D(
			FIntPoint(ShadowSize, ShadowSize),
			PF_DepthStencil,
			FClearValueBinding(1.0f, 0),
			TexCreate_DepthStencilTargetable);
		FRDGTextureRef ScratchDepth = GraphBuilder.CreateTexture(DepthDesc, TEXT("WL_CollisionMeshShadowDepth"));

		const uint32 NumTriangles = Draw.CollisionNumIndices / 3;
		Out.bEnabled = true;

		static bool bLoggedShadows = false;
		if (!bLoggedShadows)
		{
			bLoggedShadows = true;
			UE_LOG(LogWorldLabsDeferred, Log,
				TEXT("Collision mesh shadows: tris=%u size=%d localLights=%u"),
				NumTriangles, ShadowSize, FMath::Min(Lights.NumLocal, MaxLocalShadow));
		}

		const FMatrix CollisionL2W(Draw.CollisionLocalToWorld);
		const FBoxSphereBounds WorldBounds = Draw.CollisionLocalBounds.TransformBy(CollisionL2W);
		const FVector Center = WorldBounds.Origin;
		const float Radius = FMath::Max(WorldBounds.SphereRadius, 50.0f);

		const float DirLum = FMath::Max3(Lights.DirColor.X, Lights.DirColor.Y, Lights.DirColor.Z);
		if (DirLum > 1.0e-4f)
		{
			FVector ToLight = FVector(Lights.DirDirection);
			if (ToLight.SizeSquared() < 1.0e-6)
			{
				ToLight = FVector::UpVector;
			}
			ToLight.Normalize();
			const FVector Forward = -ToLight;
			const FVector Up = FMath::Abs(Forward.Z) > 0.99 ? FVector::YAxisVector : FVector::UpVector;
			const float Padding = Radius * 0.15f + 50.0f;
			const FVector Eye = Center - Forward * (Radius + Padding);
			const float Near = 1.0f;
			const float Far = (Radius + Padding) * 2.0f + 100.0f;
			const FMatrix WorldToClip = FLookAtMatrix(Eye, Center, Up) * MakeNonReversedOrtho(Radius + Padding, Near, Far);
			Out.DirWorldToClip = FMatrix44f(WorldToClip);

			RasterizeCollisionShadowSlice(
				GraphBuilder, Out.Atlas, ScratchDepth, 0, Draw,
				Out.DirWorldToClip, FVector3f(Eye), 1.0f / Far, /*ShadowDepthMode=*/1, ShadowSize, NumTriangles);
		}

		Out.NumLocalShadowLights = FMath::Min(Lights.NumLocal, MaxLocalShadow);
		for (uint32 LightIndex = 0; LightIndex < Out.NumLocalShadowLights; ++LightIndex)
		{
			const FVector Eye(Lights.LocalWorldPos[LightIndex]);
			const float InvRadius = Lights.LocalPosInvRadius[LightIndex].W;
			const float LightRadius = InvRadius > 1.0e-6f ? (1.0f / InvRadius) : Radius;
			const float Near = FMath::Clamp(LightRadius * 0.002f, 1.0f, 20.0f);
			const float Far = FMath::Max(LightRadius, Near + 10.0f);
			const FMatrix Proj = MakeNonReversedPerspective(PI / 4.0f, Near, Far);

			for (int32 Face = 0; Face < WORLDLABS_SHADOW_CUBE_FACES; ++Face)
			{
				const FVector Forward = FaceForward(Face);
				const FVector Up = FaceUp(Face);
				const FMatrix WorldToClip = FLookAtMatrix(Eye, Eye + Forward, Up) * Proj;
				const int32 MatrixIndex = static_cast<int32>(LightIndex) * WORLDLABS_SHADOW_CUBE_FACES + Face;
				Out.LocalFaceWorldToClip[MatrixIndex] = FMatrix44f(WorldToClip);
				const int32 Slice = 1 + MatrixIndex;
				RasterizeCollisionShadowSlice(
					GraphBuilder, Out.Atlas, ScratchDepth, Slice, Draw,
					Out.LocalFaceWorldToClip[MatrixIndex],
					Lights.LocalWorldPos[LightIndex],
					InvRadius,
					/*ShadowDepthMode=*/0,
					ShadowSize,
					NumTriangles);
			}
		}

		return Out;
	}

static void FillAlbedoPassParameters(
	FWorldLabsSplatAlbedoPassParameters* PassParameters,
	const FSceneView& View,
	const FWorldLabsSplatDeferredDraw& Draw,
	const FIntRect& ViewRect,
	const FWorldLabsRelightLights& Lights,
	const FWorldLabsMeshShadowResources& Shadows,
	FRDGTextureRef MeshLightingTexture,
	bool bMeshLighting)
{
	PassParameters->PositionBuffer = Draw.PositionSRV;
	PassParameters->ScaleBuffer = Draw.ScaleSRV;
	PassParameters->RotationBuffer = Draw.RotationSRV;
	PassParameters->OpacityBuffer = Draw.OpacitySRV;
	PassParameters->SHBuffer = Draw.SHSRV;
	// NormalBuffer is required by the shader reflection; fall back to positions if missing.
	PassParameters->NormalBuffer = Draw.NormalSRV ? Draw.NormalSRV : Draw.PositionSRV;
	PassParameters->SortedIndexBuffer = Draw.SortedIndexSRV;
	PassParameters->NumPoints = static_cast<uint32>(Draw.NumPoints);
	PassParameters->SHDegree = Draw.SHDegree;
	PassParameters->SplatScale = Draw.SplatScale;
	PassParameters->OpacityScale = Draw.OpacityScale;
	PassParameters->LocalToWorld = Draw.LocalToWorld;
	// After-tonemap composite must use unjittered clip (no MV). Deferred inject runs in
	// BasePass alongside the proxy mesh — keep live jitter so albedo matches GBuffer depth/normals.
	const bool bUnjittered = !Draw.bDeferredInject
		&& CVarWorldLabsCompositeAfterTAA.GetValueOnRenderThread() != 0;
	const FMatrix TranslatedWorldToView = View.ViewMatrices.GetTranslatedViewMatrix();
	// ComputeProjectionNoAAMatrix subtracts the live jitter (more reliable than cached NoAA).
	const FMatrix ViewToClip = bUnjittered
		? View.ViewMatrices.ComputeProjectionNoAAMatrix()
		: View.ViewMatrices.GetViewToClip();
	PassParameters->TranslatedWorldToClip = FMatrix44f(TranslatedWorldToView * ViewToClip);
	PassParameters->TranslatedWorldToView = FMatrix44f(TranslatedWorldToView);
	PassParameters->ClipToTranslatedWorld = FMatrix44f((TranslatedWorldToView * ViewToClip).Inverse());
	PassParameters->PreViewTranslation = FVector3f(View.ViewMatrices.GetPreViewTranslation());
	PassParameters->TranslatedWorldCameraOrigin = FVector3f(
		View.ViewMatrices.GetViewOrigin() + View.ViewMatrices.GetPreViewTranslation());
	PassParameters->ViewRight = FVector3f(View.GetViewRight());
	PassParameters->ViewUp = FVector3f(View.GetViewUp());

	const FVector2f ViewSize(
		FMath::Max(64.0f, static_cast<float>(ViewRect.Width())),
		FMath::Max(64.0f, static_cast<float>(ViewRect.Height())));
	PassParameters->ViewSize = ViewSize;

	PassParameters->FocalLength = FVector2f(
		FMath::Abs(static_cast<float>(ViewToClip.M[0][0])) * ViewSize.X * 0.5f,
		FMath::Abs(static_cast<float>(ViewToClip.M[1][1])) * ViewSize.Y * 0.5f)
		* CVarWorldLabsFocalScale.GetValueOnRenderThread();
	PassParameters->Kernel2DSize = CVarWorldLabsKernel2D.GetValueOnRenderThread();
	PassParameters->MinPixelRadius = CVarWorldLabsMinPixelRadius.GetValueOnRenderThread();
	PassParameters->CoverageBoost = CVarWorldLabsCoverageBoost.GetValueOnRenderThread();
	PassParameters->MaxAnisotropy = CVarWorldLabsMaxAnisotropy.GetValueOnRenderThread();

	const int32 AntialiasOverride = CVarWorldLabsAntialiased.GetValueOnRenderThread();
	const bool bAntialiased = (AntialiasOverride < 0)
		? Draw.bAntialiased
		: (AntialiasOverride > 0);
	PassParameters->Antialiased = bAntialiased ? 1u : 0u;
	PassParameters->UseJacobian = CVarWorldLabsUseJacobian.GetValueOnRenderThread() > 0 ? 1u : 0u;
	PassParameters->PremultiplyAlpha = CVarWorldLabsPremultiplyAlpha.GetValueOnRenderThread() > 0 ? 1u : 0u;
	PassParameters->AlbedoMode = Draw.AlbedoMode;
	PassParameters->RelightMode = Draw.bSceneRelight ? 1u : 0u;
	PassParameters->bHasNormals = (Draw.bHasNormals && Draw.NormalSRV) ? 1u : 0u;
	PassParameters->AmbientResidual = Draw.AmbientResidual;
	PassParameters->AmbientScale = Draw.AmbientScale;
	PassParameters->DirectionalScale = Draw.DirectionalScale;
	PassParameters->LocalLightScale = Draw.LocalLightScale;
	PassParameters->LightExposure = CVarWorldLabsLightExposure.GetValueOnRenderThread();

	PassParameters->DirectionalLightDirection = Lights.DirDirection;
	PassParameters->DirectionalLightColor = Lights.DirColor;
	PassParameters->SkyLightColor = Lights.SkyColor;
	PassParameters->NumLocalLights = Lights.NumLocal;
	for (int32 i = 0; i < WORLDLABS_MAX_LOCAL_LIGHTS; ++i)
	{
		PassParameters->LocalLightPosInvRadius[i] = Lights.LocalPosInvRadius[i];
		PassParameters->LocalLightColorFalloff[i] = Lights.LocalColorFalloff[i];
		PassParameters->LocalLightSpotData[i] = Lights.LocalSpotData[i];
		PassParameters->LocalLightRectData[i] = Lights.LocalRectData[i];
	}

	PassParameters->MeshShadowAtlas = Shadows.Atlas;
	PassParameters->MeshShadowSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	PassParameters->MeshShadowsEnabled = Shadows.bEnabled ? 1u : 0u;
	PassParameters->NumLocalShadowLights = Shadows.NumLocalShadowLights;
	PassParameters->ShadowBiasCm = CVarWorldLabsMeshShadowBias.GetValueOnRenderThread();
	PassParameters->ShadowNormalBiasCm = CVarWorldLabsMeshShadowNormalBias.GetValueOnRenderThread();
	PassParameters->ShadowTexelSize = Shadows.bEnabled
		? (1.0f / FMath::Max(64.0f, static_cast<float>(CVarWorldLabsMeshShadowSize.GetValueOnRenderThread())))
		: 1.0f;
	PassParameters->DirWorldToClip = Shadows.DirWorldToClip;
	for (int32 i = 0; i < WORLDLABS_MAX_LOCAL_SHADOW_LIGHTS * WORLDLABS_SHADOW_CUBE_FACES; ++i)
	{
		PassParameters->LocalFaceWorldToClip[i] = Shadows.LocalFaceWorldToClip[i];
	}

	PassParameters->MeshLightingTexture = MeshLightingTexture;
	PassParameters->MeshLightingSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	PassParameters->MeshLightingMode = (bMeshLighting && Draw.bSceneRelight) ? 1u : 0u;
	{
		const FIntPoint Extent = MeshLightingTexture
			? MeshLightingTexture->Desc.Extent
			: FIntPoint(1, 1);
		PassParameters->LightingViewRectMin = FVector2f(0.f, 0.f);
		PassParameters->LightingInvViewSize = FVector2f(
			1.0f / FMath::Max(1.0f, static_cast<float>(Extent.X)),
			1.0f / FMath::Max(1.0f, static_cast<float>(Extent.Y)));
	}
	PassParameters->MeshAlbedo = FVector3f(0.5f, 0.5f, 0.5f);

	static bool bLoggedLocal = false;
	if (!bLoggedLocal && Lights.NumLocal > 0)
	{
		bLoggedLocal = true;
		UE_LOG(LogWorldLabsDeferred, Log,
			TEXT("Scene relight: gathered %u local lights (Point/Spot/Rect), meshShadows=%d meshLighting=%d."),
			Lights.NumLocal, Shadows.bEnabled ? 1 : 0, bMeshLighting ? 1 : 0);
	}

	static bool bLoggedProj = false;
	if (!bLoggedProj)
	{
		bLoggedProj = true;
		UE_LOG(LogTemp, Log,
			TEXT("WorldLabsSplat proj: ViewSize=%.0fx%.0f Focal=%.2f,%.2f FocalScale=%.3f M00=%.5f M11=%.5f NumPoints=%d Antialiased=%d"),
			ViewSize.X, ViewSize.Y,
			PassParameters->FocalLength.X, PassParameters->FocalLength.Y,
			CVarWorldLabsFocalScale.GetValueOnRenderThread(),
			ViewToClip.M[0][0], ViewToClip.M[1][1],
			Draw.NumPoints,
			PassParameters->Antialiased);
	}
}

static void CompositeSplatDraws(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FRenderTargetBindingSlots& TargetSlots,
	TConstArrayView<FWorldLabsSplatDeferredDraw> Draws,
	bool bDepthTest,
	const FIntRect& ViewRect)
{
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
	TShaderMapRef<FWorldLabsSplatAlbedoVS> VertexShader(ShaderMap);
	TShaderMapRef<FWorldLabsSplatAlbedoPS> PixelShader(ShaderMap);

	bool bAnyMeshLighting = false;
	if (CVarWorldLabsMeshLighting.GetValueOnRenderThread() != 0)
	{
		for (const FWorldLabsSplatDeferredDraw& Draw : Draws)
		{
			if (Draw.bSceneRelight)
			{
				bAnyMeshLighting = true;
				break;
			}
		}
	}

	FRDGTextureRef MeshLightingTexture = nullptr;
	if (FRDGTextureRef Dest = TargetSlots.Output[0].GetTexture())
	{
		if (bAnyMeshLighting)
		{
			FRDGTextureDesc CopyDesc = Dest->Desc;
			CopyDesc.Flags |= TexCreate_ShaderResource | TexCreate_RenderTargetable;
			MeshLightingTexture = GraphBuilder.CreateTexture(CopyDesc, TEXT("WL_MeshLighting"));
			AddCopyTexturePass(GraphBuilder, Dest, MeshLightingTexture);
		}
	}
	if (!MeshLightingTexture)
	{
		FRDGTextureDesc DummyDesc = FRDGTextureDesc::Create2D(
			FIntPoint(1, 1),
			PF_FloatRGBA,
			FClearValueBinding::White,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);
		MeshLightingTexture = GraphBuilder.CreateTexture(DummyDesc, TEXT("WL_DummyMeshLighting"));
		AddClearRenderTargetPass(GraphBuilder, MeshLightingTexture, FLinearColor::White);
		bAnyMeshLighting = false;
	}

	for (const FWorldLabsSplatDeferredDraw& Draw : Draws)
	{
		const FWorldLabsRelightLights Lights = GatherRelightLights(View, Draw.bSceneRelight);
		const FWorldLabsMeshShadowResources Shadows = RenderCollisionMeshShadows(GraphBuilder, View, Draw, Lights);

		FWorldLabsSplatAlbedoPassParameters* PassParameters =
			GraphBuilder.AllocParameters<FWorldLabsSplatAlbedoPassParameters>();
		FillAlbedoPassParameters(
			PassParameters, View, Draw, ViewRect, Lights, Shadows, MeshLightingTexture, bAnyMeshLighting);
		PassParameters->RenderTargets = TargetSlots;

		const int32 NumPoints = Draw.NumPoints;
		const bool bPremul = CVarWorldLabsPremultiplyAlpha.GetValueOnRenderThread() > 0;
		GraphBuilder.AddPass(
			RDG_EVENT_NAME("WorldLabsSplat_Composite(%d)", Draw.NumPoints),
			PassParameters,
			ERDGPassFlags::Raster,
			[VertexShader, PixelShader, PassParameters, NumPoints, ViewRect, bDepthTest, bPremul](FRHICommandList& RHICmdList)
			{
				RHICmdList.SetViewport(
					static_cast<float>(ViewRect.Min.X),
					static_cast<float>(ViewRect.Min.Y),
					0.0f,
					static_cast<float>(ViewRect.Max.X),
					static_cast<float>(ViewRect.Max.Y),
					1.0f);

				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				if (bPremul)
				{
					GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
				}
				else
				{
					GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI();
				}
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				if (bDepthTest)
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI();
				}
				else
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				}
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				GraphicsPSOInit.PrimitiveType = PT_TriangleList;
				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *PassParameters);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *PassParameters);
				RHICmdList.DrawPrimitive(0, 2, NumPoints);
			});
	}
}
} // namespace

void FWorldLabsSplatViewExtension::PostRenderBasePassDeferred_RenderThread(
	FRDGBuilder& GraphBuilder,
	FSceneView& InView,
	const FRenderTargetBindingSlots& RenderTargets,
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures)
{
	if (CVarWorldLabsDeferredRelight.GetValueOnRenderThread() == 0
		|| !WorldLabsCanDeferredGBufferInject())
	{
		return;
	}

	const TArray<FWorldLabsSplatDeferredDraw>& AllDraws = FWorldLabsSplatDeferredRegistry::Get().GetDraws_RenderThread();
	TArray<FWorldLabsSplatDeferredDraw, TInlineAllocator<4>> Draws;
	for (const FWorldLabsSplatDeferredDraw& Draw : AllDraws)
	{
		if (Draw.bDeferredInject)
		{
			Draws.Add(Draw);
		}
	}
	if (Draws.Num() == 0)
	{
		return;
	}

	const FIntRect ViewRect = InView.UnscaledViewRect;
	if (ViewRect.Width() <= 0 || ViewRect.Height() <= 0)
	{
		return;
	}

	FRDGTextureRef AlbedoTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			FIntPoint(ViewRect.Width(), ViewRect.Height()),
			PF_FloatRGBA,
			FClearValueBinding::Transparent,
			TexCreate_ShaderResource | TexCreate_RenderTargetable),
		TEXT("WL_SplatAlbedo"));
	AddClearRenderTargetPass(GraphBuilder, AlbedoTex, FLinearColor::Transparent);

	FRenderTargetBindingSlots AlbedoSlots;
	AlbedoSlots.Output[0] = FRenderTargetBinding(AlbedoTex, ERenderTargetLoadAction::ELoad);

	// Depth-test against BasePass depth so proxy occlusion matches (when depth is bound).
	bool bDepthTest = false;
	if (FRDGTexture* DepthTex = RenderTargets.DepthStencil.GetTexture())
	{
		AlbedoSlots.DepthStencil = FDepthStencilBinding(
			DepthTex,
			ERenderTargetLoadAction::ELoad,
			ERenderTargetLoadAction::ENoAction,
			FExclusiveDepthStencil::DepthRead_StencilNop);
		bDepthTest = true;
	}

	CompositeSplatDraws(GraphBuilder, InView, AlbedoSlots, Draws, bDepthTest, ViewRect);
	ViewAlbedoTextures.Add(InView.GetViewKey(), AlbedoTex);

	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(InView.GetFeatureLevel());
	TShaderMapRef<FWorldLabsSplatGBufferInjectPS> PixelShader(ShaderMap);

	static const auto CVarRelightDebug = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.WorldLabs.SplatRelightDebug"));
	const int32 RelightDebug = CVarRelightDebug ? CVarRelightDebug->GetValueOnRenderThread() : 0;

	FWorldLabsSplatGBufferInjectPS::FParameters* PassParameters =
		GraphBuilder.AllocParameters<FWorldLabsSplatGBufferInjectPS::FParameters>();
	PassParameters->SplatAlbedoTexture = AlbedoTex;
	PassParameters->SplatAlbedoSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	PassParameters->ViewRectMin = FVector2f(static_cast<float>(ViewRect.Min.X), static_cast<float>(ViewRect.Min.Y));
	PassParameters->InvViewSize = FVector2f(
		1.0f / FMath::Max(1.0f, static_cast<float>(ViewRect.Width())),
		1.0f / FMath::Max(1.0f, static_cast<float>(ViewRect.Height())));
	PassParameters->AmbientResidual = Draws[0].AmbientResidual;
	PassParameters->MinAlpha = CVarWorldLabsDeferredMinAlpha.GetValueOnRenderThread();
	// 0=normal inject, 3=albedo alpha viz (see WorldLabsSplatGBufferInject.usf), 4=basecolor viz
	PassParameters->DebugMode = (RelightDebug >= 3) ? static_cast<uint32>(RelightDebug) : 0u;

	// Shader writes SV_Target0..3 only. Binding the full BasePass slot count (often 5)
	// makes D3D12 CreateGraphicsPipelineState return E_INVALIDARG and fatal-crash.
	if (!RenderTargets.Output[0].GetTexture()
		|| !RenderTargets.Output[2].GetTexture()
		|| !RenderTargets.Output[3].GetTexture())
	{
		UE_LOG(LogWorldLabsDeferred, Warning,
			TEXT("GBuffer inject skipped — expected Emissive/GBufferB/GBufferC bindings missing."));
		return;
	}

	// Force ELoad so discarded pixels keep BasePass GBuffer (proxy mesh).
	PassParameters->RenderTargets.Output[0] = FRenderTargetBinding(
		RenderTargets.Output[0].GetTexture(), ERenderTargetLoadAction::ELoad);
	const FRDGTextureDesc DummyDesc = RenderTargets.Output[1].GetTexture()
		? RenderTargets.Output[1].GetTexture()->Desc
		: FRDGTextureDesc::Create2D(
			FIntPoint(ViewRect.Width(), ViewRect.Height()),
			PF_B8G8R8A8,
			FClearValueBinding::Black,
			TexCreate_RenderTargetable | TexCreate_ShaderResource);
	FRDGTextureRef DummyA = GraphBuilder.CreateTexture(DummyDesc, TEXT("WL_DummyGBufferA"));
	PassParameters->RenderTargets.Output[1] = FRenderTargetBinding(DummyA, ERenderTargetLoadAction::ENoAction);
	PassParameters->RenderTargets.Output[2] = FRenderTargetBinding(
		RenderTargets.Output[2].GetTexture(), ERenderTargetLoadAction::ELoad);
	PassParameters->RenderTargets.Output[3] = FRenderTargetBinding(
		RenderTargets.Output[3].GetTexture(), ERenderTargetLoadAction::ELoad);

	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder,
		ShaderMap,
		RDG_EVENT_NAME("WorldLabsSplat_GBufferInject"),
		PixelShader,
		PassParameters,
		ViewRect,
		TStaticBlendStateWriteMask<CW_RGBA, CW_NONE, CW_RGBA, CW_RGBA>::GetRHI(),
		TStaticRasterizerState<FM_Solid, CM_None, ERasterizerDepthClipMode::DepthClip, false>::GetRHI(),
		TStaticDepthStencilState<false, CF_Always>::GetRHI());
}

void FWorldLabsSplatViewExtension::PrePostProcessPass_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessingInputs& Inputs)
{
	// Default path composites after TSR (SubscribeToPostProcessingPass). Legacy path kept for A/B.
	if (CVarWorldLabsCompositeAfterTAA.GetValueOnRenderThread() != 0)
	{
		return;
	}
	if (CVarWorldLabsSplatComposite.GetValueOnRenderThread() == 0)
	{
		return;
	}
	// Deferred GBuffer inject already consumed these draws earlier this frame.
	if (ViewAlbedoTextures.Contains(InView.GetViewKey()))
	{
		return;
	}

	const TArray<FWorldLabsSplatDeferredDraw>& AllDraws = FWorldLabsSplatDeferredRegistry::Get().GetDraws_RenderThread();
	TArray<FWorldLabsSplatDeferredDraw, TInlineAllocator<4>> Draws;
	for (const FWorldLabsSplatDeferredDraw& Draw : AllDraws)
	{
		if (!Draw.bDeferredInject)
		{
			Draws.Add(Draw);
		}
	}
	if (Draws.Num() == 0)
	{
		return;
	}

	Inputs.Validate();
	FRDGTextureRef SceneColor = (*Inputs.SceneTextures)->SceneColorTexture;
	if (!SceneColor)
	{
		return;
	}

	const FIntRect ViewRect = InView.UnscaledViewRect;
	if (ViewRect.Width() <= 0 || ViewRect.Height() <= 0)
	{
		return;
	}

	FRenderTargetBindingSlots SceneColorSlots;
	SceneColorSlots.Output[0] = FRenderTargetBinding(SceneColor, ERenderTargetLoadAction::ELoad);

	const bool bDepthTest = CVarWorldLabsSplatDepthTest.GetValueOnRenderThread() != 0
		&& Inputs.ViewFamilyDepthTexture != nullptr;
	if (bDepthTest)
	{
		SceneColorSlots.DepthStencil = FDepthStencilBinding(
			Inputs.ViewFamilyDepthTexture,
			ERenderTargetLoadAction::ELoad,
			ERenderTargetLoadAction::ENoAction,
			FExclusiveDepthStencil::DepthRead_StencilNop);
	}

	CompositeSplatDraws(GraphBuilder, InView, SceneColorSlots, Draws, bDepthTest, ViewRect);
}

void FWorldLabsSplatViewExtension::SubscribeToPostProcessingPass(
	EPostProcessingPass Pass,
	const FSceneView& InView,
	FPostProcessingPassDelegateArray& InOutPassCallbacks,
	bool bIsPassEnabled)
{
	const int32 CompositeMode = CVarWorldLabsCompositeAfterTAA.GetValueOnRenderThread();
	if (CompositeMode <= 0)
	{
		return;
	}
	if (CVarWorldLabsSplatComposite.GetValueOnRenderThread() == 0)
	{
		return;
	}
	if (ViewAlbedoTextures.Contains(InView.GetViewKey()))
	{
		return; // deferred inject path already handled this view
	}

	// Mode 2 (default): after tonemap so auto-exposure cannot slowly wash out splat coverage.
	// Mode 1: after TAA / before bloom (MotionBlur slot) — kept for A/B; AE fades alpha over time.
	const bool bSubscribe =
		(CompositeMode >= 2 && Pass == EPostProcessingPass::Tonemap && bIsPassEnabled)
		|| (CompositeMode == 1 && Pass == EPostProcessingPass::MotionBlur);

	if (bSubscribe)
	{
		InOutPassCallbacks.Add(FPostProcessingPassDelegate::CreateRaw(
			this, &FWorldLabsSplatViewExtension::CompositeAfterTemporalAA_RenderThread));
	}
}

FScreenPassTexture FWorldLabsSplatViewExtension::CompositeAfterTemporalAA_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FPostProcessMaterialInputs& Inputs)
{
	FScreenPassTextureSlice SceneColorSlice = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
	FScreenPassTexture SceneColor(SceneColorSlice);

	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget(SceneColor.Texture, SceneColor.ViewRect, View.GetOverwriteLoadAction());
	}
	else
	{
		AddDrawTexturePass(GraphBuilder, View, SceneColorSlice, Output);
	}

	const TArray<FWorldLabsSplatDeferredDraw>& AllDraws = FWorldLabsSplatDeferredRegistry::Get().GetDraws_RenderThread();
	TArray<FWorldLabsSplatDeferredDraw, TInlineAllocator<4>> Draws;
	for (const FWorldLabsSplatDeferredDraw& Draw : AllDraws)
	{
		if (!Draw.bDeferredInject)
		{
			Draws.Add(Draw);
		}
	}

	if (Draws.Num() > 0 && Output.IsValid() && Output.ViewRect.Width() > 0 && Output.ViewRect.Height() > 0)
	{
		FRenderTargetBindingSlots SceneColorSlots;
		SceneColorSlots.Output[0] = FRenderTargetBinding(Output.Texture, ERenderTargetLoadAction::ELoad);
		CompositeSplatDraws(
			GraphBuilder,
			View,
			SceneColorSlots,
			Draws,
			/*bDepthTest=*/false,
			Output.ViewRect);
	}

	return MoveTemp(Output);
}
