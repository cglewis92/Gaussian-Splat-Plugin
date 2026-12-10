#include "SplatDecoder.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace WorldLabs
{
	namespace
	{
		struct FPlyProperty
		{
			FString Name;
			FString Type;
		};

		static int32 CoeffCountForDegree(int32 Degree)
		{
			// Total RGB SH floats per point including DC: 3 * (degree+1)^2
			const int32 Bands = (Degree + 1) * (Degree + 1);
			return 3 * Bands;
		}

		static bool ParsePlyHeader(const TArray<uint8>& Bytes, int32& OutHeaderEnd, int32& OutVertexCount, TArray<FPlyProperty>& OutProps, bool& bOutBinary, bool& bOutLittleEndian)
		{
			OutHeaderEnd = INDEX_NONE;
			OutVertexCount = 0;
			OutProps.Reset();
			bOutBinary = false;
			bOutLittleEndian = true;

			FString Header;
			const int32 MaxScan = FMath::Min(Bytes.Num(), 65536);
			Header.Reserve(MaxScan);
			for (int32 i = 0; i < MaxScan; ++i)
			{
				Header.AppendChar(static_cast<ANSICHAR>(Bytes[i]));
				if (Header.EndsWith(TEXT("end_header\n")) || Header.EndsWith(TEXT("end_header\r\n")))
				{
					OutHeaderEnd = i + 1;
					break;
				}
			}

			if (OutHeaderEnd == INDEX_NONE)
			{
				return false;
			}

			TArray<FString> Lines;
			Header.ParseIntoArrayLines(Lines, false);
			bool bInVertexElement = false;

			for (const FString& LineRaw : Lines)
			{
				const FString Line = LineRaw.TrimStartAndEnd();
				if (Line.StartsWith(TEXT("format ")))
				{
					if (Line.Contains(TEXT("binary_little_endian")))
					{
						bOutBinary = true;
						bOutLittleEndian = true;
					}
					else if (Line.Contains(TEXT("binary_big_endian")))
					{
						bOutBinary = true;
						bOutLittleEndian = false;
					}
					else
					{
						bOutBinary = false;
					}
				}
				else if (Line.StartsWith(TEXT("element ")))
				{
					TArray<FString> Parts;
					Line.ParseIntoArrayWS(Parts);
					bInVertexElement = Parts.Num() >= 3 && Parts[1] == TEXT("vertex");
					if (bInVertexElement)
					{
						OutVertexCount = FCString::Atoi(*Parts[2]);
					}
				}
				else if (bInVertexElement && Line.StartsWith(TEXT("property ")))
				{
					TArray<FString> Parts;
					Line.ParseIntoArrayWS(Parts);
					if (Parts.Num() >= 3)
					{
						FPlyProperty Prop;
						Prop.Type = Parts[1];
						Prop.Name = Parts[2];
						OutProps.Add(Prop);
					}
				}
			}

			return OutVertexCount > 0 && OutProps.Num() > 0;
		}

		static int32 PropertyStride(const FString& Type)
		{
			if (Type == TEXT("float") || Type == TEXT("float32")) return 4;
			if (Type == TEXT("double") || Type == TEXT("float64")) return 8;
			if (Type == TEXT("uchar") || Type == TEXT("uint8")) return 1;
			if (Type == TEXT("char") || Type == TEXT("int8")) return 1;
			if (Type == TEXT("ushort") || Type == TEXT("uint16")) return 2;
			if (Type == TEXT("short") || Type == TEXT("int16")) return 2;
			if (Type == TEXT("int") || Type == TEXT("int32")) return 4;
			if (Type == TEXT("uint") || Type == TEXT("uint32")) return 4;
			return 4;
		}

		static float ReadFloatProp(const uint8* Ptr, const FString& Type)
		{
			if (Type == TEXT("float") || Type == TEXT("float32"))
			{
				float V;
				FMemory::Memcpy(&V, Ptr, 4);
				return V;
			}
			if (Type == TEXT("double") || Type == TEXT("float64"))
			{
				double V;
				FMemory::Memcpy(&V, Ptr, 8);
				return static_cast<float>(V);
			}
			if (Type == TEXT("uchar") || Type == TEXT("uint8"))
			{
				return static_cast<float>(*Ptr) / 255.0f;
			}
			return 0.0f;
		}
	}

	FSplatDecodeResult DecodePlyBytes(const TArray<uint8>& Bytes, const FMarbleImportOptions& Options)
	{
		FSplatDecodeResult Result;
		Result.Format = TEXT("ply");

		int32 HeaderEnd = INDEX_NONE;
		int32 VertexCount = 0;
		TArray<FPlyProperty> Props;
		bool bBinary = false;
		bool bLE = true;

		if (!ParsePlyHeader(Bytes, HeaderEnd, VertexCount, Props, bBinary, bLE))
		{
			Result.ErrorMessage = TEXT("Failed to parse PLY header.");
			return Result;
		}

		if (!bBinary || !bLE)
		{
			Result.ErrorMessage = TEXT("Only binary_little_endian PLY is supported.");
			return Result;
		}

		TMap<FString, int32> NameToIndex;
		int32 Stride = 0;
		TArray<int32> Offsets;
		Offsets.SetNum(Props.Num());
		for (int32 i = 0; i < Props.Num(); ++i)
		{
			NameToIndex.Add(Props[i].Name, i);
			Offsets[i] = Stride;
			Stride += PropertyStride(Props[i].Type);
		}

		const int64 Needed = static_cast<int64>(HeaderEnd) + static_cast<int64>(Stride) * VertexCount;
		if (Needed > Bytes.Num())
		{
			Result.ErrorMessage = TEXT("PLY file truncated.");
			return Result;
		}

		auto Find = [&](const TCHAR* Name) -> int32
		{
			if (const int32* Idx = NameToIndex.Find(Name))
			{
				return *Idx;
			}
			return INDEX_NONE;
		};

		const int32 Ix = Find(TEXT("x"));
		const int32 Iy = Find(TEXT("y"));
		const int32 Iz = Find(TEXT("z"));
		const int32 IScale0 = Find(TEXT("scale_0"));
		const int32 IScale1 = Find(TEXT("scale_1"));
		const int32 IScale2 = Find(TEXT("scale_2"));
		const int32 IRot0 = Find(TEXT("rot_0"));
		const int32 IRot1 = Find(TEXT("rot_1"));
		const int32 IRot2 = Find(TEXT("rot_2"));
		const int32 IRot3 = Find(TEXT("rot_3"));
		const int32 IOpacity = Find(TEXT("opacity"));
		const int32 IDc0 = Find(TEXT("f_dc_0"));
		const int32 IDc1 = Find(TEXT("f_dc_1"));
		const int32 IDc2 = Find(TEXT("f_dc_2"));

		if (Ix < 0 || Iy < 0 || Iz < 0)
		{
			Result.ErrorMessage = TEXT("PLY missing position properties.");
			return Result;
		}

		int32 RestCount = 0;
		for (int32 r = 0; ; ++r)
		{
			if (Find(*FString::Printf(TEXT("f_rest_%d"), r)) < 0)
			{
				break;
			}
			++RestCount;
		}

		// Rest is RGB interleaved after DC; coeffs beyond DC = RestCount/3 bands? Standard 3DGS: f_rest_0.. has ( (d+1)^2 - 1 ) * 3
		int32 SHDegree = 0;
		if (IDc0 >= 0)
		{
			SHDegree = 0;
			const int32 ExtraCoeffs = RestCount / 3; // per channel
			if (ExtraCoeffs >= 3) SHDegree = 1;
			if (ExtraCoeffs >= 8) SHDegree = 2;
			if (ExtraCoeffs >= 15) SHDegree = 3;
		}

		FGaussianSplatCloud& Cloud = Result.Cloud;
		Cloud.NumPoints = VertexCount;
		Cloud.SHDegree = SHDegree;
		Cloud.Positions.SetNumUninitialized(VertexCount);
		Cloud.Scales.SetNumUninitialized(VertexCount);
		Cloud.Rotations.SetNumUninitialized(VertexCount);
		Cloud.Opacities.SetNumUninitialized(VertexCount);

		const int32 SHFloats = CoeffCountForDegree(SHDegree);
		Cloud.SHCoefficients.SetNumZeroed(VertexCount * SHFloats);

		const uint8* Base = Bytes.GetData() + HeaderEnd;
		for (int32 v = 0; v < VertexCount; ++v)
		{
			const uint8* Row = Base + static_cast<int64>(v) * Stride;
			auto RF = [&](int32 PropIndex) -> float
			{
				if (PropIndex < 0) return 0.0f;
				return ReadFloatProp(Row + Offsets[PropIndex], Props[PropIndex].Type);
			};

			Cloud.Positions[v] = FVector3f(RF(Ix), RF(Iy), RF(Iz));

			// PLY stores log-scale
			const float S0 = RF(IScale0);
			const float S1 = RF(IScale1);
			const float S2 = RF(IScale2);
			Cloud.Scales[v] = FVector3f(FMath::Exp(S0), FMath::Exp(S1), FMath::Exp(S2));

			// rot_0 is often w in 3DGS PLY
			FVector4f Q(RF(IRot1), RF(IRot2), RF(IRot3), RF(IRot0));
			const float QLen = FMath::Sqrt(Q.X * Q.X + Q.Y * Q.Y + Q.Z * Q.Z + Q.W * Q.W);
			if (QLen > KINDA_SMALL_NUMBER)
			{
				Q /= QLen;
			}
			Cloud.Rotations[v] = Q;

			const float Logit = RF(IOpacity);
			Cloud.Opacities[v] = 1.0f / (1.0f + FMath::Exp(-Logit));

			float* SHOut = &Cloud.SHCoefficients[v * SHFloats];
			if (IDc0 >= 0)
			{
				SHOut[0] = RF(IDc0);
				SHOut[1] = RF(IDc1);
				SHOut[2] = RF(IDc2);
			}

			for (int32 r = 0; r < RestCount && (3 + r) < SHFloats; ++r)
			{
				const int32 PropIdx = Find(*FString::Printf(TEXT("f_rest_%d"), r));
				SHOut[3 + r] = RF(PropIdx);
			}
		}

		ApplyMarbleTransform(Cloud, Options);

		Result.bSuccess = true;
		return Result;
	}

	FSplatDecodeResult DecodePlyFile(const FString& FilePath, const FMarbleImportOptions& Options)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
		{
			FSplatDecodeResult Result;
			Result.ErrorMessage = FString::Printf(TEXT("Failed to read PLY: %s"), *FilePath);
			return Result;
		}
		return DecodePlyBytes(Bytes, Options);
	}
}
