#include "GaussianSplatAssetFactory.h"
#include "GaussianSplatAsset.h"
#include "SplatDecoder.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/Paths.h"

UGaussianSplatAssetFactory::UGaussianSplatAssetFactory()
{
	bEditorImport = true;
	bText = false;
	SupportedClass = UGaussianSplatAsset::StaticClass();
	Formats.Add(TEXT("ply;Gaussian Splat PLY"));
	Formats.Add(TEXT("spz;Gaussian Splat SPZ"));
}

bool UGaussianSplatAssetFactory::FactoryCanImport(const FString& Filename)
{
	const FString Ext = FPaths::GetExtension(Filename).ToLower();
	return Ext == TEXT("ply") || Ext == TEXT("spz");
}

UObject* UGaussianSplatAssetFactory::FactoryCreateFile(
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

	WorldLabs::FMarbleImportOptions Options;
	WorldLabs::FSplatDecodeResult Decode = WorldLabs::DecodeSplatFile(Filename, Options);
	if (!Decode.bSuccess)
	{
		Warn->Logf(ELogVerbosity::Error, TEXT("Failed to decode splat: %s"), *Decode.ErrorMessage);
		return nullptr;
	}

	UGaussianSplatAsset* Asset = NewObject<UGaussianSplatAsset>(InParent, InName, Flags);
	Asset->Cloud = MoveTemp(Decode.Cloud);
	Asset->SourceFormat = Decode.Format;
	Asset->MetricScaleFactor = Options.MetricScaleFactor;
	Asset->GroundPlaneOffset = Options.GroundPlaneOffset;
	Asset->RebuildBounds();
	Asset->InitResources();

	FAssetRegistryModule::AssetCreated(Asset);
	return Asset;
}
