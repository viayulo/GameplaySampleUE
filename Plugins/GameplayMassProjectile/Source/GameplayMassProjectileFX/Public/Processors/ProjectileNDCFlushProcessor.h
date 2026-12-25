#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileNDCFlushProcessor.generated.h"

struct FMassEntityManager;
struct FMassExecutionContext;

/**
 * Game-thread processor running at the end of PrePhysics (clients/standalone only)
 * to batch-flush staged impact, body, and trail FX entries into Niagara Data Channels.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEFX_API UProjectileNDCFlushProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UProjectileNDCFlushProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;

	TMap<uint16, TArray<FProjectileImpactFXEntry>> GroupedImpacts;
	TMap<uint16, TArray<FProjectileBodyFXEntry>> GroupedBodies;
	TMap<uint16, TArray<FProjectileTrailFXEntry>> GroupedTrails;
};
