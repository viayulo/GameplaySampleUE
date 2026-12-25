#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileNetComponent.generated.h"

class FLifetimeProperty;

/**
 * Per-player ActorComponent (typically attached to APlayerController) handling batched projectile launch RPCs,
 * server validation and rate limiting, prediction ack/reject delivery, and early command buffering.
 */
UCLASS(ClassGroup=(Projectile), meta=(BlueprintSpawnableComponent))
class GAMEPLAYMASSPROJECTILE_API UProjectileNetComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UProjectileNetComponent();

	//~UActorComponent interface
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~End of UActorComponent interface

	/** Queues a predicted launch payload on the owning client for end-of-frame batched transmission in Step 7. */
	void QueuePredictedLaunch(const FProjectileNetLaunch& Launch);

	/** Sends (or transports) a client projectile command reliably to the server. */
	void SendClientCommand(const FProjectileNetCommand& Command);

	/** Flushes queued client launches to the server (called from UProjectileWorldSubsystem::FlushNetworkSend). */
	void FlushPendingClientLaunches();

	/** Flushes queued server acks back to the owning client (called from UProjectileWorldSubsystem::FlushNetworkSend). */
	void FlushPendingServerAcks();

	/** Assigns this player's unique network owner index on the server. */
	void SetOwnerPlayerIndex(uint8 InOwnerPlayerIndex) { OwnerPlayerIndex = InOwnerPlayerIndex; }

	/** Returns this player's unique network owner index. */
	[[nodiscard]] uint8 GetOwnerPlayerIndex() const { return OwnerPlayerIndex; }

	/** Resets rate-limit buckets, prediction maps, and queued RPC batches (useful for test cleanup). */
	void ResetNetState();

	/** Server-only lookup scoped to this component, including launches awaiting spawn commit. */
	FProjectileHandle GetOwnedProjectile(uint32 PredictionId) const;

	/** Server RPC: batched predicted launches submitted on the fire frame. */
	UFUNCTION(Server, Reliable)
	void Server_LaunchProjectiles(const TArray<FProjectileNetLaunch>& Launches);

	/** Server RPC: reliable mid-flight command (detonate, group detonate, guidance update, destroy). */
	UFUNCTION(Server, Reliable)
	void Server_ProjectileCommand(const FProjectileNetCommand& Command);

	/** Client RPC: batched confirmation/rejection acks returned to the owning client. */
	UFUNCTION(Client, Reliable)
	void Client_ConfirmLaunches(const TArray<FProjectilePredictionAck>& Acks);

	/** Validates and executes incoming batched launches on the authoritative server. */
	void HandleServerLaunchProjectiles(TConstArrayView<FProjectileNetLaunch> Launches);

	/** Resolves or buffers an incoming client projectile command on the authoritative server. */
	void HandleServerProjectileCommand(const FProjectileNetCommand& Command);

	/** Applies confirmation/rejection acks on the owning client. */
	void HandleClientConfirmLaunches(TConstArrayView<FProjectilePredictionAck> Acks);

	void ResolveDeferredLaunchesForShot(AActor* Shooter, const FProjectileLaunchToken& Token);

private:
	friend class UProjectileWorldSubsystem;
	void ForgetPrediction(uint32 PredictionId, uint32 NetworkId);
	struct FDeferredShot
	{
		FProjectileNetLaunch Launch;
		TWeakObjectPtr<AActor> Shooter;
		double Received{};
	};
	TArray<FDeferredShot> PendingDeferredLaunches;
	TMap<uint32, uint8> AcceptedPredictionBlocks;
	double FloodWindow{};
	int32 ReceivedShots{};
	int32 RejectedShots{};
	bool bResolvingDeferred{};
	void PruneDeferred(double Now);
	void RejectPrediction(uint32 Id);
	[[nodiscard]] bool OverlapsAccepted(uint32 First, uint8 Count) const;
	struct FFireRateBucket
	{
		float Tokens{0.0f};
		double LastRefillServerTime{0.0};
		bool bInitialized{false};
	};

	struct FBufferedEarlyCommand
	{
		FProjectileNetCommand Command{};
		double ArrivalTimeSeconds{0.0};
	};

	void ExecuteValidatedServerCommand(uint32 ResolvedNetworkId, const FProjectileNetCommand& Command);
	void PruneExpiredEarlyCommands(double CurrentTimeSeconds);

	UPROPERTY(Replicated)
	uint8 OwnerPlayerIndex{0};

	TArray<FProjectileNetLaunch> PendingClientLaunches;
	TArray<FProjectilePredictionAck> PendingServerAcks;

	TMap<uint16, FFireRateBucket> FireRateBuckets;
	TMap<uint32, uint32> PlayerPredictionToNetworkId;
	TMap<uint32, TArray<FBufferedEarlyCommand>> EarlyCommandBuffer;
};
