#include "Processors/ProjectileDestroyFunnelProcessor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileContextPool.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"

UProjectileDestroyFunnelProcessor::UProjectileDestroyFunnelProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::DestroyFunnel;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::EventDispatch);
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::NetSend);
}

void UProjectileDestroyFunnelProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileDestroyFunnelProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_DestroyFunnel);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_DestroyFunnel);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	TArray<FMassEntityHandle>& PendingDestroys = Subsystem->GetMutablePendingDestroyEntities();
	if (!PendingDestroys.IsEmpty())
	{
		SeenEntities.Reset();
		EntitiesToDestroy.Reset(PendingDestroys.Num());

		for (const FMassEntityHandle Entity : PendingDestroys)
		{
			if (!Entity.IsSet())
			{
				continue;
			}

			bool bAlreadySeen = false;
			SeenEntities.Add(Entity, &bAlreadySeen);
			if (bAlreadySeen)
			{
				continue;
			}

			if (EntityManager.IsEntityActive(Entity))
			{
				const FProjectileLifecycleFragment& Lifecycle = EntityManager.GetFragmentDataChecked<FProjectileLifecycleFragment>(Entity);
				if (const FProjectileContextSlot* Slot = Subsystem->ResolveContext(Lifecycle.ContextHandle))
				{
					if (Slot->GroupTag.IsValid())
					{
						Subsystem->RemoveEntityFromGroupIndex(Slot->InstigatorKey, Slot->GroupTag, Entity);
					}
				}
				if (const FProjectileNetFragment* NetFrag = EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(Entity))
				{
					Subsystem->UnregisterNetEntity(Entity, NetFrag->NetworkId, NetFrag->PredictionId);
				}
				Subsystem->ReleaseContext(Lifecycle.ContextHandle);
				EntitiesToDestroy.Add(Entity);
			}
		}

		if (!EntitiesToDestroy.IsEmpty())
		{
			Subsystem->OnEntitiesDestroyedInFunnel.Broadcast(EntitiesToDestroy);
			Context.Defer().DestroyEntities(EntitiesToDestroy);
		}

		PendingDestroys.Reset();
		SeenEntities.Reset();
		EntitiesToDestroy.Reset();
	}

	// Preserve staged FX buffers until Step 9 UProjectileNDCFlushProcessor drains them.
	Subsystem->GetWorkerBufferPool().ResetOutcomeBuffersAndTrackPeaks();
	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
