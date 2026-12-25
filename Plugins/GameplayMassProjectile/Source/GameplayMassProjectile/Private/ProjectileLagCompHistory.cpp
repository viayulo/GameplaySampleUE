#include "ProjectileLagCompHistory.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "ProjectileLagCompMath.h"

namespace UE::MassProjectile::LagCompHistory::Private
{
	[[nodiscard]] static float ComputePoseBoundingRadius(const FProjectileLagCompHitboxPose& Pose)
	{
		switch (Pose.Shape)
		{
		case EProjectileHitboxShape::Sphere:
			return Pose.Radius;
		case EProjectileHitboxShape::Capsule:
			return Pose.Radius + Pose.HalfLength;
		case EProjectileHitboxShape::Box:
			return static_cast<float>(Pose.HalfExtents.Size());
		}
		return Pose.Radius;
	}
}

void FProjectileLagCompActorHistory::Configure(int32 InCapacity, int32 InHitboxesPerSample)
{
	const int32 SafeCapacity = FMath::Max(2, InCapacity);
	const int32 SafeHitboxes = FMath::Max(0, InHitboxesPerSample);

	if (Capacity == SafeCapacity && HitboxesPerSample == SafeHitboxes)
	{
		return;
	}

	Capacity = SafeCapacity;
	HitboxesPerSample = SafeHitboxes;
	WriteIndex = 0;
	SampleCount = 0;
	RingSamples.SetNumZeroed(Capacity);
	RingHitboxes.SetNumZeroed(Capacity * FMath::Max(1, HitboxesPerSample));
}

void FProjectileLagCompActorHistory::ResetSamples()
{
	WriteIndex = 0;
	SampleCount = 0;
}

void FProjectileLagCompActorHistory::RecordSample(
	double ServerTime,
	const FVector& ActorOrigin,
	const FVector& MuzzleOrigin,
	TConstArrayView<FProjectileLagCompHitboxPose> Poses)
{
	const int32 NumPoses = Poses.Num();
	if (Capacity <= 0 || HitboxesPerSample != NumPoses)
	{
		Configure(Capacity > 0 ? Capacity : 64, NumPoses);
	}

	FProjectileLagCompActorSample& Sample = RingSamples[WriteIndex];
	Sample.ServerTime = ServerTime;
	Sample.ActorOrigin = ActorOrigin;
	Sample.MuzzleOrigin = MuzzleOrigin;
	Sample.HitboxStartIndex = WriteIndex * FMath::Max(1, HitboxesPerSample);
	Sample.HitboxCount = NumPoses;

	if (NumPoses > 0)
	{
		FVector CenterSum = FVector::ZeroVector;
		for (int32 i = 0; i < NumPoses; ++i)
		{
			RingHitboxes[Sample.HitboxStartIndex + i] = Poses[i];
			CenterSum += Poses[i].WorldCenter;
		}
		const FVector BoundsCenter = CenterSum / static_cast<double>(NumPoses);
		double MaxRadius = 0.0;
		for (int32 i = 0; i < NumPoses; ++i)
		{
			const double PoseDist = FVector::Dist(BoundsCenter, Poses[i].WorldCenter)
				+ static_cast<double>(UE::MassProjectile::LagCompHistory::Private::ComputePoseBoundingRadius(Poses[i]));
			MaxRadius = FMath::Max(MaxRadius, PoseDist);
		}
		Sample.BoundsCenter = BoundsCenter;
		Sample.BoundsRadius = static_cast<float>(MaxRadius);
	}
	else
	{
		Sample.BoundsCenter = ActorOrigin;
		Sample.BoundsRadius = 0.0f;
	}

	WriteIndex = (WriteIndex + 1) % Capacity;
	if (SampleCount < Capacity)
	{
		++SampleCount;
	}
}

bool FProjectileLagCompActorHistory::SampleAtTime(
	double QueryTime,
	FVector& OutBoundsCenter,
	float& OutBoundsRadius,
	FVector& OutActorOrigin,
	FVector& OutMuzzleOrigin,
	TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>>* OutHitboxes) const
{
	if (SampleCount <= 0 || Capacity <= 0)
	{
		return false;
	}

	auto GetChrono = [this](int32 ChronoIdx) -> const FProjectileLagCompActorSample&
	{
		const int32 PhysIdx = (SampleCount < Capacity) ? ChronoIdx : ((WriteIndex + ChronoIdx) % Capacity);
		return RingSamples[PhysIdx];
	};

	const FProjectileLagCompActorSample& Oldest = GetChrono(0);
	const FProjectileLagCompActorSample& Newest = GetChrono(SampleCount - 1);

	int32 IndexA = 0;
	int32 IndexB = 0;
	double Alpha = 0.0;

	if (SampleCount == 1 || QueryTime <= Oldest.ServerTime)
	{
		IndexA = 0;
		IndexB = 0;
		Alpha = 0.0;
	}
	else if (QueryTime >= Newest.ServerTime)
	{
		IndexA = SampleCount - 1;
		IndexB = SampleCount - 1;
		Alpha = 0.0;
	}
	else
	{
		int32 Lo = 0;
		int32 Hi = SampleCount - 1;
		while (Lo + 1 < Hi)
		{
			const int32 Mid = (Lo + Hi) / 2;
			if (GetChrono(Mid).ServerTime <= QueryTime)
			{
				Lo = Mid;
			}
			else
			{
				Hi = Mid;
			}
		}
		IndexA = Lo;
		IndexB = Hi;
		const double Dt = GetChrono(IndexB).ServerTime - GetChrono(IndexA).ServerTime;
		Alpha = (Dt > UE_DOUBLE_SMALL_NUMBER) ? FMath::Clamp((QueryTime - GetChrono(IndexA).ServerTime) / Dt, 0.0, 1.0) : 0.0;
	}

	const FProjectileLagCompActorSample& SampleA = GetChrono(IndexA);
	const FProjectileLagCompActorSample& SampleB = GetChrono(IndexB);

	OutBoundsCenter = FMath::Lerp(SampleA.BoundsCenter, SampleB.BoundsCenter, Alpha);
	// Add 25% of sample separation + small margin so rotated limb interpolation never clips broadphase.
	OutBoundsRadius = FMath::Max(SampleA.BoundsRadius, SampleB.BoundsRadius)
		+ static_cast<float>(FVector::Dist(SampleA.BoundsCenter, SampleB.BoundsCenter) * 0.25)
		+ 2.0f;
	OutActorOrigin = FMath::Lerp(SampleA.ActorOrigin, SampleB.ActorOrigin, Alpha);
	OutMuzzleOrigin = FMath::Lerp(SampleA.MuzzleOrigin, SampleB.MuzzleOrigin, Alpha);

	if (OutHitboxes)
	{
		const int32 Count = FMath::Min(SampleA.HitboxCount, SampleB.HitboxCount);
		OutHitboxes->Reset(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			const FProjectileLagCompHitboxPose& PoseA = RingHitboxes[SampleA.HitboxStartIndex + i];
			const FProjectileLagCompHitboxPose& PoseB = RingHitboxes[SampleB.HitboxStartIndex + i];

			FProjectileLagCompHitboxPose& OutPose = OutHitboxes->AddDefaulted_GetRef();
			OutPose.Shape = PoseA.Shape;
			OutPose.BoneName = PoseA.BoneName;
			OutPose.Radius = FMath::Lerp(PoseA.Radius, PoseB.Radius, static_cast<float>(Alpha));
			OutPose.HalfLength = FMath::Lerp(PoseA.HalfLength, PoseB.HalfLength, static_cast<float>(Alpha));
			OutPose.HalfExtents = FMath::Lerp(PoseA.HalfExtents, PoseB.HalfExtents, Alpha);
			OutPose.WorldCenter = FMath::Lerp(PoseA.WorldCenter, PoseB.WorldCenter, Alpha);
			OutPose.WorldRotation = FQuat::Slerp(PoseA.WorldRotation, PoseB.WorldRotation, Alpha).GetNormalized();

			const FVector BoneLoc = FMath::Lerp(PoseA.BoneWorldTransform.GetLocation(), PoseB.BoneWorldTransform.GetLocation(), Alpha);
			const FQuat BoneRot = FQuat::Slerp(PoseA.BoneWorldTransform.GetRotation(), PoseB.BoneWorldTransform.GetRotation(), Alpha).GetNormalized();
			const FVector BoneScale = FMath::Lerp(PoseA.BoneWorldTransform.GetScale3D(), PoseB.BoneWorldTransform.GetScale3D(), Alpha);
			OutPose.BoneWorldTransform = FTransform(BoneRot, BoneLoc, BoneScale);
		}
	}

	return true;
}

bool FProjectileLagCompSnapshot::QueryActorOriginAtTime(
	uint32 ActorUniqueId,
	double QueryTime,
	FVector& OutOrigin,
	FVector* OutMuzzleOrigin) const
{
	if (ActorUniqueId == 0)
	{
		return false;
	}

	for (const FProjectileLagCompActorHistory& History : Actors)
	{
		if (History.ActorUniqueId == ActorUniqueId)
		{
			FVector BoundsCenter = FVector::ZeroVector;
			float BoundsRadius = 0.0f;
			FVector MuzzleOrigin = FVector::ZeroVector;
			if (History.SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, OutOrigin, MuzzleOrigin, nullptr))
			{
				if (OutMuzzleOrigin)
				{
					*OutMuzzleOrigin = MuzzleOrigin;
				}
				return true;
			}
			return false;
		}
	}

	return false;
}

bool FProjectileLagCompSnapshot::TraceSegment(
	const FVector& SegStart,
	const FVector& SegEnd,
	float SweepRadius,
	double QueryTime,
	TConstArrayView<uint32> IgnoredActorIds,
	FProjectileLagCompHit& OutHit) const
{
	const double SegLen = FVector::Dist(SegStart, SegEnd);
	const float SafeSweep = FMath::Max(0.0f, SweepRadius);

	float BestEntryT = TNumericLimits<float>::Max();
	bool bFoundAny = false;

	TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>> InterpolatedPoses;

	for (const FProjectileLagCompActorHistory& History : Actors)
	{
		if (History.ActorUniqueId == 0 || IgnoredActorIds.Contains(History.ActorUniqueId))
		{
			continue;
		}

		FVector BoundsCenter = FVector::ZeroVector;
		float BoundsRadius = 0.0f;
		FVector UnusedOrigin = FVector::ZeroVector;
		FVector UnusedMuzzle = FVector::ZeroVector;
		if (!History.SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, UnusedOrigin, UnusedMuzzle, nullptr))
		{
			continue;
		}

		if (!UE::MassProjectile::LagCompMath::IntersectSegmentSphereBroadphase(
			SegStart,
			SegEnd,
			BoundsCenter,
			BoundsRadius + SafeSweep))
		{
			continue;
		}

		InterpolatedPoses.Reset();
		if (!History.SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, UnusedOrigin, UnusedMuzzle, &InterpolatedPoses))
		{
			continue;
		}

		for (const FProjectileLagCompHitboxPose& Pose : InterpolatedPoses)
		{
			FProjectileAnalyticHit AnalyticHit;
			bool bHitShape = false;

			switch (Pose.Shape)
			{
			case EProjectileHitboxShape::Sphere:
				bHitShape = UE::MassProjectile::LagCompMath::IntersectSegmentSphere(
					SegStart,
					SegEnd,
					Pose.WorldCenter,
					Pose.Radius + SafeSweep,
					AnalyticHit);
				break;

			case EProjectileHitboxShape::Capsule:
				bHitShape = UE::MassProjectile::LagCompMath::IntersectSegmentCapsule(
					SegStart,
					SegEnd,
					Pose.WorldCenter,
					Pose.WorldRotation,
					Pose.Radius + SafeSweep,
					Pose.HalfLength,
					AnalyticHit);
				break;

			case EProjectileHitboxShape::Box:
				bHitShape = UE::MassProjectile::LagCompMath::IntersectSegmentBox(
					SegStart,
					SegEnd,
					Pose.WorldCenter,
					Pose.WorldRotation,
					Pose.HalfExtents + FVector(SafeSweep),
					AnalyticHit);
				break;
			}

			if (bHitShape && (!bFoundAny || AnalyticHit.EntryT < BestEntryT))
			{
				bFoundAny = true;
				BestEntryT = AnalyticHit.EntryT;

				AActor* TargetActor = History.Actor.Get();
				UPrimitiveComponent* TargetComp = History.MeshComponent.Get();

				FHitResult Hit(TargetActor, TargetComp, AnalyticHit.EntryPoint, AnalyticHit.EntryNormal);
				Hit.ImpactPoint = AnalyticHit.EntryPoint;
				Hit.ImpactNormal = AnalyticHit.EntryNormal;
				Hit.BoneName = Pose.BoneName;
				Hit.Time = AnalyticHit.EntryT;
				Hit.Distance = static_cast<float>(SegLen) * AnalyticHit.EntryT;
				Hit.TraceStart = SegStart;
				Hit.TraceEnd = SegEnd;
				Hit.bStartPenetrating = AnalyticHit.bStartInside;
				Hit.bBlockingHit = true;

				OutHit.Hit = Hit;
				OutHit.ExitPoint = AnalyticHit.ExitPoint;
				OutHit.ThicknessCm = static_cast<float>(FVector::Dist(AnalyticHit.EntryPoint, AnalyticHit.ExitPoint));
				OutHit.RewoundBoneTransform = Pose.BoneWorldTransform;
				OutHit.ActorUniqueId = History.ActorUniqueId;
				OutHit.bStartInside = AnalyticHit.bStartInside;
			}
		}
	}

	return bFoundAny;
}

void FProjectileLagCompSnapshot::OverlapSphere(
	const FVector& Origin,
	float Radius,
	double QueryTime,
	TConstArrayView<uint32> IgnoredActorIds,
	TArray<FProjectileLagCompOverlap>& OutOverlaps) const
{
	const double SafeRadius = FMath::Max(0.0, static_cast<double>(Radius));
	TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>> InterpolatedPoses;

	for (const FProjectileLagCompActorHistory& History : Actors)
	{
		if (History.ActorUniqueId == 0 || IgnoredActorIds.Contains(History.ActorUniqueId))
		{
			continue;
		}

		FVector BoundsCenter = FVector::ZeroVector;
		float BoundsRadius = 0.0f;
		FVector UnusedOrigin = FVector::ZeroVector;
		FVector UnusedMuzzle = FVector::ZeroVector;
		if (!History.SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, UnusedOrigin, UnusedMuzzle, nullptr))
		{
			continue;
		}

		const double BroadphaseLimit = SafeRadius + static_cast<double>(BoundsRadius);
		if (FVector::DistSquared(Origin, BoundsCenter) > BroadphaseLimit * BroadphaseLimit)
		{
			continue;
		}

		InterpolatedPoses.Reset();
		if (!History.SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, UnusedOrigin, UnusedMuzzle, &InterpolatedPoses))
		{
			continue;
		}

		bool bHitActor = false;
		double BestDist = SafeRadius + 1.0;
		FVector BestPoint = FVector::ZeroVector;
		FName BestBone = NAME_None;

		for (const FProjectileLagCompHitboxPose& Pose : InterpolatedPoses)
		{
			FVector Closest = Pose.WorldCenter;
			switch (Pose.Shape)
			{
			case EProjectileHitboxShape::Sphere:
				Closest = UE::MassProjectile::LagCompMath::ClosestPointOnSphere(Origin, Pose.WorldCenter, Pose.Radius);
				break;
			case EProjectileHitboxShape::Capsule:
				Closest = UE::MassProjectile::LagCompMath::ClosestPointOnCapsule(Origin, Pose.WorldCenter, Pose.WorldRotation, Pose.Radius, Pose.HalfLength);
				break;
			case EProjectileHitboxShape::Box:
				Closest = UE::MassProjectile::LagCompMath::ClosestPointOnBox(Origin, Pose.WorldCenter, Pose.WorldRotation, Pose.HalfExtents);
				break;
			}

			const double Dist = FVector::Dist(Origin, Closest);
			if (Dist <= SafeRadius && (!bHitActor || Dist < BestDist))
			{
				bHitActor = true;
				BestDist = Dist;
				BestPoint = Closest;
				BestBone = Pose.BoneName;
			}
		}

		if (bHitActor)
		{
			FProjectileLagCompOverlap& Entry = OutOverlaps.AddDefaulted_GetRef();
			Entry.Actor = History.Actor;
			Entry.MeshComponent = History.MeshComponent;
			Entry.BoneName = BestBone;
			Entry.ClosestPoint = BestPoint;
			Entry.ClosestDist = static_cast<float>(BestDist);
			Entry.ActorUniqueId = History.ActorUniqueId;
		}
	}
}

void FProjectileLagCompSnapshot::Reset()
{
	Actors.Reset();
	TrackedActorIds.Reset();
}
