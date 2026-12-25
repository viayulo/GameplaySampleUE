#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ProjectileAttachmentSyncProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * PostPhysics game-thread Mass processor that updates stuck projectile world transforms
 * after skeletal/component animation and enforces stuck lifetime and detach policies.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileAttachmentSyncProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileAttachmentSyncProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
