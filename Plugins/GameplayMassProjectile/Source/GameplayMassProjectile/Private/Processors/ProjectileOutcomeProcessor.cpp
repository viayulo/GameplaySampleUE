#include "Processors/ProjectileOutcomeProcessor.h"
#include "Chaos/ChaosEngineInterface.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileLog.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"

UProjectileOutcomeProcessor::UProjectileOutcomeProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::Outcomes;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::Simulation);
}

void UProjectileOutcomeProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileOutcomeProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_Outcome);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Outcome);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	TArray<FProjectilePendingImpactEntry>& PendingImpacts = Subsystem->GetMutablePendingImpactEvents();
	TArray<FProjectileDetonationRequest>& PendingDetonations = Subsystem->GetMutablePendingDetonationRequests();
	TArray<FMassEntityHandle>& PendingDestroys = Subsystem->GetMutablePendingDestroyEntities();

	int32 NumTerminalHits = 0;
	int32 NumExpiries = 0;
	int32 NumRicochets = 0;
	int32 NumPenetrations = 0;
	int32 NumSticks = 0;

	const bool bIsNetworkedServer = Subsystem->IsAuthoritativeWorld() && Subsystem->IsNetworkedWorld();
	const bool bIsClient = Subsystem->IsClientWorld();

	for (const TUniquePtr<FProjectileWorkerBuffer>& BufferPtr : Subsystem->GetWorkerBufferPool().GetAllBuffers())
	{
		const FProjectileWorkerBuffer& Buffer = *BufferPtr;

		for (const FProjectileMidFlightEventRecord& MidFlightRecord : Buffer.ImpactEvents)
		{
			FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
			Entry.Event = MidFlightRecord.Event;
			Entry.ContextHandle = MidFlightRecord.ContextHandle;

			if (EntityManager.IsEntityActive(MidFlightRecord.Event.Handle.Entity))
			{
				if (const FProjectileNetFragment* NetFrag = EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(MidFlightRecord.Event.Handle.Entity))
				{
					Entry.Event.Handle.NetworkId = NetFrag->NetworkId;
					Entry.Event.Handle.PredictionId = NetFrag->PredictionId;
				}
			}

			if (MidFlightRecord.Event.ImpactType == EProjectileImpactType::Ricocheted)
			{
				++NumRicochets;
			}
			else if (MidFlightRecord.Event.ImpactType == EProjectileImpactType::Penetrated)
			{
				++NumPenetrations;
			}
		}

		for (const FProjectileStickRequest& Req : Buffer.StickRequests)
		{
			UPrimitiveComponent* HitComp = Req.Hit.GetComponent();
			const AActor* HitOwner = HitComp ? HitComp->GetOwner() : nullptr;
			const bool bHostValid = IsValid(HitComp) && HitComp->IsRegistered()
				&& (!HitOwner || (IsValid(HitOwner) && !HitOwner->IsActorBeingDestroyed()));

			const bool bEntityActive = EntityManager.IsEntityActive(Req.Entity);
			FProjectileAttachmentFragment* Attach = bEntityActive
				? EntityManager.GetFragmentDataPtr<FProjectileAttachmentFragment>(Req.Entity)
				: nullptr;
			const FProjectileNetFragment* NetFrag = bEntityActive
				? EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Req.Entity)
				: nullptr;
			const uint32 NetId = NetFrag ? NetFrag->NetworkId : 0;
			const uint32 PredId = NetFrag ? NetFrag->PredictionId : 0;
			const uint8 OwnerIdx = NetFrag ? NetFrag->OwnerPlayerIndex : 0;

			if (bHostValid && Attach != nullptr)
			{
				const FName BoneName = Req.Hit.BoneName;
				const FTransform HostTransform = Req.bHasRewoundBoneTransform
					? Req.RewoundBoneTransform
					: ((BoneName != NAME_None)
						? HitComp->GetSocketTransform(BoneName, RTS_World)
						: HitComp->GetComponentTransform());

				Attach->AttachedComp = HitComp;
				Attach->BoneName = BoneName;
				Attach->RelativeLoc = FVector3f(HostTransform.InverseTransformPosition(Req.SnapLocation));

				const FQuat ProjectileWorldRot = (!Req.ImpactVelocity.IsNearlyZero())
					? Req.ImpactVelocity.ToOrientationQuat()
					: FQuat::Identity;
				Attach->RelativeRot = FQuat4f(HostTransform.GetRotation().Inverse() * ProjectileWorldRot);
				Attach->WorldRot = FQuat4f(ProjectileWorldRot);
				Attach->PrevWorldRot = Attach->WorldRot;
				Attach->StuckAge = 0.0f;
				Attach->LastHostVelocity = FVector3f::ZeroVector;
				Attach->LastWorldLocation = Req.SnapLocation;
				Attach->bHostInitialized = true;
				Attach->bPendingCleanup = false;

				Context.Defer().SwapTags<FProjectileFlyingTag, FProjectileStuckTag>(Req.Entity);

				FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
				Entry.ContextHandle = Req.ContextHandle;
				Entry.Event.ImpactType = EProjectileImpactType::Stuck;
				Entry.Event.Handle.Entity = Req.Entity;
				Entry.Event.Handle.NetworkId = NetId;
				Entry.Event.Handle.PredictionId = PredId;
				Entry.Event.Hit = Req.Hit;
				Entry.Event.ImpactVelocity = Req.ImpactVelocity;
				Entry.Event.DistanceTraveled = Req.DistanceTraveled;
				Entry.Event.SpeedRatio = Req.SpeedRatio;
				Entry.Event.PenetrationCount = Req.PenetrationCount;
				Entry.Event.BounceCount = Req.BounceCount;
				Entry.Event.bAuthoritative = Req.bAuthoritative;
				Entry.Event.bPredicted = Req.bPredicted;
				Entry.Event.bFromHitbox = Req.bFromHitbox;
				++NumSticks;

				if (bIsClient)
				{
					Subsystem->RecordLocalCue(NetId, PredId, EProjectileImpactType::Stuck, Req.SnapLocation);
				}
				else if (bIsNetworkedServer && NetId != 0)
				{
					FProjectileNetTerminalEvent Term;
					Term.NetworkId = NetId;
					Term.EventType = EProjectileImpactType::Stuck;
					Term.Location = Req.SnapLocation;
					Term.Normal = FVector(Req.Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
					Term.SurfaceType = static_cast<uint8>(UPhysicalMaterial::DetermineSurfaceType(Req.Hit.PhysMaterial.Get()));
					Term.OwnerPredictionId = PredId;
					Term.OwnerPlayerIndex = OwnerIdx;
					Term.AttachedActor = HitComp->GetOwner();
					if (Term.AttachedActor.IsValid() && HitComp != Term.AttachedActor->GetRootComponent())
					{
						Term.AttachedComponentName = HitComp->GetFName();
					}
					Term.BoneName = BoneName;
					Term.RelativeLoc = FVector(Attach->RelativeLoc);
					Subsystem->QueueMulticastTerminalEvent(Term);
				}
			}
			else
			{
				FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
				Entry.ContextHandle = Req.ContextHandle;
				Entry.Event.ImpactType = EProjectileImpactType::TerminalHit;
				Entry.Event.Handle.Entity = Req.Entity;
				Entry.Event.Handle.NetworkId = NetId;
				Entry.Event.Handle.PredictionId = PredId;
				Entry.Event.Hit = Req.Hit;
				Entry.Event.ImpactVelocity = Req.ImpactVelocity;
				Entry.Event.DistanceTraveled = Req.DistanceTraveled;
				Entry.Event.SpeedRatio = Req.SpeedRatio;
				Entry.Event.PenetrationCount = Req.PenetrationCount;
				Entry.Event.BounceCount = Req.BounceCount;
				Entry.Event.bAuthoritative = Req.bAuthoritative;
				Entry.Event.bPredicted = Req.bPredicted;
				Entry.Event.bFromHitbox = Req.bFromHitbox;

				if (bIsClient)
				{
					Subsystem->RecordLocalCue(NetId, PredId, EProjectileImpactType::TerminalHit, Req.SnapLocation);
				}
				else if (bIsNetworkedServer && NetId != 0)
				{
					FProjectileNetTerminalEvent Term;
					Term.NetworkId = NetId;
					Term.EventType = EProjectileImpactType::TerminalHit;
					Term.Location = Req.SnapLocation;
					Term.Normal = FVector(Req.Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
					Term.SurfaceType = static_cast<uint8>(UPhysicalMaterial::DetermineSurfaceType(Req.Hit.PhysMaterial.Get()));
					Term.OwnerPredictionId = PredId;
					Term.OwnerPlayerIndex = OwnerIdx;
					Subsystem->QueueMulticastTerminalEvent(Term);
				}

				PendingDestroys.Add(Req.Entity);
				++NumTerminalHits;
			}
		}

		for (const FProjectileTerminalHitRecord& Record : Buffer.TerminalHits)
		{
			const bool bEntityActive = EntityManager.IsEntityActive(Record.Entity);
			const FProjectileNetFragment* NetFrag = bEntityActive
				? EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Record.Entity)
				: nullptr;
			const uint32 NetId = NetFrag ? NetFrag->NetworkId : 0;
			const uint32 PredId = NetFrag ? NetFrag->PredictionId : 0;
			const uint8 OwnerIdx = NetFrag ? NetFrag->OwnerPlayerIndex : 0;

			FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
			Entry.ContextHandle = Record.ContextHandle;
			Entry.Event.ImpactType = EProjectileImpactType::TerminalHit;
			Entry.Event.Handle.Entity = Record.Entity;
			Entry.Event.Handle.NetworkId = NetId;
			Entry.Event.Handle.PredictionId = PredId;
			Entry.Event.Hit = Record.Hit;
			Entry.Event.ImpactVelocity = Record.ImpactVelocity;
			Entry.Event.DistanceTraveled = Record.DistanceTraveled;
			Entry.Event.SpeedRatio = Record.SpeedRatio;
			Entry.Event.PenetrationCount = Record.PenetrationCount;
			Entry.Event.BounceCount = Record.BounceCount;
			Entry.Event.bAuthoritative = Record.bAuthoritative;
			Entry.Event.bPredicted = Record.bPredicted;
			Entry.Event.bFromHitbox = Record.bFromHitbox;

			const FProjectileDetonationConfigSharedFragment* DetConfig = bEntityActive
				? EntityManager.GetConstSharedFragmentDataPtr<FProjectileDetonationConfigSharedFragment>(Record.Entity)
				: nullptr;
			const FProjectileKinematicsFragment* Kinematics = bEntityActive
				? EntityManager.GetFragmentDataPtr<FProjectileKinematicsFragment>(Record.Entity)
				: nullptr;
			const FVector SnapLoc = Kinematics ? Kinematics->Location : FVector(Record.Hit.Location);

			if (bIsClient)
			{
				Subsystem->RecordLocalCue(NetId, PredId, EProjectileImpactType::TerminalHit, SnapLoc);
			}
			else if (bIsNetworkedServer && NetId != 0)
			{
				FProjectileNetTerminalEvent Term;
				Term.NetworkId = NetId;
				Term.EventType = EProjectileImpactType::TerminalHit;
				Term.Location = SnapLoc;
				Term.Normal = FVector(Record.Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
				Term.SurfaceType = static_cast<uint8>(UPhysicalMaterial::DetermineSurfaceType(Record.Hit.PhysMaterial.Get()));
				Term.OwnerPredictionId = PredId;
				Term.OwnerPlayerIndex = OwnerIdx;
				Subsystem->QueueMulticastTerminalEvent(Term);
			}

			if (DetConfig && DetConfig->bDetonateOnTerminalImpact && Kinematics)
			{
				FProjectileDetonationRequest& DetReq = PendingDetonations.AddDefaulted_GetRef();
				DetReq.Entity = Record.Entity;
				DetReq.ContextHandle = Record.ContextHandle;
				DetReq.Origin = Kinematics->Location;
				DetReq.Radius = DetConfig->ExplosionRadius;
				DetReq.DetonationTraceChannel = DetConfig->DetonationTraceChannel;
				DetReq.bRequireLineOfSight = DetConfig->bRequireLineOfSight;
				DetReq.bAuthoritative = Record.bAuthoritative;
				DetReq.bPredicted = Record.bPredicted;
				DetReq.bLagCompensateDetonation = DetConfig->bLagCompensateDetonation;
			}
			else
			{
				PendingDestroys.Add(Record.Entity);
			}
			++NumTerminalHits;
		}

		for (const FProjectileExpiryRecord& Record : Buffer.Expiries)
		{
			const bool bEntityActive = EntityManager.IsEntityActive(Record.Entity);
			const FProjectileNetFragment* NetFrag = bEntityActive
				? EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Record.Entity)
				: nullptr;
			const uint32 NetId = NetFrag ? NetFrag->NetworkId : 0;
			const uint32 PredId = NetFrag ? NetFrag->PredictionId : 0;
			const uint8 OwnerIdx = NetFrag ? NetFrag->OwnerPlayerIndex : 0;

			FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
			Entry.ContextHandle = Record.ContextHandle;
			Entry.Event.ImpactType = EProjectileImpactType::Expired;
			Entry.Event.Handle.Entity = Record.Entity;
			Entry.Event.Handle.NetworkId = NetId;
			Entry.Event.Handle.PredictionId = PredId;
			Entry.Event.Hit.Location = Record.Location;
			Entry.Event.Hit.ImpactPoint = Record.Location;
			Entry.Event.ImpactVelocity = Record.Velocity;
			Entry.Event.DistanceTraveled = Record.DistanceTraveled;
			Entry.Event.SpeedRatio = Record.SpeedRatio;
			Entry.Event.PenetrationCount = Record.PenetrationCount;
			Entry.Event.BounceCount = Record.BounceCount;
			Entry.Event.bAuthoritative = Record.bAuthoritative;
			Entry.Event.bPredicted = Record.bPredicted;

			if (bIsNetworkedServer && NetId != 0)
			{
				FProjectileNetTerminalEvent Term;
				Term.NetworkId = NetId;
				Term.EventType = EProjectileImpactType::Expired;
				Term.Location = Record.Location;
				Term.Normal = FVector::UpVector;
				Term.SurfaceType = 0;
				Term.OwnerPredictionId = PredId;
				Term.OwnerPlayerIndex = OwnerIdx;
				Subsystem->QueueMulticastTerminalEvent(Term);
			}

			const FProjectileDetonationConfigSharedFragment* DetConfig = bEntityActive
				? EntityManager.GetConstSharedFragmentDataPtr<FProjectileDetonationConfigSharedFragment>(Record.Entity)
				: nullptr;

			if (DetConfig && DetConfig->bDetonateOnExpiry)
			{
				FProjectileDetonationRequest& DetReq = PendingDetonations.AddDefaulted_GetRef();
				DetReq.Entity = Record.Entity;
				DetReq.ContextHandle = Record.ContextHandle;
				DetReq.Origin = Record.Location;
				DetReq.Radius = DetConfig->ExplosionRadius;
				DetReq.DetonationTraceChannel = DetConfig->DetonationTraceChannel;
				DetReq.bRequireLineOfSight = DetConfig->bRequireLineOfSight;
				DetReq.bAuthoritative = Record.bAuthoritative;
				DetReq.bPredicted = Record.bPredicted;
				DetReq.bLagCompensateDetonation = DetConfig->bLagCompensateDetonation;
			}
			else
			{
				PendingDestroys.Add(Record.Entity);
			}
			++NumExpiries;
		}
	}

	INC_DWORD_STAT_BY(STAT_MassProjectile_TerminalHits, NumTerminalHits);
	INC_DWORD_STAT_BY(STAT_MassProjectile_Expiries, NumExpiries);
	INC_DWORD_STAT_BY(STAT_MassProjectile_Ricochets, NumRicochets);
	INC_DWORD_STAT_BY(STAT_MassProjectile_Penetrations, NumPenetrations);
	INC_DWORD_STAT_BY(STAT_MassProjectile_Sticks, NumSticks);

	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
