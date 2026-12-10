#pragma once

#include "CoreMinimal.h"
#include "GaussianSplatAsset.h"
#include "MarbleTransform.h"

namespace WorldLabs
{
	struct FSplatDecodeResult
	{
		bool bSuccess = false;
		FString ErrorMessage;
		FGaussianSplatCloud Cloud;
		FString Format;
	};

	WORLDLABSSPLAT_API FSplatDecodeResult DecodePlyFile(const FString& FilePath, const FMarbleImportOptions& Options);
	WORLDLABSSPLAT_API FSplatDecodeResult DecodePlyBytes(const TArray<uint8>& Bytes, const FMarbleImportOptions& Options);

	WORLDLABSSPLAT_API FSplatDecodeResult DecodeSpzFile(const FString& FilePath, const FMarbleImportOptions& Options);
	WORLDLABSSPLAT_API FSplatDecodeResult DecodeSpzBytes(const TArray<uint8>& Bytes, const FMarbleImportOptions& Options);

	WORLDLABSSPLAT_API FSplatDecodeResult DecodeSplatFile(const FString& FilePath, const FMarbleImportOptions& Options);
}
