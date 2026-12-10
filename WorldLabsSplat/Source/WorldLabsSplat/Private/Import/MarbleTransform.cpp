#include "MarbleTransform.h"

DEFINE_LOG_CATEGORY_STATIC(LogWorldLabsMarble, Log, All);

namespace WorldLabs
{
	namespace
	{
		/**
		 * OpenGL / SPZ RUB (Y-up, -Z forward) → Unreal (Z-up, X forward).
		 * Matches ViveMar CS_RUB: (-Z, X, Y). The previous (-Z, X, -Y) inverted up.
		 */
		static FVector3f OpenGLToUnreal(const FVector3f& P)
		{
			return FVector3f(-P.Z, P.X, P.Y);
		}

		static FVector4f TransformRotationToUnreal(const FVector4f& Qxyzw, bool bSourceIsOpenCV)
		{
			FQuat4f Q(Qxyzw.X, Qxyzw.Y, Qxyzw.Z, Qxyzw.W);
			Q.Normalize();

			if (bSourceIsOpenCV)
			{
				// OpenCV → OpenGL reflection on Y/Z.
				Q.Y *= -1.0f;
				Q.Z *= -1.0f;
			}

			// Map Gaussian local axes through OpenGL→UE. That map is an *improper*
			// isometry (RH→LH, det=-1). FQuat can only store SO(3), so feeding the
			// reflected triad straight into FQuat silently replaces Σ with a wrong
			// proper rotation — classic "shredded at every camera angle" failure.
			// Flip one axis to restore a left-handed UE frame; Σ = Σ_i A_i A_i^T is
			// invariant to axis sign flips.
			FVector3f AxisX = OpenGLToUnreal(Q.RotateVector(FVector3f(1, 0, 0)));
			FVector3f AxisY = OpenGLToUnreal(Q.RotateVector(FVector3f(0, 1, 0)));
			FVector3f AxisZ = OpenGLToUnreal(Q.RotateVector(FVector3f(0, 0, 1)));
			if (FVector3f::DotProduct(AxisX, FVector3f::CrossProduct(AxisY, AxisZ)) < 0.0f)
			{
				AxisZ *= -1.0f;
			}

			FMatrix44f Mat = FMatrix44f::Identity;
			Mat.SetAxes(&AxisX, &AxisY, &AxisZ);
			const FQuat4f QNew(Mat);
			return FVector4f(QNew.X, QNew.Y, QNew.Z, QNew.W);
		}
	}

	FVector3f TransformMarblePosition(const FVector3f& Position, const FMarbleImportOptions& Options)
	{
		FVector3f P = Position;

		// Ground offset is along source up-axis (Y) in meters, before axis remap.
		P.Y -= Options.GroundPlaneOffset;

		if (Options.bSourceIsOpenCV)
		{
			// OpenCV (+Y down, +Z forward) → OpenGL (+Y up, -Z forward).
			P.Y *= -1.0f;
			P.Z *= -1.0f;
		}

		// OpenGL → Unreal Z-up (matches glTF/Interchange mesh import).
		P = OpenGLToUnreal(P);

		const float UnitScale = Options.MetricScaleFactor * Options.MetersToCentimeters;
		return P * UnitScale;
	}

	FVector3f TransformMarbleDirection(const FVector3f& Direction, const FMarbleImportOptions& Options)
	{
		FVector3f D = Direction;
		if (Options.bSourceIsOpenCV)
		{
			D.Y *= -1.0f;
			D.Z *= -1.0f;
		}
		D = OpenGLToUnreal(D);
		return D.GetSafeNormal();
	}

	void RebuildSplatLocalBounds(FGaussianSplatCloud& Cloud, float CoverageSigma)
	{
		Cloud.LocalBounds = FBoxSphereBounds(ForceInit);
		if (Cloud.Positions.Num() == 0)
		{
			return;
		}

		FBox Box(ForceInit);
		for (const FVector3f& P : Cloud.Positions)
		{
			Box += FVector(P);
		}

		float MaxAxis = 0.0f;
		for (const FVector3f& S : Cloud.Scales)
		{
			MaxAxis = FMath::Max(MaxAxis, FMath::Max3(FMath::Abs(S.X), FMath::Abs(S.Y), FMath::Abs(S.Z)));
		}

		const float Pad = MaxAxis * FMath::Max(CoverageSigma, 0.0f);
		if (Pad > 0.0f)
		{
			Box = Box.ExpandBy(Pad);
		}

		Cloud.LocalBounds = FBoxSphereBounds(Box);
	}

	void ApplyMarbleTransform(FGaussianSplatCloud& Cloud, const FMarbleImportOptions& Options)
	{
		const float UnitScale = Options.MetricScaleFactor * Options.MetersToCentimeters;

		for (int32 i = 0; i < Cloud.Positions.Num(); ++i)
		{
			Cloud.Positions[i] = TransformMarblePosition(Cloud.Positions[i], Options);
		}

		for (int32 i = 0; i < Cloud.Scales.Num(); ++i)
		{
			// Scales live in the Gaussian's local frame (defined by rotation), so only
			// unit conversion applies — do not axis-permute when remapping rotations.
			Cloud.Scales[i] *= UnitScale;
		}

		for (int32 i = 0; i < Cloud.Normals.Num(); ++i)
		{
			Cloud.Normals[i] = TransformMarbleDirection(Cloud.Normals[i], Options);
		}

		for (int32 i = 0; i < Cloud.Rotations.Num(); ++i)
		{
			Cloud.Rotations[i] = TransformRotationToUnreal(Cloud.Rotations[i], Options.bSourceIsOpenCV);
		}

		RebuildSplatLocalBounds(Cloud, 3.0f);

		// Diagnostic: confirm Exp(log_scale) * metric * 100 landed in plausible UE cm ranges.
		if (Cloud.Scales.Num() > 0)
		{
			TArray<float> GeoMeans;
			GeoMeans.Reserve(Cloud.Scales.Num());
			float MinAxis = TNumericLimits<float>::Max();
			float MaxAxis = 0.0f;
			for (const FVector3f& S : Cloud.Scales)
			{
				const float G = FMath::Pow(FMath::Abs(S.X * S.Y * S.Z), 1.0f / 3.0f);
				GeoMeans.Add(G);
				MinAxis = FMath::Min(MinAxis, FMath::Min3(S.X, S.Y, S.Z));
				MaxAxis = FMath::Max(MaxAxis, FMath::Max3(S.X, S.Y, S.Z));
			}
			GeoMeans.Sort();
			const float Median = GeoMeans[GeoMeans.Num() / 2];

			float MedianOpacity = 0.0f;
			if (Cloud.Opacities.Num() > 0)
			{
				TArray<float> Op = Cloud.Opacities;
				Op.Sort();
				MedianOpacity = Op[Op.Num() / 2];
			}

			UE_LOG(LogWorldLabsMarble, Log,
				TEXT("Splat scale import: count=%d unitScale=%.3f (metric=%.3f * m2cm=%.1f) medianGeoMean=%.4f cm minAxis=%.4f maxAxis=%.4f medianOpacity=%.4f boundsExtent=%s"),
				Cloud.Scales.Num(),
				UnitScale,
				Options.MetricScaleFactor,
				Options.MetersToCentimeters,
				Median,
				MinAxis,
				MaxAxis,
				MedianOpacity,
				*Cloud.LocalBounds.BoxExtent.ToString());
		}
	}
}
