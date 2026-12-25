#pragma once

#include "Containers/Array.h"
#include "MassProcessor.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileEventDispatchProcessor.generated.h"

class UProjectileLauncherComponent;

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Game-thread Mass processor that swaps pending impact event buffers and dispatches
 * native batched, native single, and Blueprint delegates re-entrantly.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileEventDispatchProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileEventDispatchProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	TArray<FProjectilePendingImpactEntry> DispatchEntries;
	TArray<FProjectileImpactEvent> DispatchEvents;
	TArray<TWeakObjectPtr<UProjectileLauncherComponent>> DispatchLaunchers;
	TArray<FProjectilePendingDetonationEntry> DispatchDetonationEntries;
	TArray<FProjectileDetonationEvent> DispatchDetonationEvents;
	TArray<TWeakObjectPtr<UProjectileLauncherComponent>> DispatchDetonationLaunchers;
};
