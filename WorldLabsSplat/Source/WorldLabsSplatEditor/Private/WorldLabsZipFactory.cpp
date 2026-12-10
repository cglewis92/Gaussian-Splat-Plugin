#include "WorldLabsZipFactory.h"
#include "GaussianSplatAsset.h"
#include "WorldLabsSplatActor.h"
#include "SplatDecoder.h"
#include "MeshNormalTransfer.h"
#include "MarbleTransform.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "HAL/PlatformFileManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "AssetImportTask.h"
#include "Editor.h"
#include "ObjectTools.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsZip, Log, All);

UWorldLabsZipFactory::UWorldLabsZipFactory()
{
	bEditorImport = true;
	bText = false;
	SupportedClass = AWorldLabsSplatActor::StaticClass();
	Formats.Add(TEXT("zip;World Labs Gaussian Splat Package"));
}

bool UWorldLabsZipFactory::FactoryCanImport(const FString& Filename)
{
	return FPaths::GetExtension(Filename).Equals(TEXT("zip"), ESearchCase::IgnoreCase);
}

namespace
{
	struct FWorldLabsManifest
	{
		int32 Version = 1;
		FString Name;
		FString SplatRelative;
		FString MeshRelative;
		FString CoordinateSystem = TEXT("opengl");
		float MetricScaleFactor = 1.0f;
		float GroundPlaneOffset = 0.0f;
	};

	static bool UnzipToFolder(const FString& ZipPath, const FString& DestFolder, FString& OutError)
	{
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		PlatformFile.CreateDirectoryTree(*DestFolder);

#if PLATFORM_WINDOWS
		int32 ReturnCode = 0;
		FString StdOut, StdErr;
		const FString Args = FString::Printf(
			TEXT("-NoProfile -Command \"Expand-Archive -LiteralPath '%s' -DestinationPath '%s' -Force\""),
			*ZipPath.Replace(TEXT("'"), TEXT("''")),
			*DestFolder.Replace(TEXT("'"), TEXT("''")));
		const bool bOk = FPlatformProcess::ExecProcess(
			TEXT("powershell.exe"),
			*Args,
			&ReturnCode,
			&StdOut,
			&StdErr);
		if (!bOk || ReturnCode != 0)
		{
			OutError = FString::Printf(TEXT("Expand-Archive failed (%d): %s %s"), ReturnCode, *StdOut, *StdErr);
			return false;
		}
		return true;
#else
		OutError = TEXT("Zip import is currently supported on Windows only.");
		return false;
#endif
	}

	static bool LoadManifest(const FString& Root, FWorldLabsManifest& OutManifest, FString& OutError)
	{
		const FString ManifestPath = FPaths::Combine(Root, TEXT("manifest.json"));
		if (FPaths::FileExists(ManifestPath))
		{
			FString JsonText;
			if (!FFileHelper::LoadFileToString(JsonText, *ManifestPath))
			{
				OutError = TEXT("Could not read manifest.json");
				return false;
			}

			TSharedPtr<FJsonObject> Obj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
			if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
			{
				OutError = TEXT("Invalid manifest.json");
				return false;
			}

			OutManifest.Version = Obj->GetIntegerField(TEXT("version"));
			OutManifest.Name = Obj->GetStringField(TEXT("name"));
			OutManifest.SplatRelative = Obj->GetStringField(TEXT("splat"));
			OutManifest.MeshRelative = Obj->GetStringField(TEXT("mesh"));
			Obj->TryGetStringField(TEXT("coordinate_system"), OutManifest.CoordinateSystem);
			Obj->TryGetNumberField(TEXT("metric_scale_factor"), OutManifest.MetricScaleFactor);
			Obj->TryGetNumberField(TEXT("ground_plane_offset"), OutManifest.GroundPlaneOffset);
		}

		// Auto-discover if missing
		IFileManager& FM = IFileManager::Get();
		if (OutManifest.SplatRelative.IsEmpty())
		{
			TArray<FString> Found;
			FM.FindFilesRecursive(Found, *FPaths::Combine(Root, TEXT("splats")), TEXT("*.ply"), true, false);
			if (Found.Num() == 0)
			{
				FM.FindFilesRecursive(Found, *FPaths::Combine(Root, TEXT("splats")), TEXT("*.spz"), true, false);
			}
			if (Found.Num() == 0)
			{
				FM.FindFilesRecursive(Found, *Root, TEXT("*.ply"), true, false);
			}
			if (Found.Num() == 0)
			{
				FM.FindFilesRecursive(Found, *Root, TEXT("*.spz"), true, false);
			}
			if (Found.Num() == 0)
			{
				OutError = TEXT("No .ply/.spz splat found in zip.");
				return false;
			}
			FString Abs = Found[0];
			FString RelRoot = Root;
			if (!RelRoot.EndsWith(TEXT("/")) && !RelRoot.EndsWith(TEXT("\\")))
			{
				RelRoot += TEXT("/");
			}
			FPaths::MakePathRelativeTo(Abs, *RelRoot);
			OutManifest.SplatRelative = Abs;
		}

		if (OutManifest.MeshRelative.IsEmpty())
		{
			TArray<FString> Found;
			FM.FindFilesRecursive(Found, *FPaths::Combine(Root, TEXT("mesh")), TEXT("*.glb"), true, false);
			if (Found.Num() == 0)
			{
				FM.FindFilesRecursive(Found, *Root, TEXT("*.glb"), true, false);
			}
			if (Found.Num() == 0)
			{
				FM.FindFilesRecursive(Found, *Root, TEXT("*.gltf"), true, false);
			}
			if (Found.Num() == 0)
			{
				OutError = TEXT("No .glb/.gltf mesh found in zip.");
				return false;
			}
			FString Abs = Found[0];
			FString RelRoot = Root;
			if (!RelRoot.EndsWith(TEXT("/")) && !RelRoot.EndsWith(TEXT("\\")))
			{
				RelRoot += TEXT("/");
			}
			FPaths::MakePathRelativeTo(Abs, *RelRoot);
			OutManifest.MeshRelative = Abs;
		}

		if (OutManifest.Name.IsEmpty())
		{
			OutManifest.Name = FPaths::GetBaseFilename(OutManifest.SplatRelative);
		}

		OutManifest.Name = ObjectTools::SanitizeObjectName(OutManifest.Name);
		return true;
	}

	static UStaticMesh* FindStaticMeshInObject(UObject* Obj)
	{
		if (UStaticMesh* SM = Cast<UStaticMesh>(Obj))
		{
			return SM;
		}
		if (!Obj)
		{
			return nullptr;
		}

		// Interchange often returns a package / outer; search its children.
		TArray<UObject*> Children;
		GetObjectsWithOuter(Obj, Children, /*bIncludeNestedObjects=*/true);
		for (UObject* Child : Children)
		{
			if (UStaticMesh* SM = Cast<UStaticMesh>(Child))
			{
				return SM;
			}
		}
		return nullptr;
	}

	static UStaticMesh* FindStaticMeshUnderPath(const FString& DestPackagePath, const FString& AssetName)
	{
		const FString ExactPath = DestPackagePath / AssetName + TEXT(".") + AssetName;
		if (UStaticMesh* Exact = LoadObject<UStaticMesh>(nullptr, *ExactPath))
		{
			return Exact;
		}

		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPath(FName(*DestPackagePath), Assets, true);
		for (const FAssetData& Data : Assets)
		{
			if (Data.GetClass() == UStaticMesh::StaticClass())
			{
				if (UStaticMesh* SM = Cast<UStaticMesh>(Data.GetAsset()))
				{
					UE_LOG(LogWorldLabsZip, Log, TEXT("Resolved collision StaticMesh via AssetRegistry: %s"), *SM->GetPathName());
					return SM;
				}
			}
		}

		// Common Interchange layout: .../StaticMeshes/<name>
		const FString NestedPath = DestPackagePath / TEXT("StaticMeshes") / AssetName + TEXT(".") + AssetName;
		if (UStaticMesh* Nested = LoadObject<UStaticMesh>(nullptr, *NestedPath))
		{
			return Nested;
		}
		return nullptr;
	}

	/** Collision/proxy mesh is for normals + shadows only — Nanite breaks proxy GBuffer writes and forces Nanite material usage. */
	static void DisableNaniteOnCollisionMesh(UStaticMesh* Mesh)
	{
		if (!Mesh)
		{
			return;
		}

		FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
		if (!Nanite.bEnabled)
		{
			return;
		}

		Mesh->Modify();
		Nanite.bEnabled = false;
		Mesh->SetNaniteSettings(Nanite);
		Mesh->NotifyNaniteSettingsChanged();
		Mesh->Build(false);
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		UE_LOG(LogWorldLabsZip, Log, TEXT("Disabled Nanite on collision mesh: %s"), *Mesh->GetPathName());
	}

	/** Use triangle mesh for query/physics (Complex as Simple) — collider GLBs are already the collision surface. */
	static void SetComplexAsSimpleCollision(UStaticMesh* Mesh)
	{
		if (!Mesh)
		{
			return;
		}

		Mesh->CreateBodySetup();
		UBodySetup* BodySetup = Mesh->GetBodySetup();
		if (!BodySetup)
		{
			UE_LOG(LogWorldLabsZip, Warning, TEXT("No BodySetup for collision mesh: %s"), *Mesh->GetPathName());
			return;
		}

		if (BodySetup->CollisionTraceFlag == CTF_UseComplexAsSimple)
		{
			return;
		}

		Mesh->Modify();
		BodySetup->Modify();
		BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
		BodySetup->InvalidatePhysicsData();
		BodySetup->CreatePhysicsMeshes();
		Mesh->MarkPackageDirty();
		UE_LOG(LogWorldLabsZip, Log, TEXT("Set ComplexAsSimple collision on: %s"), *Mesh->GetPathName());
	}

	static void FinalizeCollisionMesh(UStaticMesh* Mesh)
	{
		DisableNaniteOnCollisionMesh(Mesh);
		SetComplexAsSimpleCollision(Mesh);
		if (Mesh && !Mesh->bAllowCPUAccess)
		{
			Mesh->Modify();
			Mesh->bAllowCPUAccess = true;
			Mesh->MarkPackageDirty();
			UE_LOG(LogWorldLabsZip, Log, TEXT("Enabled CPU access on collision mesh (needed for splat shadow maps): %s"), *Mesh->GetPathName());
		}
	}

	static UStaticMesh* ImportCollisionMesh(const FString& SourceGlb, const FString& DestPackagePath, const FString& AssetName)
	{
		if (!FPaths::FileExists(SourceGlb))
		{
			UE_LOG(LogWorldLabsZip, Warning, TEXT("Collision mesh source missing: %s"), *SourceGlb);
			return nullptr;
		}

		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Filename = SourceGlb;
		Task->DestinationPath = DestPackagePath;
		Task->DestinationName = AssetName;
		Task->bAutomated = true;
		Task->bReplaceExisting = true;
		Task->bSave = false;

		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.ImportAssetTasks({ Task });

		for (UObject* Imported : Task->GetObjects())
		{
			if (UStaticMesh* SM = FindStaticMeshInObject(Imported))
			{
				UE_LOG(LogWorldLabsZip, Log, TEXT("Imported collision StaticMesh from task object: %s"), *SM->GetPathName());
				FinalizeCollisionMesh(SM);
				return SM;
			}
			UE_LOG(LogWorldLabsZip, Verbose, TEXT("Import task object was %s (%s) — not a StaticMesh root."),
				*GetNameSafe(Imported), Imported ? *Imported->GetClass()->GetName() : TEXT("null"));
		}

		if (UStaticMesh* Found = FindStaticMeshUnderPath(DestPackagePath, AssetName))
		{
			FinalizeCollisionMesh(Found);
			return Found;
		}

		UE_LOG(LogWorldLabsZip, Warning,
			TEXT("Collision mesh import produced no StaticMesh (source=%s dest=%s/%s). TaskObjects=%d"),
			*SourceGlb, *DestPackagePath, *AssetName, Task->GetObjects().Num());
		return nullptr;
	}

	static void ApplyMarbleTransformToStaticMesh(UStaticMesh* Mesh, const WorldLabs::FMarbleImportOptions& Options)
	{
		if (!Mesh)
		{
			return;
		}

		// Interchange/glTF already remaps OpenGL→UE and meters→cm. Apply the remaining
		// Marble extras so mesh vertices share space with splat positions before normal bake:
		//   scale *= MetricScaleFactor
		//   Z     += GroundPlaneOffset * m2cm * MetricScaleFactor
		//   +90° yaw (Unreal Z) so glTF mesh lines up with the splat OpenGL→UE remap
		const float Metric = Options.MetricScaleFactor;
		const float GroundZ = Options.GroundPlaneOffset * Options.MetersToCentimeters * Metric;
		const bool bNeedScale = !FMath::IsNearlyEqual(Metric, 1.0f);
		const bool bNeedGround = !FMath::IsNearlyZero(GroundZ);

		FMeshDescription* MeshDescription = Mesh->GetMeshDescription(0);
		if (!MeshDescription)
		{
			UE_LOG(LogWorldLabsZip, Warning, TEXT("Cannot align collision mesh '%s' — missing LOD0 mesh description."), *Mesh->GetName());
			return;
		}

		Mesh->Modify();
		TVertexAttributesRef<FVector3f> Positions =
			MeshDescription->VertexAttributes().GetAttributesRef<FVector3f>(MeshAttribute::Vertex::Position);

		for (const FVertexID VertexID : MeshDescription->Vertices().GetElementIDs())
		{
			FVector3f& P = Positions[VertexID];
			if (bNeedScale)
			{
				P *= Metric;
			}
			if (bNeedGround)
			{
				P.Z += GroundZ;
			}
			// +90° around Unreal Z: (X, Y) → (-Y, X)
			const float NewX = -P.Y;
			const float NewY = P.X;
			P.X = NewX;
			P.Y = NewY;
		}

		Mesh->CommitMeshDescription(0);
		Mesh->Build(false);
		Mesh->PostEditChange();
		UE_LOG(LogWorldLabsZip, Log,
			TEXT("Aligned collision mesh '%s' to Marble space (metric=%g groundZ=%g cm, +90 yaw Z)"),
			*Mesh->GetName(), Metric, GroundZ);
	}

	static UBlueprint* CreateSplatBlueprint(
		const FString& PackagePath,
		const FString& BPName,
		UGaussianSplatAsset* SplatAsset,
		UStaticMesh* CollisionMesh)
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/%s"), *PackagePath, *BPName));
		Package->FullyLoad();

		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
			AWorldLabsSplatActor::StaticClass(),
			Package,
			*BPName,
			BPTYPE_Normal,
			UBlueprint::StaticClass(),
			UBlueprintGeneratedClass::StaticClass());

		if (!Blueprint)
		{
			return nullptr;
		}

		FKismetEditorUtilities::CompileBlueprint(Blueprint);

		if (Blueprint->GeneratedClass)
		{
			if (AWorldLabsSplatActor* CDO = Cast<AWorldLabsSplatActor>(Blueprint->GeneratedClass->GetDefaultObject()))
			{
				// Scene relight when normals were baked from the required collision mesh.
				const bool bCanRelight = CollisionMesh
					&& SplatAsset
					&& SplatAsset->bHasBakedNormals;
				CDO->bDeferredRelighting = bCanRelight;
				if (bCanRelight)
				{
					SplatAsset->bEnableRelighting = true;
				}
				CDO->ConfigureFromAssets(SplatAsset, CollisionMesh);
			}
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
		}

		FAssetRegistryModule::AssetCreated(Blueprint);
		Package->MarkPackageDirty();
		return Blueprint;
	}
}

UObject* UWorldLabsZipFactory::FactoryCreateFile(
	UClass* InClass,
	UObject* InParent,
	FName InName,
	EObjectFlags Flags,
	const FString& Filename,
	const TCHAR* Parms,
	FFeedbackContext* Warn,
	bool& bOutOperationCanceled)
{
	bOutOperationCanceled = false;

	FScopedSlowTask SlowTask(5.0f, NSLOCTEXT("WorldLabs", "ImportZip", "Importing World Labs package..."));
	SlowTask.MakeDialog(true);

	const FString TempRoot = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("WorldLabsImport"), FGuid::NewGuid().ToString());
	FString UnzipError;
	SlowTask.EnterProgressFrame(1.0f, NSLOCTEXT("WorldLabs", "Unzip", "Extracting zip..."));
	if (!UnzipToFolder(Filename, TempRoot, UnzipError))
	{
		UE_LOG(LogWorldLabsZip, Error, TEXT("%s"), *UnzipError);
		return nullptr;
	}

	FWorldLabsManifest Manifest;
	FString ManifestError;
	SlowTask.EnterProgressFrame(0.5f, NSLOCTEXT("WorldLabs", "Manifest", "Reading manifest..."));
	if (!LoadManifest(TempRoot, Manifest, ManifestError))
	{
		UE_LOG(LogWorldLabsZip, Error, TEXT("%s"), *ManifestError);
		IFileManager::Get().DeleteDirectory(*TempRoot, false, true);
		return nullptr;
	}

	const FString ParentPath = FPackageName::GetLongPackagePath(InParent->GetPathName());
	const FString WorldFolder = ParentPath / Manifest.Name;
	const FString CollisionFolder = WorldFolder / TEXT("Collision");

	WorldLabs::FMarbleImportOptions Options;
	Options.MetricScaleFactor = Manifest.MetricScaleFactor;
	Options.GroundPlaneOffset = Manifest.GroundPlaneOffset;
	// Modern Marble exports OpenGL (matches glTF). Only legacy packages need OpenCV pre-flip.
	Options.bSourceIsOpenCV = Manifest.CoordinateSystem.Contains(TEXT("opencv"));
	UE_LOG(LogWorldLabsZip, Log, TEXT("Import '%s': coordinate_system='%s' (OpenCV pre-flip=%s), metric_scale=%g"),
		*Manifest.Name,
		*Manifest.CoordinateSystem,
		Options.bSourceIsOpenCV ? TEXT("yes") : TEXT("no"),
		Options.MetricScaleFactor);

	const FString SplatPath = FPaths::Combine(TempRoot, Manifest.SplatRelative);
	SlowTask.EnterProgressFrame(1.5f, NSLOCTEXT("WorldLabs", "DecodeSplat", "Decoding splat..."));
	WorldLabs::FSplatDecodeResult Decode = WorldLabs::DecodeSplatFile(SplatPath, Options);
	if (!Decode.bSuccess)
	{
		UE_LOG(LogWorldLabsZip, Error, TEXT("Splat decode failed: %s"), *Decode.ErrorMessage);
		IFileManager::Get().DeleteDirectory(*TempRoot, false, true);
		return nullptr;
	}

	const FString GSName = FString::Printf(TEXT("GS_%s"), *Manifest.Name);
	UPackage* GSPackage = CreatePackage(*(WorldFolder / GSName));
	UGaussianSplatAsset* SplatAsset = NewObject<UGaussianSplatAsset>(GSPackage, *GSName, Flags);
	SplatAsset->Cloud = MoveTemp(Decode.Cloud);
	SplatAsset->SourceFormat = Decode.Format;
	SplatAsset->MetricScaleFactor = Options.MetricScaleFactor;
	SplatAsset->GroundPlaneOffset = Options.GroundPlaneOffset;
	SplatAsset->RebuildBounds();

	SlowTask.EnterProgressFrame(1.0f, NSLOCTEXT("WorldLabs", "ImportMesh", "Importing collision mesh..."));
	const FString MeshPath = FPaths::Combine(TempRoot, Manifest.MeshRelative);
	const FString SMName = FString::Printf(TEXT("SM_%s"), *Manifest.Name);
	UStaticMesh* CollisionMesh = ImportCollisionMesh(MeshPath, CollisionFolder, SMName);
	if (!CollisionMesh)
	{
		UE_LOG(LogWorldLabsZip, Error,
			TEXT("Collision mesh is required for World Labs zip import (failed: %s). Include mesh/*.glb in the package."),
			*MeshPath);
		IFileManager::Get().DeleteDirectory(*TempRoot, false, true);
		return nullptr;
	}

	ApplyMarbleTransformToStaticMesh(CollisionMesh, Options);
	FinalizeCollisionMesh(CollisionMesh);

	SlowTask.EnterProgressFrame(0.5f, NSLOCTEXT("WorldLabs", "Normals", "Baking normals..."));
	if (WorldLabs::BakeNormalsFromStaticMesh(SplatAsset->Cloud, CollisionMesh))
	{
		SplatAsset->bHasBakedNormals = true;
		SplatAsset->bEnableRelighting = true;
	}

	SplatAsset->InitResources();
	FAssetRegistryModule::AssetCreated(SplatAsset);
	GSPackage->MarkPackageDirty();

	SlowTask.EnterProgressFrame(0.5f, NSLOCTEXT("WorldLabs", "Blueprint", "Creating Blueprint..."));
	const FString BPName = FString::Printf(TEXT("BP_%s"), *Manifest.Name);
	UBlueprint* Blueprint = CreateSplatBlueprint(WorldFolder, BPName, SplatAsset, CollisionMesh);

	IFileManager::Get().DeleteDirectory(*TempRoot, false, true);

	if (Blueprint)
	{
		UE_LOG(LogWorldLabsZip, Log, TEXT("Imported World Labs package '%s' → %s (scene relight=%s)"),
			*Manifest.Name, *Blueprint->GetPathName(),
			(SplatAsset->bHasBakedNormals ? TEXT("on") : TEXT("off")));
		return Blueprint;
	}

	UE_LOG(LogWorldLabsZip, Error, TEXT("Blueprint creation failed for '%s'."), *Manifest.Name);
	return nullptr;
}
