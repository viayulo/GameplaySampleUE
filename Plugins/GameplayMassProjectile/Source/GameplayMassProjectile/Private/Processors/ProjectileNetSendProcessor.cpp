#include "Processors/ProjectileNetSendProcessor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"

UProjectileNetSendProcessor::UProjectileNetSendProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Client);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::NetSend;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::EventDispatch);
	ExecutionOrder.ExecuteBefore.Add(UE::MassProjectile::ProcessorGroups::DestroyFunnel);
}

void UProjectileNetSendProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileNetSendProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_NetSend);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_NetSend);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();
	Subsystem->FlushNetworkSend(EntityManager, Context.GetDeltaTimeSeconds());
	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
