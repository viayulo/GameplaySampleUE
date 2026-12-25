#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Engine/NetSerialization.h"
#include "GameplayTagContainer.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileNetTypes.generated.h"

class AActor;
class AProjectileNetManager;
class FArchive;
class UPackageMap;
class UProjectileNetComponent;

/**
 * Compact wire launch payload sent from client -> server (in batches) and server -> remote clients.
 * Optional fields (GroupTag, GuidanceChannelId, NetworkId) use a bitmask and consume zero bytes when unused.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetLaunch
{
	GENERATED_BODY()

	uint32 PredictionId{0};
	uint32 NetworkId{0};
	// PredictionId and NetworkId denote the first IDs in each contiguous block.
	FProjectileLaunchToken Token;
	uint8 PelletCount{ 1 };
	uint16 PelletSpreadHalfAngleQ{ 0 }; // hundredths of a degree, server multicast only
	uint16 ConfigIndex{0};

	UPROPERTY()
	FVector_NetQuantize Origin{FVector::ZeroVector};

	UPROPERTY()
	FVector_NetQuantizeNormal Direction{FVector::ForwardVector};

	double FireServerTime{0.0};
	uint32 SpreadSeed{0};

	/** Quantized speed override in 10 cm/s units; 0 uses the config asset's InitialSpeed. */
	uint16 SpeedOverrideQ{0};
	uint8 OwnerPlayerIndex{0};

	FGameplayTag GroupTag;
	uint32 GuidanceChannelId{0};

	[[nodiscard]] static uint16 QuantizeSpeedOverride(float SpeedCmPerSec);
	[[nodiscard]] static float DequantizeSpeedOverride(uint16 SpeedQ);

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FProjectileNetLaunch> : public TStructOpsTypeTraitsBase2<FProjectileNetLaunch>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Server -> owner-client prediction confirmation or rejection record.
 * ServerOrigin and ServerDirection are serialized only when bAccepted is true.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectilePredictionAck
{
	GENERATED_BODY()

	uint32 PredictionId{0};
	uint32 NetworkId{0};
	uint8 PelletCount{ 1 };
	uint16 ServerPelletSpreadHalfAngleQ{ 0 };
	uint16 ServerSpeedOverrideQ{ 0 };
	uint32 ServerSpreadSeed{ 0 };
	bool bAccepted{false};

	UPROPERTY()
	FVector_NetQuantize10 ServerOrigin{FVector::ZeroVector};

	UPROPERTY()
	FVector_NetQuantizeNormal ServerDirection{FVector::ForwardVector};

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FProjectilePredictionAck> : public TStructOpsTypeTraitsBase2<FProjectilePredictionAck>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Reliable client -> server RPC command targeting an active or recently predicted projectile.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetCommand
{
	GENERATED_BODY()

	uint32 NetworkId{0};
	uint32 PredictionId{0};
	EProjectileNetCommandType CommandType{EProjectileNetCommandType::Detonate};

	FGameplayTag GroupTag;
	EProjectileGuidanceMode GuidanceMode{EProjectileGuidanceMode::None};

	UPROPERTY()
	FVector_NetQuantize TargetLocation{FVector::ZeroVector};

	uint32 GuidanceChannelId{0};

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FProjectileNetCommand> : public TStructOpsTypeTraitsBase2<FProjectileNetCommand>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Authoritative terminal outcome (TerminalHit, Expired, Stuck, or Detonation) multicast to clients for reconciliation.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetTerminalEvent
{
	GENERATED_BODY()

	uint32 NetworkId{0};
	uint32 OwnerPredictionId{ 0 };
	EProjectileImpactType EventType{EProjectileImpactType::TerminalHit};

	UPROPERTY()
	FVector_NetQuantize10 Location{FVector::ZeroVector};

	UPROPERTY()
	FVector_NetQuantizeNormal Normal{FVector::UpVector};

	uint8 SurfaceType{0};
	uint8 OwnerPlayerIndex{0};

	TWeakObjectPtr<AActor> AttachedActor;
	FName AttachedComponentName{NAME_None};
	FName BoneName{NAME_None};

	UPROPERTY()
	FVector_NetQuantize10 RelativeLoc{FVector::ZeroVector};

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FProjectileNetTerminalEvent> : public TStructOpsTypeTraitsBase2<FProjectileNetTerminalEvent>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Throttled unreliable guidance channel update replicated from server to clients.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetGuidanceChannelUpdate
{
	GENERATED_BODY()

	uint32 ChannelId{0};

	UPROPERTY()
	FVector_NetQuantize Location{FVector::ZeroVector};

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FProjectileNetGuidanceChannelUpdate> : public TStructOpsTypeTraitsBase2<FProjectileNetGuidanceChannelUpdate>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Optional transport hook allowing multi-world automation tests to route RPC payloads through simulated latency/jitter/loss
 * while production and Editor PIE execute Unreal's native RPC paths directly.
 */
class GAMEPLAYMASSPROJECTILE_API IProjectileNetTransport
{
public:
	virtual ~IProjectileNetTransport() = default;

	virtual void SendServerLaunches(UProjectileNetComponent* SourceComp, TConstArrayView<FProjectileNetLaunch> Launches) = 0;
	virtual void SendServerCommand(UProjectileNetComponent* SourceComp, const FProjectileNetCommand& Command) = 0;
	virtual void SendClientAcks(UProjectileNetComponent* TargetComp, TConstArrayView<FProjectilePredictionAck> Acks) = 0;
	virtual void SendMulticastLaunches(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetLaunch> Launches) = 0;
	virtual void SendMulticastTerminalEvents(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetTerminalEvent> Events) = 0;
	virtual void SendMulticastGuidanceChannels(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates) = 0;
};
