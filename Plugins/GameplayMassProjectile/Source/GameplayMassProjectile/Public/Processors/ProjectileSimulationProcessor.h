#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ProjectileSimulationProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Parallel Mass processor that advances flying projectiles in substeps, performs
 * thread-safe line/sphere collision traces, applies hit snapping, and records
 * terminal hits and expiries into lock-free per-worker buffers.
 *
 * Threading: Runs on worker threads (bRequiresGameThreadExecution = false).
 * Read-only with respect to UWorld and UProjectileContextPool.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileSimulationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileSimulationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
