#pragma once

#include "MassProcessor.h"
#include "ProjectileNetSendProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Step 7 PrePhysics GT processor flushing batched launch RPCs, prediction acks, timeouts,
 * multicast launches, terminal events, and throttled guidance channel updates in networked worlds.
 * Automatically skipped in Standalone builds via EProcessorExecutionFlags.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileNetSendProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileNetSendProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
};
