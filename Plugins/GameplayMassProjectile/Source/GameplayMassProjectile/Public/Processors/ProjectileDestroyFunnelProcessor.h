#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Mass/EntityHandle.h"
#include "MassProcessor.h"
#include "ProjectileDestroyFunnelProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Single game-thread destruction funnel for projectiles.
 * Releases context pool slots, queues Mass DestroyEntity commands, and resets worker buffers.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileDestroyFunnelProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileDestroyFunnelProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	TSet<FMassEntityHandle> SeenEntities;
	TArray<FMassEntityHandle> EntitiesToDestroy;
};
