#include "Processors/ProjectileDetonationProcessor.h"
#include "Async/ParallelFor.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityHandle.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "Math/Quat.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileContextPool.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileInterfaces.h"
#include "ProjectileLagCompHistory.h"
#include "ProjectileLog.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "Templates/UnrealTemplate.h"

UProjectileDetonationProcessor::UProjectileDetonationProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::Detonation;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::Outcomes);
}

void UProjectileDetonationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileDetonationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_Detonation);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Detonation);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!World || !Subsystem)
	{
		return;
	}

	TArray<FProjectileDetonationRequest>& PendingRequests = Subsystem->GetMutablePendingDetonationRequests();
	if (PendingRequests.IsEmpty())
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	TArray<FProjectileDetonationRequest> RequestsToProcess;
	Swap(RequestsToProcess, PendingRequests);

	// Deduplicate by entity and skip entities already destroyed.
	TSet<FMassEntityHandle> SeenEntities;
	TArray<FProjectileDetonationRequest> UniqueRequests;
	UniqueRequests.Reserve(RequestsToProcess.Num());

	for (const FProjectileDetonationRequest& Req : RequestsToProcess)
	{
		if (!Req.Entity.IsSet() || !EntityManager.IsEntityActive(Req.Entity))
		{
			continue;
		}
		bool bAlreadySeen = false;
		SeenEntities.Add(Req.Entity, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			UniqueRequests.Add(Req);
		}
	}

	if (UniqueRequests.IsEmpty())
	{
		return;
	}

	const FProjectileLagCompSnapshot& LagCompSnapshot = Subsystem->GetLagCompSnapshot();
	const double FrameServerTime = Subsystem->GetCachedFrameServerTime();
	const bool bHasLagComp = LagCompSnapshot.HasActors();

	TArray<float> RequestRewindSeconds;
	RequestRewindSeconds.SetNumZeroed(UniqueRequests.Num());
	if (bHasLagComp)
	{
		for (int32 ReqIndex = 0; ReqIndex < UniqueRequests.Num(); ++ReqIndex)
		{
			const FProjectileDetonationRequest& Req = UniqueRequests[ReqIndex];
			if (Req.bAuthoritative && Req.bLagCompensateDetonation)
			{
				if (const FProjectileNetFragment* NetFrag = EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Req.Entity))
				{
					RequestRewindSeconds[ReqIndex] = NetFrag->CurrentRewindMs * 0.001f;
				}
			}
		}
	}

	TArray<TArray<FProjectileDetonationTarget>> PerRequestTargets;
	PerRequestTargets.SetNum(UniqueRequests.Num());

	ParallelFor(UniqueRequests.Num(), [&](int32 ReqIndex)
	{
		const FProjectileDetonationRequest& Req = UniqueRequests[ReqIndex];
		TArray<FProjectileDetonationTarget>& OutTargets = PerRequestTargets[ReqIndex];
		const bool bUseLagComp = bHasLagComp && Req.bAuthoritative && Req.bLagCompensateDetonation;

		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(MassProjectileDetonationOverlap), false);
		OverlapParams.bReturnPhysicalMaterial = true;

		TArray<FOverlapResult> Overlaps;
		const FCollisionShape Sphere = FCollisionShape::MakeSphere(FMath::Max(1.0f, Req.Radius));
		World->OverlapMultiByChannel(Overlaps, Req.Origin, FQuat::Identity, Req.DetonationTraceChannel, Sphere, OverlapParams);

		struct FCandidateTarget
		{
			FHitResult Hit{};
			FVector ClosestPoint{FVector::ZeroVector};
			float ClosestDist{MAX_FLT};
		};

		TMap<AActor*, FCandidateTarget> DedupedByActor;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* TargetActor = Overlap.GetActor();
			UPrimitiveComponent* TargetComp = Overlap.GetComponent();
			if (!TargetActor || !TargetComp)
			{
				continue;
			}
			if (bUseLagComp && LagCompSnapshot.GetTrackedActorIds().Contains(TargetActor->GetUniqueID()))
			{
				continue;
			}

			FVector ClosestPoint = TargetComp->GetComponentLocation();
			float ClosestDist = TargetComp->GetClosestPointOnCollision(Req.Origin, ClosestPoint);
			if (ClosestDist < 0.0f)
			{
				ClosestPoint = TargetComp->GetComponentLocation();
				ClosestDist = static_cast<float>(FVector::Dist(Req.Origin, ClosestPoint));
			}

			FCandidateTarget* Existing = DedupedByActor.Find(TargetActor);
			if (!Existing || ClosestDist < Existing->ClosestDist)
			{
				FCandidateTarget& Candidate = Existing ? *Existing : DedupedByActor.Add(TargetActor);
				Candidate.ClosestPoint = ClosestPoint;
				Candidate.ClosestDist = ClosestDist;
				Candidate.Hit = FHitResult(TargetActor, TargetComp, ClosestPoint, (Req.Origin - ClosestPoint).GetSafeNormal());
				Candidate.Hit.Distance = ClosestDist;
				Candidate.Hit.TraceStart = Req.Origin;
				Candidate.Hit.TraceEnd = ClosestPoint;
			}
		}

		if (bUseLagComp)
		{
			TArray<uint32, TInlineAllocator<8>> IgnoredIds;
			if (const FProjectileContextSlot* ContextSlot = Subsystem->ResolveContext(Req.ContextHandle))
			{
				for (const uint32 IgnoredId : ContextSlot->IgnoredActorIds)
				{
					IgnoredIds.Add(IgnoredId);
				}
			}

			TArray<FProjectileLagCompOverlap> LagCompOverlaps;
			const double QueryTime = FrameServerTime - static_cast<double>(RequestRewindSeconds[ReqIndex]);
			LagCompSnapshot.OverlapSphere(Req.Origin, FMath::Max(1.0f, Req.Radius), QueryTime, IgnoredIds, LagCompOverlaps);

			for (const FProjectileLagCompOverlap& LCOverlap : LagCompOverlaps)
			{
				AActor* TargetActor = LCOverlap.Actor.Get();
				UPrimitiveComponent* TargetComp = LCOverlap.MeshComponent.Get();
				if (!TargetActor)
				{
					continue;
				}

				FCandidateTarget* Existing = DedupedByActor.Find(TargetActor);
				if (!Existing || LCOverlap.ClosestDist < Existing->ClosestDist)
				{
					FCandidateTarget& Candidate = Existing ? *Existing : DedupedByActor.Add(TargetActor);
					Candidate.ClosestPoint = LCOverlap.ClosestPoint;
					Candidate.ClosestDist = LCOverlap.ClosestDist;
					Candidate.Hit = FHitResult(
						TargetActor,
						TargetComp,
						LCOverlap.ClosestPoint,
						(Req.Origin - LCOverlap.ClosestPoint).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
					Candidate.Hit.BoneName = LCOverlap.BoneName;
					Candidate.Hit.Distance = LCOverlap.ClosestDist;
					Candidate.Hit.TraceStart = Req.Origin;
					Candidate.Hit.TraceEnd = LCOverlap.ClosestPoint;
				}
			}
		}

		if (DedupedByActor.IsEmpty())
		{
			return;
		}

		FCollisionQueryParams LosParams(SCENE_QUERY_STAT(MassProjectileDetonationLOS), false);
		LosParams.bReturnPhysicalMaterial = true;
		if (bUseLagComp)
		{
			for (const uint32 TrackedId : LagCompSnapshot.GetTrackedActorIds())
			{
				LosParams.AddIgnoredActor(TrackedId);
			}
		}

		OutTargets.Reserve(DedupedByActor.Num());
		for (TPair<AActor*, FCandidateTarget>& Pair : DedupedByActor)
		{
			AActor* TargetActor = Pair.Key;
			FCandidateTarget& Candidate = Pair.Value;

			if (Req.bRequireLineOfSight)
			{
				const FVector Delta = Candidate.ClosestPoint - Req.Origin;
				if (Delta.SizeSquared() > KINDA_SMALL_NUMBER)
				{
					FHitResult LosHit;
					const bool bBlocked = World->LineTraceSingleByChannel(
						LosHit,
						Req.Origin,
						Candidate.ClosestPoint,
						Req.DetonationTraceChannel,
						LosParams);

					if (bBlocked && LosHit.GetActor() != TargetActor)
					{
						continue;
					}
					if (bBlocked && LosHit.GetActor() == TargetActor)
					{
						Candidate.Hit = LosHit;
					}
				}
			}

			FProjectileDetonationTarget& Entry = OutTargets.AddDefaulted_GetRef();
			Entry.Hit = Candidate.Hit;
			Entry.ClosestPointDistance = Candidate.ClosestDist;
		}
	});

	TArray<FProjectilePendingDetonationEntry>& PendingDetonationEvents = Subsystem->GetMutablePendingDetonationEvents();
	TArray<FMassEntityHandle>& PendingDestroys = Subsystem->GetMutablePendingDestroyEntities();

	const bool bIsNetworkedServer = Subsystem->IsAuthoritativeWorld() && Subsystem->IsNetworkedWorld();
	const bool bIsClient = Subsystem->IsClientWorld();

	for (int32 ReqIndex = 0; ReqIndex < UniqueRequests.Num(); ++ReqIndex)
	{
		const FProjectileDetonationRequest& Req = UniqueRequests[ReqIndex];
		TArray<FProjectileDetonationTarget>& Targets = PerRequestTargets[ReqIndex];

		if (!Targets.IsEmpty())
		{
			if (const FProjectileContextSlot* ContextSlot = Subsystem->ResolveContext(Req.ContextHandle))
			{
				UObject* SourceObj = ContextSlot->SourceObject.Get();
				if (SourceObj && SourceObj->Implements<UProjectileTargetFilter>())
				{
					AActor* InstigatorActor = ContextSlot->Instigator.Get();
					Targets.RemoveAll([InstigatorActor, SourceObj](const FProjectileDetonationTarget& Target)
					{
						AActor* TargetActor = Target.Hit.GetActor();
						return TargetActor && !IProjectileTargetFilter::Execute_ShouldAffectTarget(SourceObj, InstigatorActor, TargetActor, SourceObj);
					});
				}
			}
		}

		const FProjectileNetFragment* NetFrag = EntityManager.IsEntityActive(Req.Entity)
			? EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Req.Entity)
			: nullptr;
		const uint32 NetId = NetFrag ? NetFrag->NetworkId : 0;
		const uint32 PredId = NetFrag ? NetFrag->PredictionId : 0;

		FProjectilePendingDetonationEntry& Entry = PendingDetonationEvents.AddDefaulted_GetRef();
		Entry.ContextHandle = Req.ContextHandle;
		Entry.Event.Handle.Entity = Req.Entity;
		Entry.Event.Handle.NetworkId = NetId;
		Entry.Event.Handle.PredictionId = PredId;
		Entry.Event.Origin = Req.Origin;
		Entry.Event.Radius = Req.Radius;
		Entry.Event.Targets = MoveTemp(Targets);
		Entry.Event.bAuthoritative = Req.bAuthoritative;
		Entry.Event.bPredicted = Req.bPredicted;

		if (bIsClient)
		{
			Subsystem->RecordLocalCue(NetId, PredId, EProjectileImpactType::TerminalHit, Req.Origin);
		}
		else if (bIsNetworkedServer && NetId != 0)
		{
			FProjectileNetTerminalEvent Term;
			Term.NetworkId = NetId;
			Term.EventType = EProjectileImpactType::TerminalHit;
			Term.Location = Req.Origin;
			Term.Normal = FVector::UpVector;
			Term.OwnerPredictionId = PredId;
			Term.OwnerPlayerIndex = NetFrag->OwnerPlayerIndex;
			Subsystem->QueueMulticastTerminalEvent(Term);
		}

		PendingDestroys.Add(Req.Entity);
	}

	INC_DWORD_STAT_BY(STAT_MassProjectile_Detonations, UniqueRequests.Num());
	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
