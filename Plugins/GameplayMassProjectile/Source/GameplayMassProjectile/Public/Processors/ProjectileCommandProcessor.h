#pragma once

#include "MassProcessor.h"
#include "ProjectileCommandProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Game-thread Mass processor that drains the MPSC command queue and applies
 * detonation, destroy, guidance retarget, and custom registered commands.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileCommandProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileCommandProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
};
