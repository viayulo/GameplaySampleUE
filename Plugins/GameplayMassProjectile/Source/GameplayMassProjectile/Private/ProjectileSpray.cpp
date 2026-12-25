#include "ProjectileSpray.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileInterfaces.h"
#include "ProjectileSprayVisual.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileSpray)

namespace
{
	constexpr int32 SprayRayCount{ 19 };

	[[nodiscard]] double SpraySlope(const FProjectileSprayCone& Cone)
	{
		return FMath::Tan(FMath::DegreesToRadians(static_cast<double>(Cone.HalfAngleDeg)));
	}

	/** Index 0 is on the axis. Ring samples are cosmetic and never decide who gets hit. */
	[[nodiscard]] FVector SprayRay(const FQuat& Rotation, double Range, double Radius, int32 Index)
	{
		if (Index == 0) return Rotation.GetAxisX() * Range;
		const bool bInner{ Index <= 6 };
		const double Angle{ UE_TWO_PI * (bInner ? (Index - 0.5) / 6.0 : (Index - 7.0) / 12.0) };
		const double Offset{ bInner ? Radius * 0.5 : Radius };
		return Rotation.RotateVector(FVector{ Range, FMath::Cos(Angle) * Offset, FMath::Sin(Angle) * Offset });
	}

	[[nodiscard]] bool AllowsSprayTarget(UObject* Filter, AActor* Instigator, AActor* Target, UObject* Source)
	{
		return !Filter || !Filter->Implements<UProjectileTargetFilter>()
			|| IProjectileTargetFilter::Execute_ShouldAffectTarget(Filter, Instigator, Target, Source);
	}
}

AProjectileSpray::AProjectileSpray()
{
	BeamColor = FLinearColor{ 1.f, 0.19f, 0.018f, 0.85f };
	BeamWidth = 8.f;
}

bool AProjectileSpray::SupportsConfig(const UMassEntityConfigAsset& Config, const UProjectileCoreTrait& Trait) const
{
	return FMath::IsFinite(SprayRange) && SprayRange >= 1.f && HalfAngleDeg >= 1.f && HalfAngleDeg <= 75.f
		&& EndStrength >= 0.f && EndStrength <= 1.f && FMath::IsFinite(TargetInterval) && TargetInterval >= 0.f;
}

void AProjectileSpray::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AProjectileSpray, Cone);
}

FProjectileBeamSegment AProjectileSpray::GetBeamSegment() const
{
	FProjectileBeamSegment Result;
	Result.Start = Cone.Origin;
	const uint8 Center{ Cone.Reach.IsEmpty() ? uint8{ 255 } : Cone.Reach[0] };
	Result.End = Cone.Origin + Cone.Direction.GetSafeNormal() * (Cone.Range * Center / 255.0);
	Result.bBlockingHit = Center != 255;
	return Result;
}

TArray<FVector> AProjectileSpray::GetSprayTips() const
{
	TArray<FVector> Tips;
	if (Cone.Reach.Num() != SprayRayCount) return Tips;
	Tips.Reserve(SprayRayCount);
	const auto Rotation{ Cone.Direction.Rotation().Quaternion() };
	const double Radius{ Cone.Range * SpraySlope(Cone) };
	for (int32 Index{}; Index < SprayRayCount; ++Index)
	{
		Tips.Add(Cone.Origin + SprayRay(Rotation, Cone.Range, Radius, Index) * (Cone.Reach[Index] / 255.0));
	}
	return Tips;
}

bool AProjectileSpray::UpdateAim(const FVector& Origin, const FVector& Direction)
{
	if (!Core || IsActorBeingDestroyed() || Origin.ContainsNaN() || Direction.ContainsNaN() || Direction.IsNearlyZero()) return false;
	const FVector Axis{ Direction.GetSafeNormal() };
	const float Range{ FMath::Min(SprayRange, Core->CoreConfig.MaxRange) };
	bool bChanged{ Cone.Origin != Origin || Cone.Direction != Axis || Cone.Range != Range || Cone.HalfAngleDeg != HalfAngleDeg };
	const bool bTurned{ FVector::DotProduct(Axis, Cone.Direction) < 0.98 || FVector::DistSquared(Origin, Cone.Origin) > 2500.0 };
	Cone.Origin = Origin;
	Cone.Direction = Axis;
	Cone.Range = Range;
	Cone.HalfAngleDeg = HalfAngleDeg;
	auto* World{ GetWorld() };
	const double Now{ World->GetTimeSeconds() };
	// Limit cosmetic queries while continuing to test each paid pulse at its exact pose.
	if (Cone.Reach.IsEmpty() || bTurned || Now >= NextVisualTrace)
	{
		NextVisualTrace = Now + 0.05;
		Cone.Reach.SetNumZeroed(SprayRayCount);
		const auto Query{ MakeTraceQuery() };
		const auto Rotation{ Axis.Rotation().Quaternion() };
		const double Radius{ Range * SpraySlope(Cone) };
		for (int32 Index{}; Index < SprayRayCount; ++Index)
		{
			const FVector End{ Origin + SprayRay(Rotation, Range, Radius, Index) };
			FHitResult Hit;
			const bool bBlocked{ World->LineTraceSingleByChannel(Hit, Origin, End, Core->CoreConfig.TraceChannel, Query) };
			const uint8 Reach{ bBlocked ? static_cast<uint8>(FMath::Clamp(FMath::FloorToInt(Hit.Time * 255.f), 0, 254)) : uint8{ 255 } };
			bChanged |= Cone.Reach[Index] != Reach;
			Cone.Reach[Index] = Reach;
		}
	}
	if (bChanged)
	{
		SetActorLocation(Origin);
		OnRep_Cone();
	}
	return !IsActorBeingDestroyed();
}

bool AProjectileSpray::EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload)
{
	if (!CanEmitPulse() || !Projectiles.IsAuthoritativeWorld()) return false;
	TGuardValue<bool> Guard{ bDispatching, true };
	auto* World{ GetWorld() };
	const double Now{ World->GetTimeSeconds() };
	for (auto It{ NextContact.CreateIterator() }; It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= Now + UE_KINDA_SMALL_NUMBER) It.RemoveCurrent();
	}

	const FVector Start{ Cone.Origin };
	const FVector Axis{ Cone.Direction };
	const double Length{ Cone.Range };
	const double Slope{ SpraySlope(Cone) };
	const double Radius{ Length * Slope };
	const double SideScale{ FMath::Sqrt(1.0 + Slope * Slope) };
	const auto Channel{ Core->CoreConfig.TraceChannel };
	const auto Query{ MakeTraceQuery() };
	const auto Shape{ FCollisionShape::MakeBox(FVector{ Length * 0.5, Radius, Radius }) };
	TArray<FOverlapResult> Candidates;
	World->OverlapMultiByChannel(Candidates, Start + Axis * (Length * 0.5), Axis.Rotation().Quaternion(), Channel, Shape, Query);

	// Aim at collision geometry, clamping each ray to the cone rim and the end plane.
	// A multi-trace includes overlap targets but ends at the first blocker, independently on each ray.
	TArray<FHitResult> Hits;
	TMap<AActor*, FHitResult> Visible;
	const auto Probe = [&](AActor* Target, const FVector& Point)
	{
		const FVector Delta{ Point - Start };
		const double Depth{ FVector::DotProduct(Delta, Axis) };
		if (Depth <= UE_SMALL_NUMBER) return false;
		const FVector Offset{ ((Delta - Axis * Depth) * (Length / Depth)).GetClampedToMaxSize(Radius) };
		World->LineTraceMultiByChannel(Hits, Start, Start + Axis * Length + Offset, Channel, Query);
		for (const auto& Hit : Hits)
		{
			if (Hit.GetActor() != Target || Hit.bStartPenetrating) continue;
			auto* Previous{ Visible.Find(Target) };
			if (!Previous || Hit.Distance < Previous->Distance) Visible.Add(Target, Hit);
			return true;
		}
		return false;
	};

	for (const auto& Overlap : Candidates)
	{
		auto* Target{ Overlap.GetActor() };
		auto* Component{ Overlap.GetComponent() };
		if (!IsValid(Target) || !IsValid(Component) || NextContact.Contains(Target)) continue;
		// The overlap box includes the corners outside the jet. Cull only bounds fully outside its sides.
		const auto& Bounds{ Component->GetBounds() };
		const FVector Delta{ Bounds.Origin - Start };
		const double Depth{ FVector::DotProduct(Delta, Axis) };
		const double MaxOffset{ Depth * Slope + Bounds.SphereRadius * SideScale };
		if (MaxOffset < 0.0 || (Delta - Axis * Depth).SizeSquared() > MaxOffset * MaxOffset) continue;
		if (Probe(Target, Bounds.Origin)) continue;
		// Try an exposed near edge when the pivot is behind cover or outside the cone.
		FVector NearPoint;
		if (Component->GetClosestPointOnCollision(Start, NearPoint) > 0.f) Probe(Target, NearPoint);
	}

	TArray<FProjectileImpactEvent, TInlineAllocator<8>> Events;
	auto* Shooter{ Source.Instigator.Get() };
	auto* SourceObject{ Source.SourceObject.Get() };
	for (const auto& Pair : Visible)
	{
		AActor* Target{ Pair.Key };
		if (!IsValid(Target) || !AllowsSprayTarget(SourceObject, Shooter, Target, SourceObject)
			|| (Shooter != SourceObject && !AllowsSprayTarget(Shooter, Shooter, Target, SourceObject))) continue;
		if (TargetInterval > 0.f) NextContact.Add(Target, Now + TargetInterval);
		auto& Event{ Events.AddDefaulted_GetRef() };
		Event.ImpactType = EProjectileImpactType::SprayPulse;
		Event.Hit = Pair.Value;
		Event.DistanceTraveled = Pair.Value.Distance;
		const float Depth{ static_cast<float>(FVector::DotProduct(Pair.Value.ImpactPoint - Start, Axis) / Length) };
		Event.SprayStrength = FMath::Lerp(1.f, EndStrength, FMath::Clamp(Depth, 0.f, 1.f));
	}
	// If several actors share one Ability System Component, the closest contact wins.
	Events.Sort([](const FProjectileImpactEvent& A, const FProjectileImpactEvent& B)
	{
		return A.DistanceTraveled < B.DistanceTraveled;
	});
	DispatchContacts(Projectiles, Events, Payload);
	return true;
}

void AProjectileSpray::OnRep_Cone()
{
	const auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || Projectiles->IsFXDisabledForWorld() || Cone.Reach.Num() != SprayRayCount) return;
	if (!HasAuthority()) SetActorLocation(Cone.Origin);
	const auto Tips{ GetSprayTips() };
	if (BeamWidth > 0.f)
	{
		if (!SprayVisual)
		{
			SprayVisual = NewObject<UProjectileSprayVisual>(this);
			SprayVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SprayVisual->SetCanEverAffectNavigation(false);
			SprayVisual->Color = BeamColor;
			SprayVisual->Width = BeamWidth;
			SprayVisual->RegisterComponent();
		}
		SprayVisual->UpdateCone(Cone.Origin, Tips);
	}
	UpdateSprayEffects(Cone, Tips);
	SprayUpdated(Cone, Tips);
}
