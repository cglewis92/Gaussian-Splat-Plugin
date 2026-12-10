#include "GaussianSplatMaterialUtils.h"
#include "Engine/Engine.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "MaterialDomain.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"

#if WITH_EDITOR
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionSubstrate.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsSplatMaterial, Log, All);

namespace WorldLabs
{
	namespace
	{
		// v11: Jacobian screen-space EWA + Unlit translucency lighting mode.
		static constexpr int32 GSplatMaterialVersion = 11;
		static const FName GSplatMaterialName(TEXT("M_WorldLabsGaussianSplat_v11"));
		static const TCHAR* GSplatMaterialAssetPath =
			TEXT("/WorldLabsSplat/Materials/M_WorldLabsGaussianSplat_v11.M_WorldLabsGaussianSplat_v11");
		static TStrongObjectPtr<UMaterialInterface> GWorldLabsSplatMaterial;
		static TStrongObjectPtr<UMaterialInterface> GWorldLabsProxyMeshMaterial;
		static TStrongObjectPtr<UMaterialInterface> GWorldLabsShadowReceiverMaterial;
		static bool GCreatingSplatMaterial = false;
		static bool GCreatingProxyMaterial = false;
		static bool GCreatingReceiverMaterial = false;

		static bool IsValidUnlitSplatMaterial(UMaterialInterface* MI)
		{
			const UMaterial* M = MI ? MI->GetMaterial() : nullptr;
			if (!M || M->IsDefaultMaterial())
			{
				return false;
			}

			const bool bUnlit = M->GetShadingModels().HasShadingModel(MSM_Unlit);
			const bool bTranslucent = IsTranslucentBlendMode(M->GetBlendMode());
			const bool bNiagaraSprites = M->GetUsageByFlag(MATUSAGE_NiagaraSprites);
			return bUnlit && bTranslucent && bNiagaraSprites;
		}

#if WITH_EDITOR
		static void ConnectRgb(FExpressionInput& Input, UMaterialExpression* Expr)
		{
			FExpressionOutput& RGB = Expr->GetOutputs()[0];
			Input.Expression = Expr;
			Input.OutputIndex = 0;
			Input.Mask = RGB.Mask;
			Input.MaskR = RGB.MaskR;
			Input.MaskG = RGB.MaskG;
			Input.MaskB = RGB.MaskB;
			Input.MaskA = 0;
		}

		static void ConnectAlpha(FExpressionInput& Input, UMaterialExpressionVertexColor* VertexColor)
		{
			Input.Expression = VertexColor;
			Input.OutputIndex = 4; // A
		}

		static void ConnectExpr(FExpressionInput& Input, UMaterialExpression* Expr)
		{
			Input.Expression = Expr;
			Input.OutputIndex = 0;
		}

		/**
		 * Unlit translucent splat material (Substrate-correct):
		 *   UnlitBSDF.Emissive = VertexColor.rgb
		 *   CoverageWeight = VertexColor.a
		 * Custom lighting is computed in the VF and written into VertexColor.
		 */
		static UMaterialInterface* CreateUnlitSplatMaterial()
		{
			if (GWorldLabsSplatMaterial.IsValid() && IsValidUnlitSplatMaterial(GWorldLabsSplatMaterial.Get()))
			{
				return GWorldLabsSplatMaterial.Get();
			}

			if (GCreatingSplatMaterial)
			{
				return UMaterial::GetDefaultMaterial(MD_Surface);
			}

			TGuardValue<bool> Guard(GCreatingSplatMaterial, true);
			GWorldLabsSplatMaterial.Reset();

			UObject* Outer = GetTransientPackage();
			FName ObjectName = GSplatMaterialName;
			TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("WorldLabsSplat"));
			UPackage* ContentPackage = nullptr;
			if (Plugin.IsValid())
			{
				const FString PackageName = TEXT("/WorldLabsSplat/Materials/M_WorldLabsGaussianSplat_v11");
				ContentPackage = CreatePackage(*PackageName);
				if (ContentPackage)
				{
					ContentPackage->FullyLoad();
					if (UMaterialInterface* Existing = FindObject<UMaterialInterface>(ContentPackage, TEXT("M_WorldLabsGaussianSplat_v11")))
					{
						if (IsValidUnlitSplatMaterial(Existing))
						{
							GWorldLabsSplatMaterial.Reset(Existing);
							return Existing;
						}
						UE_LOG(LogWorldLabsSplatMaterial, Warning,
							TEXT("Rebuilding stale splat material %s."), *Existing->GetPathName());
					}
					Outer = ContentPackage;
					ObjectName = FName(TEXT("M_WorldLabsGaussianSplat_v11"));
				}
			}

			UMaterial* Mat = NewObject<UMaterial>(
				Outer,
				ObjectName,
				RF_Public | RF_Standalone | (ContentPackage ? RF_MarkAsRootSet : (RF_Transient | RF_MarkAsRootSet)));
			Mat->MaterialDomain = MD_Surface;
			Mat->BlendMode = BLEND_Translucent;
			Mat->SetShadingModel(MSM_Unlit);
			Mat->TwoSided = true;
			Mat->bIsThinSurface = false;
			Mat->TranslucencyLightingMode = TLM_VolumetricNonDirectional;
			Mat->bDisableDepthTest = false;
			Mat->bWriteOnlyAlpha = false;
			Mat->OpacityMaskClipValue = 0.0f;
			Mat->bAutomaticallySetUsageInEditor = true;
			Mat->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);

			GWorldLabsSplatMaterial.Reset(Mat);

			UMaterialExpressionVertexColor* VertexColor = NewObject<UMaterialExpressionVertexColor>(Mat);
			Mat->GetExpressionCollection().AddExpression(VertexColor);

			// Substrate: UnlitBSDF emissive + Coverage Weight (legacy Opacity pin is not enough).
			UMaterialExpressionSubstrateUnlitBSDF* UnlitBsdf = NewObject<UMaterialExpressionSubstrateUnlitBSDF>(Mat);
			Mat->GetExpressionCollection().AddExpression(UnlitBsdf);
			ConnectRgb(UnlitBsdf->EmissiveColor, VertexColor);

			UMaterialExpressionSubstrateWeight* Coverage = NewObject<UMaterialExpressionSubstrateWeight>(Mat);
			Mat->GetExpressionCollection().AddExpression(Coverage);
			ConnectExpr(Coverage->A, UnlitBsdf);
			ConnectAlpha(Coverage->Weight, VertexColor);

			UMaterialEditorOnlyData* EditorOnly = Mat->GetEditorOnlyData();
			EditorOnly->FrontMaterial.Expression = Coverage;
			// Legacy pins (non-Substrate / fallback compile paths).
			ConnectRgb(EditorOnly->EmissiveColor, VertexColor);
			ConnectAlpha(EditorOnly->Opacity, VertexColor);

			Mat->UpdateCachedExpressionData();
			Mat->ForceRecompileForRendering();

			UE_LOG(LogWorldLabsSplatMaterial, Log,
				TEXT("Created unlit emissive splat material v%d (UnlitBSDF + Coverage; VF→VertexColor→Emissive)"),
				GSplatMaterialVersion);

			if (ContentPackage && Plugin.IsValid())
			{
				Mat->MarkPackageDirty();
				FAssetRegistryModule::AssetCreated(Mat);
				const FString FileName = FPaths::Combine(
					Plugin->GetContentDir(),
					TEXT("Materials"),
					TEXT("M_WorldLabsGaussianSplat_v11.uasset"));
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);
				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				const bool bSaved = UPackage::SavePackage(ContentPackage, Mat, *FileName, SaveArgs);
				if (bSaved)
				{
					UE_LOG(LogWorldLabsSplatMaterial, Log, TEXT("Saved splat material to %s"), *FileName);
				}
				else
				{
					UE_LOG(LogWorldLabsSplatMaterial, Warning, TEXT("Failed to save splat material to %s"), *FileName);
				}
			}

			return Mat;
		}
#endif

		static UMaterialInterface* TryLoadCookedSplatMaterial()
		{
			if (UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, GSplatMaterialAssetPath))
			{
				if (IsValidUnlitSplatMaterial(Loaded))
				{
					UE_LOG(LogWorldLabsSplatMaterial, Log, TEXT("Loaded cooked splat material: %s"), GSplatMaterialAssetPath);
#if WITH_EDITOR
					// Ensure VF math changes (WORLD_LABS_SPLAT_SHADER_REV) rebuild material shader maps.
					if (UMaterial* Mat = Loaded->GetMaterial())
					{
						Mat->ForceRecompileForRendering();
					}
#endif
					return Loaded;
				}
				UE_LOG(LogWorldLabsSplatMaterial, Warning,
					TEXT("Ignoring cooked splat material %s — failed unlit validation."),
					GSplatMaterialAssetPath);
			}
			return nullptr;
		}

#if WITH_EDITOR
		/** Opaque DefaultLit, near-black BaseColor — Volinga-style proxy for GBuffer normals. */
		static UMaterialInterface* CreateProxyMeshMaterial()
		{
			if (GWorldLabsProxyMeshMaterial.IsValid())
			{
				return GWorldLabsProxyMeshMaterial.Get();
			}
			if (GCreatingProxyMaterial)
			{
				return UMaterial::GetDefaultMaterial(MD_Surface);
			}

			TGuardValue<bool> Guard(GCreatingProxyMaterial, true);

			const FName ProxyName(TEXT("M_WorldLabsProxyMesh_v1"));
			UObject* Outer = GetTransientPackage();
			UPackage* ContentPackage = nullptr;
			TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("WorldLabsSplat"));
			if (Plugin.IsValid())
			{
				ContentPackage = CreatePackage(TEXT("/WorldLabsSplat/Materials/M_WorldLabsProxyMesh_v1"));
				if (ContentPackage)
				{
					ContentPackage->FullyLoad();
					if (UMaterialInterface* Existing = FindObject<UMaterialInterface>(ContentPackage, TEXT("M_WorldLabsProxyMesh_v1")))
					{
						GWorldLabsProxyMeshMaterial.Reset(Existing);
						return Existing;
					}
					Outer = ContentPackage;
				}
			}

			UMaterial* Mat = NewObject<UMaterial>(
				Outer,
				ProxyName,
				RF_Public | RF_Standalone | (ContentPackage ? RF_MarkAsRootSet : (RF_Transient | RF_MarkAsRootSet)));
			Mat->MaterialDomain = MD_Surface;
			Mat->BlendMode = BLEND_Opaque;
			Mat->SetShadingModel(MSM_DefaultLit);
			Mat->TwoSided = true;

			UMaterialExpressionConstant3Vector* Black = NewObject<UMaterialExpressionConstant3Vector>(Mat);
			Mat->GetExpressionCollection().AddExpression(Black);
			Black->Constant = FLinearColor(0.001f, 0.001f, 0.001f);

			UMaterialExpressionConstant* Rough = NewObject<UMaterialExpressionConstant>(Mat);
			Mat->GetExpressionCollection().AddExpression(Rough);
			Rough->R = 1.0f;

			UMaterialExpressionSubstrateShadingModels* Shading = NewObject<UMaterialExpressionSubstrateShadingModels>(Mat);
			Mat->GetExpressionCollection().AddExpression(Shading);
			Shading->ShadingModelOverride = MSM_DefaultLit;
			ConnectRgb(Shading->BaseColor, Black);
			Shading->Roughness.Expression = Rough;
			Shading->Roughness.OutputIndex = 0;

			UMaterialEditorOnlyData* EditorOnly = Mat->GetEditorOnlyData();
			EditorOnly->FrontMaterial.Expression = Shading;
			ConnectRgb(EditorOnly->BaseColor, Black);
			EditorOnly->Roughness.Expression = Rough;
			EditorOnly->Roughness.OutputIndex = 0;

			Mat->UpdateCachedExpressionData();
			Mat->ForceRecompileForRendering();
			GWorldLabsProxyMeshMaterial.Reset(Mat);

			UE_LOG(LogWorldLabsSplatMaterial, Log, TEXT("Created proxy mesh material (Opaque DefaultLit black for GBuffer normals)"));

			if (ContentPackage && Plugin.IsValid())
			{
				Mat->MarkPackageDirty();
				FAssetRegistryModule::AssetCreated(Mat);
				const FString FileName = FPaths::Combine(Plugin->GetContentDir(), TEXT("Materials"), TEXT("M_WorldLabsProxyMesh_v1.uasset"));
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);
				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				UPackage::SavePackage(ContentPackage, Mat, *FileName, SaveArgs);
			}

			return Mat;
		}

		/** Opaque DefaultLit mid-gray — Unreal lights this like a placed collision mesh. */
		static UMaterialInterface* CreateShadowReceiverMaterial()
		{
			if (GWorldLabsShadowReceiverMaterial.IsValid())
			{
				return GWorldLabsShadowReceiverMaterial.Get();
			}
			if (GCreatingReceiverMaterial)
			{
				return UMaterial::GetDefaultMaterial(MD_Surface);
			}

			TGuardValue<bool> Guard(GCreatingReceiverMaterial, true);

			const FName ReceiverName(TEXT("M_WorldLabsShadowReceiver_v1"));
			UObject* Outer = GetTransientPackage();
			UPackage* ContentPackage = nullptr;
			TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("WorldLabsSplat"));
			if (Plugin.IsValid())
			{
				ContentPackage = CreatePackage(TEXT("/WorldLabsSplat/Materials/M_WorldLabsShadowReceiver_v1"));
				if (ContentPackage)
				{
					ContentPackage->FullyLoad();
					if (UMaterialInterface* Existing = FindObject<UMaterialInterface>(ContentPackage, TEXT("M_WorldLabsShadowReceiver_v1")))
					{
						GWorldLabsShadowReceiverMaterial.Reset(Existing);
						return Existing;
					}
					Outer = ContentPackage;
				}
			}

			UMaterial* Mat = NewObject<UMaterial>(
				Outer,
				ReceiverName,
				RF_Public | RF_Standalone | (ContentPackage ? RF_MarkAsRootSet : (RF_Transient | RF_MarkAsRootSet)));
			Mat->MaterialDomain = MD_Surface;
			Mat->BlendMode = BLEND_Opaque;
			Mat->SetShadingModel(MSM_DefaultLit);
			Mat->TwoSided = false;

			UMaterialExpressionConstant3Vector* Gray = NewObject<UMaterialExpressionConstant3Vector>(Mat);
			Mat->GetExpressionCollection().AddExpression(Gray);
			Gray->Constant = FLinearColor(0.5f, 0.5f, 0.5f);

			UMaterialExpressionConstant* Rough = NewObject<UMaterialExpressionConstant>(Mat);
			Mat->GetExpressionCollection().AddExpression(Rough);
			Rough->R = 1.0f;

			UMaterialExpressionConstant* Spec = NewObject<UMaterialExpressionConstant>(Mat);
			Mat->GetExpressionCollection().AddExpression(Spec);
			Spec->R = 0.0f;

			UMaterialExpressionSubstrateShadingModels* Shading = NewObject<UMaterialExpressionSubstrateShadingModels>(Mat);
			Mat->GetExpressionCollection().AddExpression(Shading);
			Shading->ShadingModelOverride = MSM_DefaultLit;
			ConnectRgb(Shading->BaseColor, Gray);
			Shading->Roughness.Expression = Rough;
			Shading->Roughness.OutputIndex = 0;
			Shading->Specular.Expression = Spec;
			Shading->Specular.OutputIndex = 0;

			UMaterialEditorOnlyData* EditorOnly = Mat->GetEditorOnlyData();
			EditorOnly->FrontMaterial.Expression = Shading;
			ConnectRgb(EditorOnly->BaseColor, Gray);
			EditorOnly->Roughness.Expression = Rough;
			EditorOnly->Roughness.OutputIndex = 0;
			EditorOnly->Specular.Expression = Spec;
			EditorOnly->Specular.OutputIndex = 0;

			Mat->UpdateCachedExpressionData();
			Mat->ForceRecompileForRendering();
			GWorldLabsShadowReceiverMaterial.Reset(Mat);

			UE_LOG(LogWorldLabsSplatMaterial, Log,
				TEXT("Created shadow receiver material (Opaque DefaultLit gray for UE mesh lighting)"));

			if (ContentPackage && Plugin.IsValid())
			{
				Mat->MarkPackageDirty();
				FAssetRegistryModule::AssetCreated(Mat);
				const FString FileName = FPaths::Combine(
					Plugin->GetContentDir(), TEXT("Materials"), TEXT("M_WorldLabsShadowReceiver_v1.uasset"));
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);
				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				UPackage::SavePackage(ContentPackage, Mat, *FileName, SaveArgs);
			}

			return Mat;
		}
#endif
	}

	UMaterialInterface* GetSplatDisplayMaterial()
	{
		if (GWorldLabsSplatMaterial.IsValid() && IsValidUnlitSplatMaterial(GWorldLabsSplatMaterial.Get()))
		{
			return GWorldLabsSplatMaterial.Get();
		}

		if (GWorldLabsSplatMaterial.IsValid())
		{
			GWorldLabsSplatMaterial.Reset();
		}

		if (GCreatingSplatMaterial)
		{
			return UMaterial::GetDefaultMaterial(MD_Surface);
		}

		if (UMaterialInterface* Cooked = TryLoadCookedSplatMaterial())
		{
			GWorldLabsSplatMaterial.Reset(Cooked);
			return Cooked;
		}

#if WITH_EDITOR
		if (UMaterialInterface* Created = CreateUnlitSplatMaterial())
		{
			return Created;
		}
#endif

		UE_LOG(LogWorldLabsSplatMaterial, Warning,
			TEXT("No splat material available (missing %s)."),
			GSplatMaterialAssetPath);

		return UMaterial::GetDefaultMaterial(MD_Surface);
	}

	UMaterialInterface* ResolveSplatMaterial(UMaterialInterface* Requested)
	{
		if (!Requested)
		{
			return GetSplatDisplayMaterial();
		}

		const UMaterial* Base = Requested->GetMaterial();
		if (!Base)
		{
			return GetSplatDisplayMaterial();
		}

		if (Base->GetUsageByFlag(MATUSAGE_NiagaraSprites)
			&& Base->GetShadingModels().HasShadingModel(MSM_Unlit)
			&& IsTranslucentBlendMode(Base->GetBlendMode())
			&& !Base->IsDefaultMaterial())
		{
			return Requested;
		}

		return GetSplatDisplayMaterial();
	}

	UMaterialInterface* GetProxyMeshMaterial()
	{
		if (GWorldLabsProxyMeshMaterial.IsValid())
		{
			return GWorldLabsProxyMeshMaterial.Get();
		}

		if (UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(
			nullptr,
			TEXT("/WorldLabsSplat/Materials/M_WorldLabsProxyMesh_v1.M_WorldLabsProxyMesh_v1")))
		{
			GWorldLabsProxyMeshMaterial.Reset(Loaded);
			return Loaded;
		}

#if WITH_EDITOR
		if (UMaterialInterface* Created = CreateProxyMeshMaterial())
		{
			return Created;
		}
#endif

		UE_LOG(LogWorldLabsSplatMaterial, Warning, TEXT("Proxy mesh material unavailable — using default surface."));
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}

	UMaterialInterface* GetShadowReceiverMaterial()
	{
		if (GWorldLabsShadowReceiverMaterial.IsValid())
		{
			return GWorldLabsShadowReceiverMaterial.Get();
		}

		if (UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(
			nullptr,
			TEXT("/WorldLabsSplat/Materials/M_WorldLabsShadowReceiver_v1.M_WorldLabsShadowReceiver_v1")))
		{
			GWorldLabsShadowReceiverMaterial.Reset(Loaded);
			return Loaded;
		}

#if WITH_EDITOR
		if (UMaterialInterface* Created = CreateShadowReceiverMaterial())
		{
			return Created;
		}
#endif

		UE_LOG(LogWorldLabsSplatMaterial, Warning, TEXT("Shadow receiver material unavailable — using default surface."));
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}
}
