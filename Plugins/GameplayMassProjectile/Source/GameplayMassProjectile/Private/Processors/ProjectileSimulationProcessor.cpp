#include "Processors/ProjectileSimulationProcessor.h"
#include "Chaos/ChaosEngineInterface.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityHandle.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "MassRequirements.h"
#include "Math/Quat.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileContextPool.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileLagCompHistory.h"
#include "ProjectileLagCompMath.h"
#include "ProjectileLog.h"
#include "ProjectileRicochetTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::MassProjectile::Private
{
	static constexpr float MaxFrameDtSeconds = 0.1f;
	static constexpr float MaxSubstepDtSeconds = 1.0f / 60.0f;

	static TAutoConsoleVariable<int32> CVarMaxResolveIterations(
		TEXT("mp.MaxResolveIterations"),
		0,
		TEXT("Optional override (>0) for max projectile hit resolve iterations per frame."),
		ECVF_Default);

	struct [[nodiscard("Keep the guard alive while using the worker buffer.")]] FScopedWorkerBuffer
	{
		FProjectileWorkerBufferPool& Pool;
		FProjectileWorkerBuffer* Buffer{nullptr};

		explicit FScopedWorkerBuffer(FProjectileWorkerBufferPool& InPool)
			: Pool(InPool)
			, Buffer(InPool.Acquire())
		{
		}

		~FScopedWorkerBuffer()
		{
			Pool.Release(Buffer);
		}

		FScopedWorkerBuffer(const FScopedWorkerBuffer&) = delete;
		FScopedWorkerBuffer& operator=(const FScopedWorkerBuffer&) = delete;
	};

	static void EmitTerminalHit(
		FProjectileWorkerBuffer& Buffer,
		FMassEntityHandle Entity,
		uint32 ContextHandle,
		const FHitResult& Hit,
		const FVector& ImpactVelocity,
		float DistanceTraveled,
		float SpeedRatio,
		uint8 PenetrationCount,
		uint8 BounceCount,
		bool bAuthoritative,
		bool bPredicted,
		bool bFromHitbox = false)
	{
		FProjectileTerminalHitRecord& Record = Buffer.TerminalHits.AddDefaulted_GetRef();
		Record.Entity = Entity;
		Record.ContextHandle = ContextHandle;
		Record.Hit = Hit;
		Record.ImpactVelocity = ImpactVelocity;
		Record.DistanceTraveled = DistanceTraveled;
		Record.SpeedRatio = SpeedRatio;
		Record.PenetrationCount = PenetrationCount;
		Record.BounceCount = BounceCount;
		Record.bAuthoritative = bAuthoritative;
		Record.bPredicted = bPredicted;
		Record.bFromHitbox = bFromHitbox;
	}

	static void EmitExpiry(
		FProjectileWorkerBuffer& Buffer,
		FMassEntityHandle Entity,
		uint32 ContextHandle,
		const FVector& Location,
		const FVector& Velocity,
		float DistanceTraveled,
		float SpeedRatio,
		uint8 PenetrationCount,
		uint8 BounceCount,
		bool bAuthoritative,
		bool bPredicted)
	{
		FProjectileExpiryRecord& Record = Buffer.Expiries.AddDefaulted_GetRef();
		Record.Entity = Entity;
		Record.ContextHandle = ContextHandle;
		Record.Location = Location;
		Record.Velocity = Velocity;
		Record.DistanceTraveled = DistanceTraveled;
		Record.SpeedRatio = SpeedRatio;
		Record.PenetrationCount = PenetrationCount;
		Record.BounceCount = BounceCount;
		Record.bAuthoritative = bAuthoritative;
		Record.bPredicted = bPredicted;
	}

	static void EmitMidFlightEvent(
		FProjectileWorkerBuffer& Buffer,
		EProjectileImpactType ImpactType,
		FMassEntityHandle Entity,
		uint32 ContextHandle,
		const FHitResult& Hit,
		const FVector& ImpactVelocity,
		float DistanceTraveled,
		float SpeedRatio,
		uint8 PenetrationCount,
		uint8 BounceCount,
		bool bAuthoritative,
		bool bPredicted,
		bool bFromHitbox = false)
	{
		FProjectileMidFlightEventRecord& Record = Buffer.ImpactEvents.AddDefaulted_GetRef();
		Record.ContextHandle = ContextHandle;
		Record.Event.ImpactType = ImpactType;
		Record.Event.Handle.Entity = Entity;
		Record.Event.Hit = Hit;
		Record.Event.ImpactVelocity = ImpactVelocity;
		Record.Event.DistanceTraveled = DistanceTraveled;
		Record.Event.SpeedRatio = SpeedRatio;
		Record.Event.PenetrationCount = PenetrationCount;
		Record.Event.BounceCount = BounceCount;
		Record.Event.bAuthoritative = bAuthoritative;
		Record.Event.bPredicted = bPredicted;
		Record.Event.bFromHitbox = bFromHitbox;
	}

	[[nodiscard]] static bool TryResolveRicochet(
		const FProjectileRicochetConfigSharedFragment& RicochetConfig,
		FProjectileRicochetStateFragment& RicochetState,
		const FHitResult& Hit,
		const FVector& SnapLocation,
		const FVector& ImpactNormal,
		FVector& InOutVelocity,
		FVector& OutMoveDir,
		double& InOutRemainingStepDist,
		double DistToHit,
		FVector& OutNextSegStart,
		FProjectileKinematicsFragment& Kinematics,
		const FProjectileLifecycleFragment& Lifecycle,
		FMassEntityHandle Entity,
		uint8 PenetrationCount,
		float SpeedRatio,
		bool bAuthoritative,
		bool bPredicted,
		FProjectileWorkerBuffer& WorkerBuffer,
		bool bFromHitbox = false)
	{
		if (RicochetState.RemainingBounces == 0)
		{
			return false;
		}

		const EPhysicalSurface SurfaceType{UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get())};
		const int32 SurfaceIdx{FMath::Clamp(
			static_cast<int32>(SurfaceType),
			0,
			FProjectileRicochetConfigSharedFragment::NumSurfaceTypes - 1)};
		const FProjectileRicochetSurfaceParams& SurfaceParams{RicochetConfig.SurfaceParams[SurfaceIdx]};

		if (SurfaceParams.RicochetChance <= 0.0f)
		{
			return false;
		}

		const FVector InDir = InOutVelocity.GetSafeNormal();
		if (InDir.IsNearlyZero() || ImpactNormal.IsNearlyZero())
		{
			return false;
		}

		const double SinGrazing = FMath::Clamp(-FVector::DotProduct(InDir, ImpactNormal), 0.0, 1.0);
		const float GrazingAngleDeg = FMath::RadiansToDegrees(static_cast<float>(FMath::Asin(SinGrazing)));
		if (GrazingAngleDeg > SurfaceParams.MaxGrazingAngleDeg)
		{
			return false;
		}

		const uint32 AttemptIndex{static_cast<uint32>(RicochetState.AttemptCount)};
		++RicochetState.AttemptCount;

		if (SurfaceParams.RicochetChance < 1.0f
			&& !UProjectileRicochetTrait::RollDeterministicRicochetChance(SurfaceParams.RicochetChance, RicochetState.Seed, AttemptIndex))
		{
			return false;
		}

		const FVector IdealReflectedVel =
			(InOutVelocity - 2.0 * FVector::DotProduct(InOutVelocity, ImpactNormal) * ImpactNormal)
			* static_cast<double>(SurfaceParams.SpeedRetention);

		FVector ReflectedVel{IdealReflectedVel};
		if (SurfaceParams.DirectionSpreadHalfAngleDeg > KINDA_SMALL_NUMBER)
		{
			const double ReflectedSpeed{IdealReflectedVel.Size()};
			if (ReflectedSpeed > KINDA_SMALL_NUMBER)
			{
				const FVector IdealReflectedDir{IdealReflectedVel / ReflectedSpeed};
				const FVector VariedDir{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(
					IdealReflectedDir,
					ImpactNormal,
					SurfaceParams.DirectionSpreadHalfAngleDeg,
					RicochetState.Seed,
					AttemptIndex)};
				ReflectedVel = VariedDir * ReflectedSpeed;
			}
		}

		--RicochetState.RemainingBounces;
		const uint8 BounceCount = static_cast<uint8>(RicochetConfig.MaxBounces - RicochetState.RemainingBounces);

		Kinematics.Location = SnapLocation;
		Kinematics.Velocity = FVector3f(ReflectedVel);

		EmitMidFlightEvent(
			WorkerBuffer,
			EProjectileImpactType::Ricocheted,
			Entity,
			Lifecycle.ContextHandle,
			Hit,
			InOutVelocity,
			Lifecycle.DistanceTraveled,
			SpeedRatio,
			PenetrationCount,
			BounceCount,
			bAuthoritative,
			bPredicted,
			bFromHitbox);

		InOutVelocity = ReflectedVel;
		OutMoveDir = InOutVelocity.GetSafeNormal();
		InOutRemainingStepDist = FMath::Max(0.0, (InOutRemainingStepDist - DistToHit) * static_cast<double>(SurfaceParams.SpeedRetention));
		OutNextSegStart = SnapLocation;
		return true;
	}

	[[nodiscard]] static bool TryResolvePenetration(
		const FProjectileCoreConfigSharedFragment& CoreConfig,
		const FProjectilePenetrationConfigSharedFragment& PenetrationConfig,
		FProjectilePenetrationStateFragment& PenetrationState,
		const FHitResult& Hit,
		const FProjectileLagCompHit* OptionalLagCompHit,
		const FVector& MoveDir,
		FCollisionQueryParams& InOutQueryParams,
		TArray<uint32, TInlineAllocator<8>>& InOutLagCompIgnoredIds,
		FVector& InOutVelocity,
		double& InOutRemainingStepDist,
		double DistToHit,
		FVector& OutNextSegStart,
		FProjectileKinematicsFragment& Kinematics,
		FProjectileLifecycleFragment& Lifecycle,
		FMassEntityHandle Entity,
		uint8 BounceCount,
		float CurrentSpeed,
		float SpeedRatio,
		bool bAuthoritative,
		bool bPredicted,
		FProjectileWorkerBuffer& WorkerBuffer,
		bool bFromHitbox = false)
	{
		if (PenetrationState.RemainingPower <= 0.0f)
		{
			return false;
		}

		UPrimitiveComponent* HitComp = Hit.GetComponent();
		if ((!OptionalLagCompHit && !HitComp) || MoveDir.IsNearlyZero())
		{
			return false;
		}

		const EPhysicalSurface SurfaceType = UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get());
		const int32 SurfaceIdx = FMath::Clamp(
			static_cast<int32>(SurfaceType),
			0,
			FProjectilePenetrationConfigSharedFragment::NumSurfaceTypes - 1);
		const float Resistance = PenetrationConfig.SurfaceResistance[SurfaceIdx];
		const float EffectiveLossPerCm = PenetrationConfig.EnergyLossPerCm * Resistance;

		const float MaxThickness = (EffectiveLossPerCm > KINDA_SMALL_NUMBER)
			? FMath::Min(PenetrationConfig.MaxProbeThicknessCm, PenetrationState.RemainingPower / EffectiveLossPerCm)
			: PenetrationConfig.MaxProbeThicknessCm;

		if (MaxThickness <= KINDA_SMALL_NUMBER)
		{
			return false;
		}

		const FVector EntryPoint(Hit.ImpactPoint);
		FVector ExitPoint = EntryPoint;
		float ThicknessCm = 0.0f;
		if (OptionalLagCompHit != nullptr)
		{
			ExitPoint = OptionalLagCompHit->ExitPoint;
			ThicknessCm = OptionalLagCompHit->ThicknessCm;
			if (ThicknessCm > MaxThickness)
			{
				return false;
			}
		}
		else
		{
			const FVector ProbeStart = EntryPoint + MoveDir * (static_cast<double>(MaxThickness) + static_cast<double>(CoreConfig.SkinOffsetCm));

			FCollisionQueryParams ReverseParams(SCENE_QUERY_STAT(MassProjectilePenetrationReverse), false);
			ReverseParams.bTraceComplex = false;

			FHitResult ExitHit;
			const bool bFoundExit = HitComp->LineTraceComponent(ExitHit, ProbeStart, EntryPoint, ReverseParams);
			if (!bFoundExit || ExitHit.bStartPenetrating)
			{
				return false;
			}

			ExitPoint = FVector(ExitHit.ImpactPoint);
			ThicknessCm = static_cast<float>(FVector::Dist(EntryPoint, ExitPoint));
		}

		const float EnergyCost = ThicknessCm * EffectiveLossPerCm;
		if (EnergyCost > PenetrationState.RemainingPower)
		{
			return false;
		}

		const float PowerBefore = PenetrationState.RemainingPower;
		const float PowerAfter = FMath::Max(0.0f, PowerBefore - EnergyCost);
		const float PowerRatio = (PowerBefore > KINDA_SMALL_NUMBER) ? FMath::Clamp(PowerAfter / PowerBefore, 0.0f, 1.0f) : 0.0f;
		const float ExitSpeed = CurrentSpeed * FMath::Sqrt(PowerRatio);
		if (ExitSpeed < PenetrationConfig.MinExitSpeed)
		{
			return false;
		}

		PenetrationState.RemainingPower = PowerAfter;
		++PenetrationState.PenetrationCount;

		if (AActor* HitActor = Hit.GetActor())
		{
			PenetrationState.RecentHits[PenetrationState.NextRecentHitSlot] = HitActor;
			PenetrationState.NextRecentHitSlot = static_cast<uint8>((PenetrationState.NextRecentHitSlot + 1) & 1);
			const uint32 HitActorId = HitActor->GetUniqueID();
			InOutQueryParams.AddIgnoredActor(HitActorId);
			InOutLagCompIgnoredIds.AddUnique(HitActorId);
		}

		const FVector ExitLocation = ExitPoint + MoveDir * static_cast<double>(CoreConfig.SkinOffsetCm);
		const FVector ExitVelocity = MoveDir * static_cast<double>(ExitSpeed);

		Kinematics.Location = ExitLocation;
		Kinematics.Velocity = FVector3f(ExitVelocity);
		Lifecycle.DistanceTraveled += ThicknessCm;

		EmitMidFlightEvent(
			WorkerBuffer,
			EProjectileImpactType::Penetrated,
			Entity,
			Lifecycle.ContextHandle,
			Hit,
			InOutVelocity,
			Lifecycle.DistanceTraveled,
			SpeedRatio,
			PenetrationState.PenetrationCount,
			BounceCount,
			bAuthoritative,
			bPredicted,
			bFromHitbox);

		InOutVelocity = ExitVelocity;
		InOutRemainingStepDist = FMath::Max(0.0, InOutRemainingStepDist - DistToHit - static_cast<double>(ThicknessCm));
		OutNextSegStart = ExitLocation;
		return true;
	}

	static void ApplyGuidanceSubstep(
		const FProjectileGuidanceConfigSharedFragment& GuidanceConfig,
		FProjectileGuidanceStateFragment& GuidanceState,
		const UProjectileWorldSubsystem& Subsystem,
		const FVector& ProjectileLocation,
		float ProjectileAge,
		float SubstepDt,
		float SnapshotDt,
		FVector& InOutVelocity)
	{
		if (ProjectileAge < GuidanceConfig.ArmingDelay || GuidanceState.Mode == EProjectileGuidanceMode::None)
		{
			return;
		}

		FVector TargetPos = FVector::ZeroVector;
		FVector TargetVel = FVector::ZeroVector;
		bool bHasTarget = false;

		switch (GuidanceState.Mode)
		{
		case EProjectileGuidanceMode::WorldLocation:
			TargetPos = GuidanceState.TargetLocation;
			TargetVel = FVector::ZeroVector;
			bHasTarget = true;
			break;

		case EProjectileGuidanceMode::TargetComponent:
			TargetPos = GuidanceState.TargetLocation;
			if (GuidanceState.bHasPrevTargetLocation && SnapshotDt > KINDA_SMALL_NUMBER)
			{
				TargetVel = (GuidanceState.TargetLocation - GuidanceState.PrevTargetLocation) / static_cast<double>(SnapshotDt);
			}
			bHasTarget = true;
			break;

		case EProjectileGuidanceMode::SharedChannel:
			{
				FVector ChannelLoc = FVector::ZeroVector;
				FVector ChannelPrevLoc = FVector::ZeroVector;
				bool bChannelHasPrev = false;
				float ChannelDt = SnapshotDt;
				if (Subsystem.ReadGuidanceChannelSnapshot(GuidanceState.ChannelId, ChannelLoc, ChannelPrevLoc, bChannelHasPrev, ChannelDt))
				{
					GuidanceState.bAwaitingChannelSnapshot = false;
					GuidanceState.TargetLocation = ChannelLoc;
					GuidanceState.PrevTargetLocation = ChannelPrevLoc;
					GuidanceState.bHasValidTargetLocation = true;
					GuidanceState.bHasPrevTargetLocation = bChannelHasPrev;

					TargetPos = ChannelLoc;
					if (bChannelHasPrev && ChannelDt > KINDA_SMALL_NUMBER)
					{
						TargetVel = (ChannelLoc - ChannelPrevLoc) / static_cast<double>(ChannelDt);
					}
					bHasTarget = true;
				}
				else if (GuidanceState.bAwaitingChannelSnapshot)
				{
					// Launch and the first channel snapshot can arrive on different ticks.
					return;
				}
				else if (GuidanceConfig.LockLossPolicy == EProjectileLockLossPolicy::HoldLastLocation
					&& GuidanceState.bHasValidTargetLocation)
				{
					GuidanceState.Mode = EProjectileGuidanceMode::WorldLocation;
					GuidanceState.PrevTargetLocation = GuidanceState.TargetLocation;
					GuidanceState.bHasPrevTargetLocation = false;
					TargetPos = GuidanceState.TargetLocation;
					TargetVel = FVector::ZeroVector;
					bHasTarget = true;
				}
				else
				{
					GuidanceState.Mode = EProjectileGuidanceMode::None;
					GuidanceState.bHasValidTargetLocation = false;
					GuidanceState.bHasPrevTargetLocation = false;
					bHasTarget = false;
				}
			}
			break;

		default:
			break;
		}

		if (!bHasTarget)
		{
			return;
		}

		const FVector ToTarget = TargetPos - ProjectileLocation;
		const double RangeSq = ToTarget.SizeSquared();
		if (RangeSq <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const double Range = FMath::Sqrt(RangeSq);
		const FVector ToTargetDir = ToTarget / Range;

		const double Speed = InOutVelocity.Size();
		const FVector CurrentDir = (Speed > KINDA_SMALL_NUMBER) ? (InOutVelocity / Speed) : ToTargetDir;

		const double MinCosCone = FMath::Cos(FMath::DegreesToRadians(static_cast<double>(GuidanceConfig.MaxSeekerHalfAngleDeg)));
		if (FVector::DotProduct(CurrentDir, ToTargetDir) < MinCosCone)
		{
			if (GuidanceConfig.LockLossPolicy == EProjectileLockLossPolicy::HoldLastLocation)
			{
				GuidanceState.Mode = EProjectileGuidanceMode::WorldLocation;
			}
			else
			{
				GuidanceState.Mode = EProjectileGuidanceMode::None;
			}
			return;
		}

		FVector DesiredDir = ToTargetDir;
		if (GuidanceConfig.GuidanceLaw == EProjectileGuidanceLaw::ProportionalNavigation && Speed > KINDA_SMALL_NUMBER)
		{
			const FVector RelVel = TargetVel - InOutVelocity;
			const FVector Omega = FVector::CrossProduct(ToTarget, RelVel) / FMath::Max(RangeSq, 1.0);
			const double ClosingSpeed = FMath::Max(-FVector::DotProduct(ToTarget, RelVel) / Range, Speed);
			const FVector LateralAccel = static_cast<double>(GuidanceConfig.NavigationConstant)
				* ClosingSpeed
				* FVector::CrossProduct(Omega, ToTargetDir);
			const FVector SteeredVel = InOutVelocity + LateralAccel * static_cast<double>(SubstepDt);
			DesiredDir = SteeredVel.GetSafeNormal(UE_SMALL_NUMBER, ToTargetDir);
		}

		const double MaxTurnRad = FMath::DegreesToRadians(static_cast<double>(GuidanceConfig.TurnRateDegPerSec)) * static_cast<double>(SubstepDt);
		FVector NewDir = DesiredDir;
		if (MaxTurnRad > 0.0)
		{
			const double Dot = FMath::Clamp(FVector::DotProduct(CurrentDir, DesiredDir), -1.0, 1.0);
			const double Angle = FMath::Acos(Dot);
			if (Angle > MaxTurnRad)
			{
				const FQuat FullRot = FQuat::FindBetweenNormals(CurrentDir, DesiredDir);
				const double Alpha = MaxTurnRad / Angle;
				const FQuat StepRot = FQuat::Slerp(FQuat::Identity, FullRot, static_cast<float>(Alpha));
				NewDir = StepRot.RotateVector(CurrentDir).GetSafeNormal();
			}
		}
		else
		{
			NewDir = CurrentDir;
		}

		double NewSpeed = Speed;
		if (GuidanceConfig.Acceleration > 0.0f)
		{
			NewSpeed = FMath::Min(
				Speed + static_cast<double>(GuidanceConfig.Acceleration) * static_cast<double>(SubstepDt),
				static_cast<double>(GuidanceConfig.MaxSpeed));
		}
		else if (GuidanceConfig.MaxSpeed > 0.0f && NewSpeed > static_cast<double>(GuidanceConfig.MaxSpeed))
		{
			NewSpeed = static_cast<double>(GuidanceConfig.MaxSpeed);
		}

		InOutVelocity = NewDir * NewSpeed;
	}

	static void AppendImpactFX(
		FProjectileWorkerBuffer& WorkerBuffer,
		const FProjectileFXRoutingSharedFragment& FXRouting,
		const UProjectileWorldSubsystem& Subsystem,
		const FHitResult& Hit,
		const FVector& SnapLocation,
		bool bAuthoritative)
	{
		if (FXRouting.ImpactChannel == FProjectileFXRoutingSharedFragment::InvalidChannel)
		{
			return;
		}

		if (!Subsystem.IsLocationWithinFXDistance(SnapLocation, FXRouting.MaxFXDistance))
		{
			return;
		}

		const EPhysicalSurface SurfaceType = UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get());
		const int32 SurfaceIdx = FMath::Clamp(static_cast<int32>(SurfaceType), 0, 62);

		FProjectileImpactFXEntry& Entry = WorkerBuffer.ImpactFX.AddDefaulted_GetRef();
		Entry.ChannelIndex = FXRouting.ImpactChannel;
		Entry.Location = SnapLocation;
		Entry.Normal = FVector3f(FVector(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
		Entry.SurfaceVariant = FXRouting.SurfaceVariant[SurfaceIdx];
		Entry.ImpactCategory = FXRouting.ImpactCategory;
		Entry.Scale = FXRouting.ImpactScale;
		Entry.bAuthoritative = bAuthoritative;
	}

}

UProjectileSimulationProcessor::UProjectileSimulationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = false;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::Simulation;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::Snapshot);
}

void UProjectileSimulationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FProjectileKinematicsFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FProjectileLifecycleFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FProjectileFlyingTag>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FProjectileCoreConfigSharedFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FProjectileAuthoritativeTag>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FProjectilePredictedTag>(EMassFragmentPresence::Optional);

	EntityQuery.AddConstSharedRequirement<FProjectileBallisticsConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectileRicochetConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FProjectileRicochetStateFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectilePenetrationConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FProjectilePenetrationStateFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectileStickyConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectileGuidanceConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FProjectileGuidanceStateFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectileFXRoutingSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FProjectileNetConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FProjectileNetFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
}

void UProjectileSimulationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_Simulation);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Simulation);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!World || !Subsystem)
	{
		return;
	}

	const float FrameDt = FMath::Min(Context.GetDeltaTimeSeconds(), UE::MassProjectile::Private::MaxFrameDtSeconds);
	if (FrameDt <= 0.0f)
	{
		return;
	}

	const float WorldGravityZ = Subsystem->GetCachedWorldGravityZ();
	const float SnapshotDt = Subsystem->GetLastSnapshotFrameDt();
	const int32 CVarResolveOverride = UE::MassProjectile::Private::CVarMaxResolveIterations.GetValueOnAnyThread();
	const bool bFXEnabled = !Subsystem->IsFXDisabledForWorld();
	const bool bGatherBodyTrailInSim = bFXEnabled
		&& (static_cast<int32>(Subsystem->GetActiveContextCount()) >= UE::MassProjectile::GetFXParallelGatherMin());
	Subsystem->SetDidParallelFXGatherThisFrame(bGatherBodyTrailInSim);

	const FProjectileLagCompSnapshot* LagCompSnapshot = Subsystem->HasActiveLagCompSnapshot() ? &Subsystem->GetLagCompSnapshot() : nullptr;
	const double FrameServerTime = Subsystem->GetCachedFrameServerTime();

	const double StartTimeSeconds = FPlatformTime::Seconds();

	EntityQuery.ParallelForEachEntityChunk(Context, [World, Subsystem, FrameDt, WorldGravityZ, SnapshotDt, CVarResolveOverride, bFXEnabled, bGatherBodyTrailInSim, LagCompSnapshot, FrameServerTime](FMassExecutionContext& ChunkContext)
	{
		UE::MassProjectile::Private::FScopedWorkerBuffer ScopedBuffer(Subsystem->GetWorkerBufferPool());
		FProjectileWorkerBuffer* WorkerBuffer = ScopedBuffer.Buffer;
		if (!WorkerBuffer)
		{
			return;
		}

		const FProjectileCoreConfigSharedFragment& CoreConfig = ChunkContext.GetConstSharedFragment<FProjectileCoreConfigSharedFragment>();
		const TArrayView<FProjectileKinematicsFragment> KinematicsList = ChunkContext.GetMutableFragmentView<FProjectileKinematicsFragment>();
		const TArrayView<FProjectileLifecycleFragment> LifecycleList = ChunkContext.GetMutableFragmentView<FProjectileLifecycleFragment>();

		const FProjectileBallisticsConfigSharedFragment* BallisticsConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectileBallisticsConfigSharedFragment>();
		const FProjectileRicochetConfigSharedFragment* RicochetConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectileRicochetConfigSharedFragment>();
		const FProjectilePenetrationConfigSharedFragment* PenetrationConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectilePenetrationConfigSharedFragment>();
		const FProjectileStickyConfigSharedFragment* StickyConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectileStickyConfigSharedFragment>();
		const FProjectileGuidanceConfigSharedFragment* GuidanceConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectileGuidanceConfigSharedFragment>();
		const FProjectileFXRoutingSharedFragment* FXRouting = ChunkContext.GetConstSharedFragmentPtr<FProjectileFXRoutingSharedFragment>();
		const FProjectileNetConfigSharedFragment* NetConfig = ChunkContext.GetConstSharedFragmentPtr<FProjectileNetConfigSharedFragment>();

		const bool bHasBallistics = (BallisticsConfig != nullptr);
		const bool bHasRicochet = (RicochetConfig != nullptr) && ChunkContext.DoesArchetypeHaveFragment<FProjectileRicochetStateFragment>();
		const bool bHasPenetration = (PenetrationConfig != nullptr) && ChunkContext.DoesArchetypeHaveFragment<FProjectilePenetrationStateFragment>();
		const bool bHasSticky = (StickyConfig != nullptr);
		const bool bHasGuidance = (GuidanceConfig != nullptr) && ChunkContext.DoesArchetypeHaveFragment<FProjectileGuidanceStateFragment>();
		const bool bHasFX = (FXRouting != nullptr);
		const bool bHasNet = ChunkContext.DoesArchetypeHaveFragment<FProjectileNetFragment>();

		const bool bAuthoritative = ChunkContext.DoesArchetypeHaveTag<FProjectileAuthoritativeTag>();
		const bool bPredicted = ChunkContext.DoesArchetypeHaveTag<FProjectilePredictedTag>();
		const bool bChunkSupportsLagComp = bAuthoritative
			&& bHasNet
			&& (NetConfig != nullptr)
			&& (NetConfig->LagCompMode != ELagCompMode::None)
			&& (LagCompSnapshot != nullptr)
			&& LagCompSnapshot->HasActors();

		const int32 NumSubsteps = FMath::Max(1, FMath::CeilToInt(FrameDt / UE::MassProjectile::Private::MaxSubstepDtSeconds));
		const float SubstepDt = FrameDt / static_cast<float>(NumSubsteps);

		const bool bUseSphereSweep = CoreConfig.TraceRadius > 0.0f;
		const FCollisionShape SweepShape = bUseSphereSweep ? FCollisionShape::MakeSphere(CoreConfig.TraceRadius) : FCollisionShape();

		// Fast path for simple straight-line standalone projectiles without FX or Net: zero extra fragment views or branches.
		if (!bHasBallistics && !bHasRicochet && !bHasPenetration && !bHasSticky && !bHasGuidance && !bHasFX && !bHasNet)
		{
			for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
				FProjectileLifecycleFragment& Lifecycle = LifecycleList[EntityIt];
				if (Lifecycle.bSkipFlight)
				{
					continue;
				}
				const FMassEntityHandle Entity = ChunkContext.GetEntity(EntityIt);

				FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MassProjectileTrace), false);
				QueryParams.bReturnPhysicalMaterial = true;

				if (const FProjectileContextSlot* ContextSlot = Subsystem->ResolveContext(Lifecycle.ContextHandle))
				{
					for (const uint32 IgnoredActorId : ContextSlot->IgnoredActorIds)
					{
						QueryParams.AddIgnoredActor(IgnoredActorId);
					}
				}

				const FVector Velocity(Kinematics.Velocity);
				const float Speed = static_cast<float>(Velocity.Size());
				const float SpeedRatio = (Lifecycle.InitialSpeed > KINDA_SMALL_NUMBER) ? (Speed / Lifecycle.InitialSpeed) : 1.0f;
				const FVector StepDelta = Velocity * SubstepDt;
				const float StepDistance = Speed * SubstepDt;

				for (int32 Substep = 0; Substep < NumSubsteps; ++Substep)
				{
					Kinematics.PreviousLocation = Kinematics.Location;
					Kinematics.Location += StepDelta;
					Lifecycle.Age += SubstepDt;

					FHitResult Hit;
					const bool bHit = bUseSphereSweep
						? World->SweepSingleByChannel(Hit, Kinematics.PreviousLocation, Kinematics.Location, FQuat::Identity, CoreConfig.TraceChannel, SweepShape, QueryParams)
						: World->LineTraceSingleByChannel(Hit, Kinematics.PreviousLocation, Kinematics.Location, CoreConfig.TraceChannel, QueryParams);

					if (bHit)
					{
						const FVector HitLocation(Hit.Location);
						Lifecycle.DistanceTraveled += static_cast<float>(FVector::Dist(Kinematics.PreviousLocation, HitLocation));
						const FVector HitNormal(Hit.Normal);
						Kinematics.Location = HitLocation + HitNormal * CoreConfig.SkinOffsetCm;

						UE::MassProjectile::Private::EmitTerminalHit(
							*WorkerBuffer,
							Entity,
							Lifecycle.ContextHandle,
							Hit,
							Velocity,
							Lifecycle.DistanceTraveled,
							SpeedRatio,
							0,
							0,
							bAuthoritative,
							bPredicted);
						break;
					}

					Lifecycle.DistanceTraveled += StepDistance;
					if (Lifecycle.Age >= CoreConfig.MaxLifetime || Lifecycle.DistanceTraveled >= CoreConfig.MaxRange)
					{
						UE::MassProjectile::Private::EmitExpiry(
							*WorkerBuffer,
							Entity,
							Lifecycle.ContextHandle,
							Kinematics.Location,
							Velocity,
							Lifecycle.DistanceTraveled,
							SpeedRatio,
							0,
							0,
							bAuthoritative,
							bPredicted);
						break;
					}
				}
			}
			return;
		}

		// General path for chunks using Ballistics, Ricochet, Penetration, Sticky, and/or Guidance.
		const TArrayView<FProjectileRicochetStateFragment> RicochetStateList =
			bHasRicochet ? ChunkContext.GetMutableFragmentView<FProjectileRicochetStateFragment>() : TArrayView<FProjectileRicochetStateFragment>();
		const TArrayView<FProjectilePenetrationStateFragment> PenetrationStateList =
			bHasPenetration ? ChunkContext.GetMutableFragmentView<FProjectilePenetrationStateFragment>() : TArrayView<FProjectilePenetrationStateFragment>();
		const TArrayView<FProjectileGuidanceStateFragment> GuidanceStateList =
			bHasGuidance ? ChunkContext.GetMutableFragmentView<FProjectileGuidanceStateFragment>() : TArrayView<FProjectileGuidanceStateFragment>();
		const TArrayView<FProjectileNetFragment> NetStateList =
			bHasNet ? ChunkContext.GetMutableFragmentView<FProjectileNetFragment>() : TArrayView<FProjectileNetFragment>();

		const int32 MaxResolveIters = (CVarResolveOverride > 0)
			? CVarResolveOverride
			: FMath::Max(1, CoreConfig.MaxResolveIterationsPerFrame);

		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
			FProjectileLifecycleFragment& Lifecycle = LifecycleList[EntityIt];
			if (Lifecycle.bSkipFlight)
			{
				continue;
			}
			FProjectileRicochetStateFragment* RicochetState = bHasRicochet ? &RicochetStateList[EntityIt] : nullptr;
			FProjectilePenetrationStateFragment* PenetrationState = bHasPenetration ? &PenetrationStateList[EntityIt] : nullptr;
			FProjectileGuidanceStateFragment* GuidanceState = bHasGuidance ? &GuidanceStateList[EntityIt] : nullptr;
			FProjectileNetFragment* NetState = bHasNet ? &NetStateList[EntityIt] : nullptr;
			const FMassEntityHandle Entity = ChunkContext.GetEntity(EntityIt);

			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MassProjectileTrace), false);
			QueryParams.bReturnPhysicalMaterial = true;

			const bool bEntityLagCompEnabled = bChunkSupportsLagComp
				&& (NetState != nullptr)
				&& (NetState->InitialRewindMs > KINDA_SMALL_NUMBER);
			TArray<uint32, TInlineAllocator<8>> LagCompIgnoredIds;

			if (const FProjectileContextSlot* ContextSlot = Subsystem->ResolveContext(Lifecycle.ContextHandle))
			{
				for (const uint32 IgnoredActorId : ContextSlot->IgnoredActorIds)
				{
					QueryParams.AddIgnoredActor(IgnoredActorId);
					if (bEntityLagCompEnabled)
					{
						LagCompIgnoredIds.AddUnique(IgnoredActorId);
					}
				}
			}

			if (PenetrationState)
			{
				for (const TWeakObjectPtr<AActor>& RecentWeak : PenetrationState->RecentHits)
				{
					if (const AActor* RecentActor = RecentWeak.Get())
					{
						const uint32 RecentActorId = RecentActor->GetUniqueID();
						QueryParams.AddIgnoredActor(RecentActorId);
						if (bEntityLagCompEnabled)
						{
							LagCompIgnoredIds.AddUnique(RecentActorId);
						}
					}
				}
			}

			if (bEntityLagCompEnabled)
			{
				for (const uint32 TrackedActorId : LagCompSnapshot->GetTrackedActorIds())
				{
					QueryParams.AddIgnoredActor(TrackedActorId);
				}
			}

			const FVector FrameStartLocation = Kinematics.Location;
			float CatchUpToConsume = 0.0f;
			if (NetState && NetState->CatchUpRemaining > KINDA_SMALL_NUMBER)
			{
				CatchUpToConsume = NetState->CatchUpRemaining;
				NetState->CatchUpRemaining = 0.0f;
			}
			const float EntityTotalDt = FrameDt + CatchUpToConsume;
			const int32 EntityNumSubsteps = (CatchUpToConsume > 0.0f)
				? FMath::Max(NumSubsteps, FMath::CeilToInt(EntityTotalDt / UE::MassProjectile::Private::MaxSubstepDtSeconds))
				: NumSubsteps;
			const float EntitySubstepDt = (CatchUpToConsume > 0.0f)
				? (EntityTotalDt / static_cast<float>(EntityNumSubsteps))
				: SubstepDt;

			int32 RemainingResolveIters = MaxResolveIters;
			bool bEntityTerminated = false;

			for (int32 Substep = 0; Substep < EntityNumSubsteps && !bEntityTerminated; ++Substep)
			{
				const float ElapsedBeforeSubstep = static_cast<float>(Substep) * EntitySubstepDt;
				const bool bIsCatchUpSubstep = (CatchUpToConsume > KINDA_SMALL_NUMBER)
					&& (ElapsedBeforeSubstep < CatchUpToConsume - KINDA_SMALL_NUMBER);
				const double SubstepAlpha = static_cast<double>(Substep + 1) / static_cast<double>(EntityNumSubsteps);
				const double SubstepServerTime = FrameServerTime - static_cast<double>(FrameDt) + static_cast<double>(FrameDt) * SubstepAlpha;

				double LagCompQueryTime = SubstepServerTime;
				if (bEntityLagCompEnabled)
				{
					const float ActiveRewindSec = UE::MassProjectile::LagCompMath::ComputeRewindSeconds(
						NetConfig->LagCompMode,
						NetState->InitialRewindMs * 0.001f,
						NetConfig->DecayDuration,
						Lifecycle.Age,
						bIsCatchUpSubstep);
					NetState->CurrentRewindMs = ActiveRewindSec * 1000.0f;
					LagCompQueryTime = SubstepServerTime - static_cast<double>(ActiveRewindSec);
				}

				const FVector PrevVelocity(Kinematics.Velocity);
				FVector Velocity = PrevVelocity;

				if (GuidanceState)
				{
					UE::MassProjectile::Private::ApplyGuidanceSubstep(
						*GuidanceConfig,
						*GuidanceState,
						*Subsystem,
						Kinematics.Location,
						Lifecycle.Age,
						EntitySubstepDt,
						SnapshotDt,
						Velocity);
					Kinematics.Velocity = FVector3f(Velocity);
				}

				if (bHasBallistics)
				{
					Velocity.Z += static_cast<double>(WorldGravityZ) * static_cast<double>(BallisticsConfig->GravityScale) * static_cast<double>(EntitySubstepDt);
					if (BallisticsConfig->DragCoefficient > 0.0f)
					{
						const double SpeedNow = Velocity.Size();
						if (SpeedNow > KINDA_SMALL_NUMBER)
						{
							const double DragFactor = FMath::Min(1.0, static_cast<double>(BallisticsConfig->DragCoefficient) * SpeedNow * static_cast<double>(EntitySubstepDt));
							Velocity -= Velocity * DragFactor;
						}
					}
					Kinematics.Velocity = FVector3f(Velocity);
				}

				FVector SegStart = Kinematics.Location;
				const FVector InitialSegDelta = (bHasBallistics || bHasGuidance)
					? (0.5 * (PrevVelocity + Velocity) * static_cast<double>(EntitySubstepDt))
					: (Velocity * static_cast<double>(EntitySubstepDt));
				double RemainingStepDist = InitialSegDelta.Size();
				FVector MoveDir = (RemainingStepDist > KINDA_SMALL_NUMBER)
					? (InitialSegDelta / RemainingStepDist)
					: Velocity.GetSafeNormal();

				Lifecycle.Age += EntitySubstepDt;

				bool bFirstIterOfSubstep = true;
				bool bHadHitThisSubstep = false;

				while (RemainingStepDist > KINDA_SMALL_NUMBER && !bEntityTerminated)
				{
					if (RemainingResolveIters <= 0)
					{
						break;
					}

					const FVector SegEnd = bFirstIterOfSubstep
						? (SegStart + InitialSegDelta)
						: (SegStart + MoveDir * RemainingStepDist);
					bFirstIterOfSubstep = false;

					FHitResult WorldHit;
					const bool bWorldHit = bUseSphereSweep
						? World->SweepSingleByChannel(WorldHit, SegStart, SegEnd, FQuat::Identity, CoreConfig.TraceChannel, SweepShape, QueryParams)
						: World->LineTraceSingleByChannel(WorldHit, SegStart, SegEnd, CoreConfig.TraceChannel, QueryParams);

					FProjectileLagCompHit LagCompHit;
					const bool bLagCompHit = bEntityLagCompEnabled
						&& LagCompSnapshot->TraceSegment(SegStart, SegEnd, CoreConfig.TraceRadius, LagCompQueryTime, LagCompIgnoredIds, LagCompHit);

					FHitResult Hit;
					bool bHit = false;
					bool bHitFromHitbox = false;
					if (bWorldHit && bLagCompHit)
					{
						if (LagCompHit.Hit.Time <= WorldHit.Time)
						{
							Hit = LagCompHit.Hit;
							bHit = true;
							bHitFromHitbox = true;
						}
						else
						{
							Hit = WorldHit;
							bHit = true;
						}
					}
					else if (bLagCompHit)
					{
						Hit = LagCompHit.Hit;
						bHit = true;
						bHitFromHitbox = true;
					}
					else if (bWorldHit)
					{
						Hit = WorldHit;
						bHit = true;
					}

					if (!bHit)
					{
						Kinematics.Location = SegEnd;
						Lifecycle.DistanceTraveled += static_cast<float>(RemainingStepDist);
						RemainingStepDist = 0.0;
						break;
					}

					bHadHitThisSubstep = true;
					--RemainingResolveIters;

					const FVector HitLocation(Hit.Location);
					const FVector HitNormal = FVector(Hit.Normal).GetSafeNormal();
					const FVector ImpactNormal = FVector(Hit.ImpactNormal).GetSafeNormal();
					const FVector SnapLocation = HitLocation + HitNormal * CoreConfig.SkinOffsetCm;
					const double DistToHit = FVector::Dist(SegStart, HitLocation);
					Lifecycle.DistanceTraveled += static_cast<float>(DistToHit);

					const float CurrentSpeed = static_cast<float>(Velocity.Size());
					const float CurrentSpeedRatio = (Lifecycle.InitialSpeed > KINDA_SMALL_NUMBER) ? (CurrentSpeed / Lifecycle.InitialSpeed) : 1.0f;
					const uint8 CurrentPenCount = PenetrationState ? PenetrationState->PenetrationCount : 0;
					const uint8 CurrentBounceCount = RicochetState ? static_cast<uint8>(RicochetConfig->MaxBounces - RicochetState->RemainingBounces) : 0;

					if (RicochetState
						&& (!bHitFromHitbox || RicochetConfig->bAllowRicochetOffHitboxes)
						&& UE::MassProjectile::Private::TryResolveRicochet(
						*RicochetConfig,
						*RicochetState,
						Hit,
						SnapLocation,
						ImpactNormal,
						Velocity,
						MoveDir,
						RemainingStepDist,
						DistToHit,
						SegStart,
						Kinematics,
						Lifecycle,
						Entity,
						CurrentPenCount,
						CurrentSpeedRatio,
						bAuthoritative,
						bPredicted,
						*WorkerBuffer,
						bHitFromHitbox))
					{
						if (bFXEnabled && bHasFX)
						{
							UE::MassProjectile::Private::AppendImpactFX(*WorkerBuffer, *FXRouting, *Subsystem, Hit, SnapLocation, bAuthoritative);
						}
						continue;
					}

					if (PenetrationState && UE::MassProjectile::Private::TryResolvePenetration(
						CoreConfig,
						*PenetrationConfig,
						*PenetrationState,
						Hit,
						bHitFromHitbox ? &LagCompHit : nullptr,
						MoveDir,
						QueryParams,
						LagCompIgnoredIds,
						Velocity,
						RemainingStepDist,
						DistToHit,
						SegStart,
						Kinematics,
						Lifecycle,
						Entity,
						CurrentBounceCount,
						CurrentSpeed,
						CurrentSpeedRatio,
						bAuthoritative,
						bPredicted,
						*WorkerBuffer,
						bHitFromHitbox))
					{
						if (bFXEnabled && bHasFX)
						{
							UE::MassProjectile::Private::AppendImpactFX(*WorkerBuffer, *FXRouting, *Subsystem, Hit, SnapLocation, bAuthoritative);
						}
						continue;
					}

					if (bHasSticky)
					{
						const EPhysicalSurface SurfaceType = UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get());
						const int32 SurfaceIdx = FMath::Clamp(static_cast<int32>(SurfaceType), 0, 62);
						const bool bSurfaceMatches = (StickyConfig->StickableSurfaceMask & (1ULL << SurfaceIdx)) != 0;
						const UPrimitiveComponent* HitComp = Hit.GetComponent();
						const bool bMobilityMatches = StickyConfig->bStickToMovingActors
							|| (HitComp != nullptr && HitComp->Mobility == EComponentMobility::Static);

						if (bSurfaceMatches && bMobilityMatches && (HitComp != nullptr || bHitFromHitbox))
						{
							Kinematics.Location = SnapLocation;
							Kinematics.Velocity = FVector3f::ZeroVector;

							FProjectileStickRequest& StickReq = WorkerBuffer->StickRequests.AddDefaulted_GetRef();
							StickReq.Entity = Entity;
							StickReq.ContextHandle = Lifecycle.ContextHandle;
							StickReq.Hit = Hit;
							StickReq.SnapLocation = SnapLocation;
							StickReq.ImpactVelocity = Velocity;
							StickReq.DistanceTraveled = Lifecycle.DistanceTraveled;
							StickReq.SpeedRatio = CurrentSpeedRatio;
							StickReq.PenetrationCount = CurrentPenCount;
							StickReq.BounceCount = CurrentBounceCount;
							StickReq.bAuthoritative = bAuthoritative;
							StickReq.bPredicted = bPredicted;
							StickReq.bFromHitbox = bHitFromHitbox;
							if (bHitFromHitbox)
							{
								StickReq.bHasRewoundBoneTransform = true;
								StickReq.RewoundBoneTransform = LagCompHit.RewoundBoneTransform;
							}

							bEntityTerminated = true;
							break;
						}
					}

					Kinematics.Location = SnapLocation;
					if (bFXEnabled && bHasFX)
					{
						UE::MassProjectile::Private::AppendImpactFX(*WorkerBuffer, *FXRouting, *Subsystem, Hit, SnapLocation, bAuthoritative);
					}
					UE::MassProjectile::Private::EmitTerminalHit(
						*WorkerBuffer,
						Entity,
						Lifecycle.ContextHandle,
						Hit,
						Velocity,
						Lifecycle.DistanceTraveled,
						CurrentSpeedRatio,
						CurrentPenCount,
						CurrentBounceCount,
						bAuthoritative,
						bPredicted,
						bHitFromHitbox);
					bEntityTerminated = true;
					break;
				}

				if (!bEntityTerminated && !bHadHitThisSubstep)
				{
					if (Lifecycle.Age >= CoreConfig.MaxLifetime || Lifecycle.DistanceTraveled >= CoreConfig.MaxRange)
					{
						const float CurrentSpeed = static_cast<float>(Velocity.Size());
						const float CurrentSpeedRatio = (Lifecycle.InitialSpeed > KINDA_SMALL_NUMBER) ? (CurrentSpeed / Lifecycle.InitialSpeed) : 1.0f;
						const uint8 CurrentPenCount = PenetrationState ? PenetrationState->PenetrationCount : 0;
						const uint8 CurrentBounceCount = RicochetState ? static_cast<uint8>(RicochetConfig->MaxBounces - RicochetState->RemainingBounces) : 0;

						UE::MassProjectile::Private::EmitExpiry(
							*WorkerBuffer,
							Entity,
							Lifecycle.ContextHandle,
							Kinematics.Location,
							Velocity,
							Lifecycle.DistanceTraveled,
							CurrentSpeedRatio,
							CurrentPenCount,
							CurrentBounceCount,
							bAuthoritative,
							bPredicted);
						bEntityTerminated = true;
						break;
					}
				}
			}

			Kinematics.PreviousLocation = FrameStartLocation;
			Lifecycle.bTerminalSegment = bEntityTerminated;

			if (NetState)
			{
				NetState->PreviousVisualOffset = NetState->VisualOffset;
				if (bEntityTerminated)
				{
					NetState->bPendingRemoteMuzzleBlend = false;
					NetState->VisualOffset = FVector3f::ZeroVector;
					NetState->VisualBlendRemaining = 0.0f;
				}
				else if (NetState->bPendingRemoteMuzzleBlend && CatchUpToConsume > KINDA_SMALL_NUMBER && NetState->VisualBlendDuration > KINDA_SMALL_NUMBER)
				{
					NetState->bPendingRemoteMuzzleBlend = false;
					NetState->VisualOffset = FVector3f(FrameStartLocation - Kinematics.Location);
					NetState->VisualBlendRemaining = NetState->VisualBlendDuration;
				}
				else if (NetState->VisualBlendRemaining > 0.0f)
				{
					const float OldRem = NetState->VisualBlendRemaining;
					const float NewRem = FMath::Max(0.0f, OldRem - FrameDt);
					NetState->VisualOffset = (NewRem > KINDA_SMALL_NUMBER)
						? (NetState->VisualOffset * (NewRem / OldRem))
						: FVector3f::ZeroVector;
					NetState->VisualBlendRemaining = NewRem;
				}
			}

			if (bGatherBodyTrailInSim && bHasFX)
			{
				Subsystem->GatherFlightFX(*FXRouting, Entity, Kinematics, Lifecycle, NetState,
					&WorkerBuffer->BodyFX, &WorkerBuffer->TrailFX);
			}
		}
	});

	Subsystem->RecordSimulationExecuteTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
