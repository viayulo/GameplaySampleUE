#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "GameFramework/Actor.h"
#include "ProjectileNetTypes.h"
#include "ProjectileNetManager.generated.h"

/**
 * Always-relevant server-spawned actor broadcasting projectile launches, terminal reconciliation events,
 * and throttled guidance channel updates to connected clients.
 */
UCLASS(NotPlaceable)
class GAMEPLAYMASSPROJECTILE_API AProjectileNetManager : public AActor
{
	GENERATED_BODY()

public:
	AProjectileNetManager();

	//~AActor interface
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~End of AActor interface

	/** Broadcasts batched authoritative launches to clients (uses transport override when active). */
	void SendMulticastLaunches(TConstArrayView<FProjectileNetLaunch> Launches);

	/** Broadcasts batched terminal hit/expiry/stick events to clients for reconciliation. */
	void SendMulticastTerminalEvents(TConstArrayView<FProjectileNetTerminalEvent> Events);

	/** Broadcasts throttled guidance channel updates to clients. */
	void SendMulticastGuidanceChannels(TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Launches(const TArray<FProjectileNetLaunch>& Launches);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_TerminalEvents(const TArray<FProjectileNetTerminalEvent>& Events);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_GuidanceChannels(const TArray<FProjectileNetGuidanceChannelUpdate>& Updates);

	/** Processes replicated launches on non-authoritative clients (skipped on server and listen server). */
	void HandleMulticastLaunches(TConstArrayView<FProjectileNetLaunch> Launches);

	/** Queues authoritative terminal corrections into Step 1 on non-authoritative clients. */
	void HandleMulticastTerminalEvents(TConstArrayView<FProjectileNetTerminalEvent> Events);

	/** Applies replicated guidance channel updates on non-authoritative clients. */
	void HandleMulticastGuidanceChannels(TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates);
};
