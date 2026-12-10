#include "SplatDecoder.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WORLD_LABS_WITH_SPZ
THIRD_PARTY_INCLUDES_START
#include "load-spz.h"
THIRD_PARTY_INCLUDES_END
#endif

namespace WorldLabs
{
	namespace
	{
		static int32 CoeffCountForDegree(int32 Degree)
		{
			const int32 Bands = (Degree + 1) * (Degree + 1);
			return 3 * Bands;
		}

#if WORLD_LABS_WITH_SPZ
		static FSplatDecodeResult FromSpzCloud(const spz::GaussianCloud& G, const FMarbleImportOptions& Options)
		{
			FSplatDecodeResult Result;
			Result.Format = TEXT("spz");

			if (G.numPoints <= 0)
			{
				Result.ErrorMessage = TEXT("SPZ contained no gaussians.");
				return Result;
			}

			FGaussianSplatCloud& Cloud = Result.Cloud;
			Cloud.NumPoints = G.numPoints;
			Cloud.SHDegree = FMath::Clamp(G.shDegree, 0, 3);
			Cloud.bAntialiased = G.antialiased;
			Cloud.Positions.SetNumUninitialized(G.numPoints);
			Cloud.Scales.SetNumUninitialized(G.numPoints);
			Cloud.Rotations.SetNumUninitialized(G.numPoints);
			Cloud.Opacities.SetNumUninitialized(G.numPoints);

			const int32 SHFloats = CoeffCountForDegree(Cloud.SHDegree);
			Cloud.SHCoefficients.SetNumZeroed(G.numPoints * SHFloats);

			for (int32 i = 0; i < G.numPoints; ++i)
			{
				Cloud.Positions[i] = FVector3f(
					G.positions[i * 3 + 0],
					G.positions[i * 3 + 1],
					G.positions[i * 3 + 2]);

				// SPZ scales are log-encoded
				Cloud.Scales[i] = FVector3f(
					FMath::Exp(G.scales[i * 3 + 0]),
					FMath::Exp(G.scales[i * 3 + 1]),
					FMath::Exp(G.scales[i * 3 + 2]));

				// rotations: x,y,z,w
				FVector4f Q(
					G.rotations[i * 4 + 0],
					G.rotations[i * 4 + 1],
					G.rotations[i * 4 + 2],
					G.rotations[i * 4 + 3]);
				const float Len = FMath::Sqrt(Q.X * Q.X + Q.Y * Q.Y + Q.Z * Q.Z + Q.W * Q.W);
				if (Len > KINDA_SMALL_NUMBER)
				{
					Q /= Len;
				}
				Cloud.Rotations[i] = Q;

				// SPZ GaussianCloud alphas are pre-sigmoid logits (see splat-types.h).
				// Match PLY: opacity = sigmoid(logit).
				const float A = G.alphas[i];
				Cloud.Opacities[i] = 1.0f / (1.0f + FMath::Exp(-A));

				float* SHOut = &Cloud.SHCoefficients[i * SHFloats];
				// colors are SH0 DC (rgb)
				SHOut[0] = G.colors[i * 3 + 0];
				SHOut[1] = G.colors[i * 3 + 1];
				SHOut[2] = G.colors[i * 3 + 2];

				if (Cloud.SHDegree > 0 && G.sh.size() > 0)
				{
					const int32 ShPerPoint = static_cast<int32>(G.sh.size() / G.numPoints);
					const int32 CopyCount = FMath::Min(SHFloats - 3, ShPerPoint);
					for (int32 c = 0; c < CopyCount; ++c)
					{
						SHOut[3 + c] = G.sh[i * ShPerPoint + c];
					}
				}
			}

			ApplyMarbleTransform(Cloud, Options);

			Result.bSuccess = true;
			return Result;
		}
#endif
	}

	FSplatDecodeResult DecodeSpzBytes(const TArray<uint8>& Bytes, const FMarbleImportOptions& Options)
	{
#if WORLD_LABS_WITH_SPZ
		spz::UnpackOptions UnpackOpts;
		UnpackOpts.to = spz::CoordinateSystem::UNSPECIFIED;
		const spz::GaussianCloud Cloud = spz::loadSpz(Bytes.GetData(), static_cast<size_t>(Bytes.Num()), UnpackOpts);
		return FromSpzCloud(Cloud, Options);
#else
		FSplatDecodeResult Result;
		Result.ErrorMessage = TEXT("SPZ support was not compiled into this build.");
		return Result;
#endif
	}

	FSplatDecodeResult DecodeSpzFile(const FString& FilePath, const FMarbleImportOptions& Options)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
		{
			FSplatDecodeResult Result;
			Result.ErrorMessage = FString::Printf(TEXT("Failed to read SPZ: %s"), *FilePath);
			return Result;
		}
		return DecodeSpzBytes(Bytes, Options);
	}

	FSplatDecodeResult DecodeSplatFile(const FString& FilePath, const FMarbleImportOptions& Options)
	{
		const FString Ext = FPaths::GetExtension(FilePath).ToLower();
		if (Ext == TEXT("ply"))
		{
			return DecodePlyFile(FilePath, Options);
		}
		if (Ext == TEXT("spz"))
		{
			return DecodeSpzFile(FilePath, Options);
		}

		FSplatDecodeResult Result;
		Result.ErrorMessage = FString::Printf(TEXT("Unsupported splat extension: %s"), *Ext);
		return Result;
	}
}
