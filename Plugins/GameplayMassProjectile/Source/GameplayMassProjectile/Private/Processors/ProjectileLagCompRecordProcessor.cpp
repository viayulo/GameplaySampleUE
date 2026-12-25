#include "Processors/ProjectileLagCompRecordProcessor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"

UProjectileLagCompRecordProcessor::UProjectileLagCompRecordProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Server);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::LagCompRecord;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::ISMSync);
}

void UProjectileLagCompRecordProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileLagCompRecordProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_LagCompRecord);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_LagCompRecord);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();
	Subsystem->RecordLagCompFrame();
	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
