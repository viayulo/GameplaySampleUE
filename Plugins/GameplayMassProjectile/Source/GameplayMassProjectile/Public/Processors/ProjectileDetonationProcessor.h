#pragma once

#include "MassProcessor.h"
#include "ProjectileDetonationProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Mass processor that executes radial sphere overlaps in ParallelFor,
 * deduplicates targets by actor, verifies line-of-sight, and emits detonation events on GT.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileDetonationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileDetonationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
};
