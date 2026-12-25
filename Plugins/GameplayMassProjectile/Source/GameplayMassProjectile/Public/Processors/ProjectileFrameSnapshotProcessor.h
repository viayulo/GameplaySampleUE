#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ProjectileFrameSnapshotProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Game-thread Mass processor that snapshots guidance target component sockets and
 * publishes double-buffered shared guidance channels before parallel simulation runs.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileFrameSnapshotProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileFrameSnapshotProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery GuidanceTargetQuery;
	FMassEntityQuery DebugDrawQuery;
};
