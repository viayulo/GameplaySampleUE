#pragma once

#include "MassProcessor.h"
#include "ProjectileLagCompRecordProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Step 12 PostPhysics server-only processor recording bone-bound hitbox transforms into
 * UProjectileLagCompensatedComponent history ring buffers for subsequent lag-compensated evaluation.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileLagCompRecordProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileLagCompRecordProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
};
