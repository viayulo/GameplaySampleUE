#include "Processors/ProjectileAttachmentSyncProcessor.h"
#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityHandle.h"
#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "MassRequirements.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"

UProjectileAttachmentSyncProcessor::UProjectileAttachmentSyncProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::AttachmentSync;
}

void UProjectileAttachmentSyncProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FProjectileKinematicsFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FProjectileLifecycleFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FProjectileAttachmentFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FProjectileStuckTag>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FProjectileStickyConfigSharedFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FProjectileDetonationConfigSharedFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FProjectileAuthoritativeTag>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FProjectilePredictedTag>(EMassFragmentPresence::Optional);
}

void UProjectileAttachmentSyncProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_AttachmentSync);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_AttachmentSync);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const float FrameDt = FMath::Min(Context.GetDeltaTimeSeconds(), 0.1f);
	const double StartTimeSeconds = FPlatformTime::Seconds();

	TArray<FProjectileDetonationRequest>& PendingDetonations = Subsystem->GetMutablePendingDetonationRequests();
	TArray<FMassEntityHandle>& PendingDestroys = Subsystem->GetMutablePendingDestroyEntities();
	TArray<FProjectilePendingImpactEntry>& PendingImpacts = Subsystem->GetMutablePendingImpactEvents();

	EntityQuery.ForEachEntityChunk(Context, [FrameDt, &PendingDetonations, &PendingDestroys, &PendingImpacts](FMassExecutionContext& ChunkContext)
	{
		const FProjectileStickyConfigSharedFragment& StickyConfig =
			ChunkContext.GetConstSharedFragment<FProjectileStickyConfigSharedFragment>();
		const FProjectileDetonationConfigSharedFragment* DetonationConfig =
			ChunkContext.GetConstSharedFragmentPtr<FProjectileDetonationConfigSharedFragment>();

		const TArrayView<FProjectileKinematicsFragment> KinematicsList =
			ChunkContext.GetMutableFragmentView<FProjectileKinematicsFragment>();
		const TArrayView<FProjectileLifecycleFragment> LifecycleList{
			ChunkContext.GetMutableFragmentView<FProjectileLifecycleFragment>()};
		const TArrayView<FProjectileAttachmentFragment> AttachmentList =
			ChunkContext.GetMutableFragmentView<FProjectileAttachmentFragment>();

		const bool bAuthoritative = ChunkContext.DoesArchetypeHaveTag<FProjectileAuthoritativeTag>();
		const bool bPredicted = ChunkContext.DoesArchetypeHaveTag<FProjectilePredictedTag>();

		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FProjectileAttachmentFragment& Attach = AttachmentList[EntityIt];
			if (Attach.bPendingCleanup)
			{
				continue;
			}

			FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
			const FProjectileLifecycleFragment& Lifecycle = LifecycleList[EntityIt];
			const FMassEntityHandle Entity = ChunkContext.GetEntity(EntityIt);

			USceneComponent* HostComp = Attach.AttachedComp.Get();
			const AActor* HostOwner = HostComp ? HostComp->GetOwner() : nullptr;
			const bool bHostValid = IsValid(HostComp) && HostComp->IsRegistered()
				&& (!HostOwner || (IsValid(HostOwner) && !HostOwner->IsActorBeingDestroyed()));

			if (bHostValid)
			{
				// A reconciled stick has finished its flight-to-attachment transition.
				LifecycleList[EntityIt].bSkipFlight = false;
				const FTransform HostTransform = (Attach.BoneName != NAME_None)
					? HostComp->GetSocketTransform(Attach.BoneName, RTS_World)
					: HostComp->GetComponentTransform();
				const FVector NewWorldLoc = HostTransform.TransformPosition(FVector(Attach.RelativeLoc));
				const FQuat NewWorldRot = HostTransform.GetRotation() * FQuat(Attach.RelativeRot);

				if (Attach.bHostInitialized && FrameDt > KINDA_SMALL_NUMBER)
				{
					Attach.LastHostVelocity = FVector3f((NewWorldLoc - Attach.LastWorldLocation) / static_cast<double>(FrameDt));
				}
				Attach.PrevWorldRot = Attach.bHostInitialized ? Attach.WorldRot : FQuat4f(NewWorldRot);
				Attach.WorldRot = FQuat4f(NewWorldRot);
				Attach.LastWorldLocation = NewWorldLoc;
				Attach.bHostInitialized = true;

				Kinematics.PreviousLocation = Kinematics.Location;
				Kinematics.Location = NewWorldLoc;
				Attach.StuckAge += FrameDt;

				if (StickyConfig.MaxStuckLifetime > 0.0f && Attach.StuckAge >= StickyConfig.MaxStuckLifetime)
				{
					Attach.bPendingCleanup = true;
					if (DetonationConfig && DetonationConfig->bDetonateOnExpiry)
					{
						FProjectileDetonationRequest& Req = PendingDetonations.AddDefaulted_GetRef();
						Req.Entity = Entity;
						Req.ContextHandle = Lifecycle.ContextHandle;
						Req.Origin = Kinematics.Location;
						Req.Radius = DetonationConfig->ExplosionRadius;
						Req.DetonationTraceChannel = DetonationConfig->DetonationTraceChannel;
						Req.bRequireLineOfSight = DetonationConfig->bRequireLineOfSight;
						Req.bAuthoritative = bAuthoritative;
						Req.bPredicted = bPredicted;
						Req.bLagCompensateDetonation = DetonationConfig->bLagCompensateDetonation;
					}
					else
					{
						PendingDestroys.Add(Entity);
					}
				}
				continue;
			}

			// Host became invalid: apply detach policy.
			switch (StickyConfig.DetachPolicy)
			{
			case EProjectileDetachPolicy::Detonate:
				Attach.bPendingCleanup = true;
				if (DetonationConfig)
				{
					FProjectileDetonationRequest& Req = PendingDetonations.AddDefaulted_GetRef();
					Req.Entity = Entity;
					Req.ContextHandle = Lifecycle.ContextHandle;
					Req.Origin = Kinematics.Location;
					Req.Radius = DetonationConfig->ExplosionRadius;
					Req.DetonationTraceChannel = DetonationConfig->DetonationTraceChannel;
					Req.bRequireLineOfSight = DetonationConfig->bRequireLineOfSight;
					Req.bAuthoritative = bAuthoritative;
					Req.bPredicted = bPredicted;
					Req.bLagCompensateDetonation = DetonationConfig->bLagCompensateDetonation;
				}
				else
				{
					PendingDestroys.Add(Entity);
				}
				break;

			case EProjectileDetachPolicy::DestroySilently:
				Attach.bPendingCleanup = true;
				PendingDestroys.Add(Entity);
				break;

			case EProjectileDetachPolicy::FallWithInheritedVelocity:
				{
					LifecycleList[EntityIt].bSkipFlight = false;
				LifecycleList[EntityIt].bTerminalSegment = false;
				Attach.AttachedComp.Reset();
					Attach.BoneName = NAME_None;
					Attach.bHostInitialized = false;
					Attach.StuckAge = 0.0f;
					Kinematics.Velocity = Attach.LastHostVelocity;

					ChunkContext.Defer().SwapTags<FProjectileStuckTag, FProjectileFlyingTag>(Entity);

					FProjectilePendingImpactEntry& Entry = PendingImpacts.AddDefaulted_GetRef();
					Entry.ContextHandle = Lifecycle.ContextHandle;
					Entry.Event.ImpactType = EProjectileImpactType::Detached;
					Entry.Event.Handle.Entity = Entity;
					Entry.Event.Hit.Location = Kinematics.Location;
					Entry.Event.Hit.ImpactPoint = Kinematics.Location;
					Entry.Event.ImpactVelocity = FVector(Kinematics.Velocity);
					Entry.Event.DistanceTraveled = Lifecycle.DistanceTraveled;
					Entry.Event.SpeedRatio = (Lifecycle.InitialSpeed > KINDA_SMALL_NUMBER)
						? (Kinematics.Velocity.Size() / Lifecycle.InitialSpeed)
						: 0.0f;
					Entry.Event.bAuthoritative = bAuthoritative;
					Entry.Event.bPredicted = bPredicted;
				}
				break;
			}
		}
	});

	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
