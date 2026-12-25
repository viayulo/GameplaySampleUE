#pragma once

#include "MassProcessor.h"
#include "ProjectileOutcomeProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Game-thread Mass processor that merges per-worker terminal hit and expiry records
 * into pending impact events and destroy funnel requests.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileOutcomeProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileOutcomeProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
};
