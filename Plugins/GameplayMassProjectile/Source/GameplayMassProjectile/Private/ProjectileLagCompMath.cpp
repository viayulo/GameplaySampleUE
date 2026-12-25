#include "ProjectileLagCompMath.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"

namespace UE::MassProjectile::LagCompMath
{
	namespace Private
	{
		[[nodiscard]] static bool IntersectRayInfiniteCylinderAndClipZ(
			const FVector& Origin,
			const FVector& Dir,
			double Radius,
			double HalfLength,
			double& OutT0,
			double& OutT1)
		{
			const double A = Dir.X * Dir.X + Dir.Y * Dir.Y;
			const double B = Origin.X * Dir.X + Origin.Y * Dir.Y;
			const double C = Origin.X * Origin.X + Origin.Y * Origin.Y - Radius * Radius;

			double CylT0 = 0.0;
			double CylT1 = 0.0;

			if (A <= UE_DOUBLE_SMALL_NUMBER)
			{
				if (C > 0.0)
				{
					return false;
				}
				CylT0 = -1e12;
				CylT1 = 1e12;
			}
			else
			{
				const double Discr = B * B - A * C;
				if (Discr < 0.0)
				{
					return false;
				}
				const double SqrtDiscr = FMath::Sqrt(Discr);
				CylT0 = (-B - SqrtDiscr) / A;
				CylT1 = (-B + SqrtDiscr) / A;
				if (CylT0 > CylT1)
				{
					Swap(CylT0, CylT1);
				}
			}

			// Clip against finite Z slab [-HalfLength, +HalfLength].
			double SlabT0 = -1e12;
			double SlabT1 = 1e12;
			if (FMath::Abs(Dir.Z) <= UE_DOUBLE_SMALL_NUMBER)
			{
				if (Origin.Z < -HalfLength || Origin.Z > HalfLength)
				{
					return false;
				}
			}
			else
			{
				const double InvDz = 1.0 / Dir.Z;
				double Tz0 = (-HalfLength - Origin.Z) * InvDz;
				double Tz1 = (HalfLength - Origin.Z) * InvDz;
				if (Tz0 > Tz1)
				{
					Swap(Tz0, Tz1);
				}
				SlabT0 = Tz0;
				SlabT1 = Tz1;
			}

			OutT0 = FMath::Max(CylT0, SlabT0);
			OutT1 = FMath::Min(CylT1, SlabT1);
			return OutT0 <= OutT1;
		}

		[[nodiscard]] static bool IntersectRayLocalSphere(
			const FVector& Origin,
			const FVector& Dir,
			const FVector& SphereCenter,
			double Radius,
			double& OutT0,
			double& OutT1)
		{
			const double A = Dir.SizeSquared();
			const FVector M = Origin - SphereCenter;
			const double B = FVector::DotProduct(M, Dir);
			const double C = M.SizeSquared() - Radius * Radius;

			if (A <= UE_DOUBLE_SMALL_NUMBER)
			{
				if (C <= 0.0)
				{
					OutT0 = 0.0;
					OutT1 = 0.0;
					return true;
				}
				return false;
			}

			const double Discr = B * B - A * C;
			if (Discr < 0.0)
			{
				return false;
			}

			const double SqrtDiscr = FMath::Sqrt(Discr);
			OutT0 = (-B - SqrtDiscr) / A;
			OutT1 = (-B + SqrtDiscr) / A;
			if (OutT0 > OutT1)
			{
				Swap(OutT0, OutT1);
			}
			return true;
		}
	}

	bool IntersectSegmentSphereBroadphase(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		float Radius)
	{
		const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
		const FVector Delta = SegEnd - SegStart;
		const double LenSq = Delta.SizeSquared();
		if (LenSq <= UE_DOUBLE_SMALL_NUMBER)
		{
			return FVector::DistSquared(SegStart, Center) <= SafeRadius * SafeRadius;
		}

		const double T = FMath::Clamp(FVector::DotProduct(Center - SegStart, Delta) / LenSq, 0.0, 1.0);
		const FVector Closest = SegStart + Delta * T;
		return FVector::DistSquared(Closest, Center) <= SafeRadius * SafeRadius;
	}

	bool IntersectSegmentSphere(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		float Radius,
		FProjectileAnalyticHit& OutHit)
	{
		const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
		const FVector D = SegEnd - SegStart;
		const FVector M = SegStart - Center;
		const double A = D.SizeSquared();
		const double B = FVector::DotProduct(M, D);
		const double C = M.SizeSquared() - SafeRadius * SafeRadius;

		if (A <= UE_DOUBLE_SMALL_NUMBER)
		{
			if (C <= 0.0)
			{
				OutHit.bStartInside = true;
				OutHit.EntryT = 0.0f;
				OutHit.ExitT = 0.0f;
				OutHit.EntryPoint = SegStart;
				OutHit.ExitPoint = SegStart;
				OutHit.EntryNormal = M.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
				return true;
			}
			return false;
		}

		const double Discr = B * B - A * C;
		if (Discr < 0.0)
		{
			return false;
		}

		const double SqrtDiscr = FMath::Sqrt(Discr);
		const double T0 = (-B - SqrtDiscr) / A;
		const double T1 = (-B + SqrtDiscr) / A;

		if (T1 < 0.0 || T0 > 1.0)
		{
			return false;
		}

		if (T0 <= 0.0)
		{
			OutHit.bStartInside = true;
			OutHit.EntryT = 0.0f;
			OutHit.ExitT = static_cast<float>(FMath::Max(0.0, T1));
			OutHit.EntryPoint = SegStart;
			OutHit.ExitPoint = SegStart + D * FMath::Max(0.0, T1);
			const FVector FallbackNorm = (-D).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			OutHit.EntryNormal = M.GetSafeNormal(UE_SMALL_NUMBER, FallbackNorm);
			return true;
		}

		OutHit.bStartInside = false;
		OutHit.EntryT = static_cast<float>(T0);
		OutHit.ExitT = static_cast<float>(T1);
		OutHit.EntryPoint = SegStart + D * T0;
		OutHit.ExitPoint = SegStart + D * T1;
		OutHit.EntryNormal = (OutHit.EntryPoint - Center).GetSafeNormal(UE_SMALL_NUMBER, (-D).GetSafeNormal());
		return true;
	}

	bool IntersectSegmentCapsule(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		const FQuat& Rotation,
		float Radius,
		float HalfLength,
		FProjectileAnalyticHit& OutHit)
	{
		const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
		const double SafeHalfLen = FMath::Max(0.0, static_cast<double>(HalfLength));
		if (SafeHalfLen <= UE_DOUBLE_SMALL_NUMBER)
		{
			return IntersectSegmentSphere(SegStart, SegEnd, Center, static_cast<float>(SafeRadius), OutHit);
		}

		const FQuat InvRot = Rotation.Inverse();
		const FVector LocalS = InvRot.RotateVector(SegStart - Center);
		const FVector LocalD = InvRot.RotateVector(SegEnd - SegStart);

		enum class EHitPart : uint8
		{
			None,
			Cylinder,
			BottomCap,
			TopCap
		};

		double BestT0 = TNumericLimits<double>::Max();
		double BestT1 = 0.0;
		EHitPart BestPart = EHitPart::None;
		bool bAnyHit = false;

		auto ConsiderCandidate = [&BestT0, &BestT1, &BestPart, &bAnyHit](double CandT0, double CandT1, EHitPart Part)
		{
			if (CandT1 < 0.0)
			{
				return;
			}
			bAnyHit = true;
			if (CandT0 < BestT0)
			{
				BestT0 = CandT0;
				BestPart = Part;
			}
			if (CandT1 > BestT1)
			{
				BestT1 = CandT1;
			}
		};

		double T0 = 0.0;
		double T1 = 0.0;
		if (Private::IntersectRayInfiniteCylinderAndClipZ(LocalS, LocalD, SafeRadius, SafeHalfLen, T0, T1))
		{
			ConsiderCandidate(T0, T1, EHitPart::Cylinder);
		}
		if (Private::IntersectRayLocalSphere(LocalS, LocalD, FVector(0.0, 0.0, -SafeHalfLen), SafeRadius, T0, T1))
		{
			ConsiderCandidate(T0, T1, EHitPart::BottomCap);
		}
		if (Private::IntersectRayLocalSphere(LocalS, LocalD, FVector(0.0, 0.0, SafeHalfLen), SafeRadius, T0, T1))
		{
			ConsiderCandidate(T0, T1, EHitPart::TopCap);
		}

		if (!bAnyHit || BestT0 > 1.0)
		{
			return false;
		}

		if (BestT0 <= 0.0)
		{
			const double ClampedZ = FMath::Clamp(LocalS.Z, -SafeHalfLen, SafeHalfLen);
			const FVector AxisPt(0.0, 0.0, ClampedZ);
			const FVector FallbackNorm = (-LocalD).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			const FVector LocalNormal = (LocalS - AxisPt).GetSafeNormal(UE_SMALL_NUMBER, FallbackNorm);

			OutHit.bStartInside = true;
			OutHit.EntryT = 0.0f;
			OutHit.ExitT = static_cast<float>(FMath::Max(0.0, BestT1));
			OutHit.EntryPoint = SegStart;
			OutHit.ExitPoint = Center + Rotation.RotateVector(LocalS + LocalD * FMath::Max(0.0, BestT1));
			OutHit.EntryNormal = Rotation.RotateVector(LocalNormal).GetSafeNormal();
			return true;
		}

		const FVector LocalEntry = LocalS + LocalD * BestT0;
		FVector LocalNormal = FVector::UpVector;
		switch (BestPart)
		{
		case EHitPart::Cylinder:
			LocalNormal = FVector(LocalEntry.X, LocalEntry.Y, 0.0).GetSafeNormal(UE_SMALL_NUMBER, (-LocalD).GetSafeNormal());
			break;
		case EHitPart::BottomCap:
			LocalNormal = (LocalEntry - FVector(0.0, 0.0, -SafeHalfLen)).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
			break;
		case EHitPart::TopCap:
			LocalNormal = (LocalEntry - FVector(0.0, 0.0, SafeHalfLen)).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			break;
		default:
			LocalNormal = (-LocalD).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			break;
		}

		OutHit.bStartInside = false;
		OutHit.EntryT = static_cast<float>(BestT0);
		OutHit.ExitT = static_cast<float>(BestT1);
		OutHit.EntryPoint = SegStart + (SegEnd - SegStart) * BestT0;
		OutHit.ExitPoint = Center + Rotation.RotateVector(LocalS + LocalD * BestT1);
		OutHit.EntryNormal = Rotation.RotateVector(LocalNormal).GetSafeNormal();
		return true;
	}

	bool IntersectSegmentBox(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		const FQuat& Rotation,
		const FVector& HalfExtents,
		FProjectileAnalyticHit& OutHit)
	{
		const FVector E(
			FMath::Max(0.01, HalfExtents.X),
			FMath::Max(0.01, HalfExtents.Y),
			FMath::Max(0.01, HalfExtents.Z));

		const FQuat InvRot = Rotation.Inverse();
		const FVector LocalS = InvRot.RotateVector(SegStart - Center);
		const FVector LocalD = InvRot.RotateVector(SegEnd - SegStart);

		double TMin = -TNumericLimits<double>::Max();
		double TMax = TNumericLimits<double>::Max();
		int32 EntryAxis = -1;
		double EntrySign = 0.0;

		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double OriginComp = LocalS[Axis];
			const double DirComp = LocalD[Axis];
			const double ExtComp = E[Axis];

			if (FMath::Abs(DirComp) <= UE_DOUBLE_SMALL_NUMBER)
			{
				if (OriginComp < -ExtComp || OriginComp > ExtComp)
				{
					return false;
				}
			}
			else
			{
				const double InvD = 1.0 / DirComp;
				double T1 = (-ExtComp - OriginComp) * InvD;
				double T2 = (ExtComp - OriginComp) * InvD;
				double AxisSign = -1.0;

				if (T1 > T2)
				{
					Swap(T1, T2);
					AxisSign = 1.0;
				}

				if (T1 > TMin)
				{
					TMin = T1;
					EntryAxis = Axis;
					EntrySign = AxisSign;
				}
				TMax = FMath::Min(TMax, T2);

				if (TMin > TMax)
				{
					return false;
				}
			}
		}

		if (TMax < 0.0 || TMin > 1.0)
		{
			return false;
		}

		if (TMin <= 0.0)
		{
			// Started inside box: pick nearest face outward normal.
			double MinFaceDist = TNumericLimits<double>::Max();
			FVector LocalNormal = FVector::UpVector;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const double DistPos = FMath::Abs(E[Axis] - LocalS[Axis]);
				if (DistPos < MinFaceDist)
				{
					MinFaceDist = DistPos;
					LocalNormal = FVector::ZeroVector;
					LocalNormal[Axis] = 1.0;
				}
				const double DistNeg = FMath::Abs(LocalS[Axis] + E[Axis]);
				if (DistNeg < MinFaceDist)
				{
					MinFaceDist = DistNeg;
					LocalNormal = FVector::ZeroVector;
					LocalNormal[Axis] = -1.0;
				}
			}

			OutHit.bStartInside = true;
			OutHit.EntryT = 0.0f;
			OutHit.ExitT = static_cast<float>(FMath::Max(0.0, TMax));
			OutHit.EntryPoint = SegStart;
			OutHit.ExitPoint = Center + Rotation.RotateVector(LocalS + LocalD * FMath::Max(0.0, TMax));
			OutHit.EntryNormal = Rotation.RotateVector(LocalNormal).GetSafeNormal();
			return true;
		}

		FVector LocalNormal = FVector::ZeroVector;
		if (EntryAxis >= 0)
		{
			LocalNormal[EntryAxis] = EntrySign;
		}
		else
		{
			LocalNormal = (-LocalD).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		}

		OutHit.bStartInside = false;
		OutHit.EntryT = static_cast<float>(TMin);
		OutHit.ExitT = static_cast<float>(TMax);
		OutHit.EntryPoint = SegStart + (SegEnd - SegStart) * TMin;
		OutHit.ExitPoint = Center + Rotation.RotateVector(LocalS + LocalD * TMax);
		OutHit.EntryNormal = Rotation.RotateVector(LocalNormal).GetSafeNormal();
		return true;
	}

	FVector ClosestPointOnSphere(const FVector& Point, const FVector& Center, float Radius)
	{
		const FVector Delta = Point - Center;
		const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
		const double DistSq = Delta.SizeSquared();
		if (DistSq <= SafeRadius * SafeRadius || DistSq <= UE_DOUBLE_SMALL_NUMBER)
		{
			return Point;
		}
		return Center + Delta * (SafeRadius / FMath::Sqrt(DistSq));
	}

	FVector ClosestPointOnCapsule(
		const FVector& Point,
		const FVector& Center,
		const FQuat& Rotation,
		float Radius,
		float HalfLength)
	{
		const FQuat InvRot = Rotation.Inverse();
		const FVector LocalP = InvRot.RotateVector(Point - Center);
		const double SafeHalfLen = FMath::Max(0.0, static_cast<double>(HalfLength));
		const FVector AxisPt(0.0, 0.0, FMath::Clamp(LocalP.Z, -SafeHalfLen, SafeHalfLen));
		const FVector AxisDelta = LocalP - AxisPt;
		const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
		const double DistSq = AxisDelta.SizeSquared();
		const FVector LocalClosest = (DistSq <= SafeRadius * SafeRadius || DistSq <= UE_DOUBLE_SMALL_NUMBER)
			? LocalP
			: (AxisPt + AxisDelta * (SafeRadius / FMath::Sqrt(DistSq)));
		return Center + Rotation.RotateVector(LocalClosest);
	}

	FVector ClosestPointOnBox(
		const FVector& Point,
		const FVector& Center,
		const FQuat& Rotation,
		const FVector& HalfExtents)
	{
		const FQuat InvRot = Rotation.Inverse();
		const FVector LocalP = InvRot.RotateVector(Point - Center);
		const FVector LocalClosest(
			FMath::Clamp(LocalP.X, -HalfExtents.X, HalfExtents.X),
			FMath::Clamp(LocalP.Y, -HalfExtents.Y, HalfExtents.Y),
			FMath::Clamp(LocalP.Z, -HalfExtents.Z, HalfExtents.Z));
		return Center + Rotation.RotateVector(LocalClosest);
	}

	float ComputeRewindSeconds(
		ELagCompMode Mode,
		float InitialRewindSec,
		float DecayDurationSec,
		float ProjectileAgeSec,
		bool bIsCatchUpSubstep)
	{
		const float SafeInitial = FMath::Max(0.0f, InitialRewindSec);
		if (SafeInitial <= 0.0f)
		{
			return 0.0f;
		}

		switch (Mode)
		{
		case ELagCompMode::None:
			return 0.0f;

		case ELagCompMode::CatchUpOnly:
			return bIsCatchUpSubstep ? SafeInitial : 0.0f;

		case ELagCompMode::Decay:
			if (DecayDurationSec <= KINDA_SMALL_NUMBER)
			{
				return 0.0f;
			}
			{
				const float Alpha = FMath::Clamp(ProjectileAgeSec / DecayDurationSec, 0.0f, 1.0f);
				return SafeInitial * (1.0f - Alpha);
			}

		case ELagCompMode::FullFlight:
			return SafeInitial;
		}

		return 0.0f;
	}
}
