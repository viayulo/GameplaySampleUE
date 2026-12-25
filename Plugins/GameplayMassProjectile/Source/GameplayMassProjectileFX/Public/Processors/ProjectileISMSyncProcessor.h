#pragma once

#include "CoreTypes.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ProjectileISMSyncProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * PostPhysics processor (client/standalone only) that gathers ISM projectile transforms
 * (flying ISM bodies and all stuck projectiles) in parallel and applies batched updates on GT
 * using stable FPrimitiveInstanceId handles with previous transforms for motion vectors.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEFX_API UProjectileISMSyncProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileISMSyncProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
