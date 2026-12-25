#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/IndirectArray.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "InstancedStaticMesh/InstanceAttributeTracker.h"
#include "Mass/EntityHandle.h"
#include "Math/Vector.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/TypeHash.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileFXRegistry.generated.h"

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraDataChannel;
class UNiagaraDataChannelAsset;
class UNiagaraSystem;
class UStaticMesh;

/**
 * Classifies the Niagara Data Channel layout written by UProjectileNDCFlushProcessor.
 */
UENUM(BlueprintType)
enum class EProjectileNDCChannelKind : uint8
{
	Impact,
	Trail,
	Body
};

/** Typed NDC writer matching §5.1 impact entries (`Location`, `Normal`, `SurfaceVariant`, `Scale`, `bAuthoritative`). */
struct FProjectileImpactNDCWriter : public FNDCWriterBase
{
	NDCVarWriter(FNiagaraPosition, Location);
	NDCVarWriter(FVector, Normal);
	NDCVarWriter(int32, SurfaceVariant);
	NDCVarWriter(float, Scale);
	NDCVarWriter(bool, bAuthoritative);
};

/** Typed NDC writer matching §5.1 trail entries (`Location`, `PrevLocation`, `TrailId`, `Age`). */
struct FProjectileTrailNDCWriter : public FNDCWriterBase
{
	NDCVarWriter(FNiagaraPosition, Location);
	NDCVarWriter(FNiagaraPosition, PrevLocation);
	NDCVarWriter(int32, TrailId);
	NDCVarWriter(float, Age);
};

/** Typed NDC writer matching §5.1 small-body entries (`Location`, `PrevLocation`, `Velocity`, `Scale`). */
struct FProjectileBodyNDCWriter : public FNDCWriterBase
{
	NDCVarWriter(FNiagaraPosition, Location);
	NDCVarWriter(FNiagaraPosition, PrevLocation);
	NDCVarWriter(FVector, Velocity);
	NDCVarWriter(float, Scale);
};

/**
 * Per-channel instrumentation recorded during each frame's NDC flush.
 */
struct GAMEPLAYMASSPROJECTILEFX_API FProjectileNDCChannelFrameStats
{
	int32 WriteCallsThisFrame{0};
	int32 EntriesWrittenThisFrame{0};
	int32 EntriesDroppedThisFrame{0};
};

/**
 * Key identifying an Instanced Static Mesh component pool (static mesh + ordered material overrides).
 */
struct GAMEPLAYMASSPROJECTILEFX_API FProjectileISMPoolKey
{
	TObjectKey<UStaticMesh> MeshKey;
	TArray<TObjectKey<UMaterialInterface>> MaterialKeys;

	[[nodiscard]] bool operator==(const FProjectileISMPoolKey& Other) const
	{
		return MeshKey == Other.MeshKey && MaterialKeys == Other.MaterialKeys;
	}

	[[nodiscard]] friend uint32 GetTypeHash(const FProjectileISMPoolKey& Key)
	{
		uint32 Hash = GetTypeHash(Key.MeshKey);
		for (const TObjectKey<UMaterialInterface>& MatKey : Key.MaterialKeys)
		{
			Hash = HashCombine(Hash, GetTypeHash(MatKey));
		}
		return Hash;
	}
};

/**
 * Runtime metadata for a single registered Niagara Data Channel.
 */
struct FProjectileRegisteredNDCChannel
{
	EProjectileNDCChannelKind Kind{EProjectileNDCChannelKind::Impact};
	FSoftObjectPath AssetPath;
	TWeakObjectPtr<UNiagaraDataChannelAsset> ChannelAsset;
	TWeakObjectPtr<UNiagaraSystem> GlobalSystem;
	TWeakObjectPtr<UNiagaraComponent> PlacedGlobalComponent;
	int32 MaxEntriesPerFrame{0};
	FProjectileImpactNDCWriter ImpactWriter;
	FProjectileTrailNDCWriter TrailWriter;
	FProjectileBodyNDCWriter BodyWriter;
	FProjectileNDCChannelFrameStats FrameStats;
};

/**
 * World subsystem owning registered Niagara Data Channel writers, per-channel flush caps/stats,
 * and pooled UInstancedStaticMeshComponents for mesh-body and stuck projectiles.
 * Game thread only.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEFX_API UProjectileFXRegistry : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr uint16 InvalidChannelIndex = 0xFFFF;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Registers an NDC asset and returns its compact uint16 channel index, or InvalidChannelIndex on null/missing asset. */
	uint16 RegisterChannel(
		const TSoftObjectPtr<UNiagaraDataChannelAsset>& AssetRef,
		EProjectileNDCChannelKind Kind,
		int32 MaxEntriesPerFrame = 0);

	/** Resolve a Global body/trail reader during template construction, without spawning it. */
	void RegisterGlobalSystem(uint16 ChannelIndex, const TSoftObjectPtr<UNiagaraSystem>& SystemRef);

	/** Start or reuse the world-space reader after a successful Global channel write. */
	void EnsureGlobalSystem(uint16 ChannelIndex);

	/** Updates the optional per-frame entry cap for an already registered channel (0 = uncapped). */
	void SetChannelMaxEntriesPerFrame(uint16 ChannelIndex, int32 MaxEntriesPerFrame);

	/** Resets per-frame write/drop counters before flushing. Game thread only. */
	void ResetFrameStats();

	/** Records write and drop statistics for a registered channel during NDC flush. */
	void RecordChannelFlushStats(uint16 ChannelIndex, int32 NumWriteCalls, int32 NumWritten, int32 NumDropped);

	/** Returns the number of registered channels. */
	[[nodiscard]] int32 GetChannelCount() const { return Channels.Num(); }

	/** Returns mutable channel metadata by index, or nullptr if invalid. Game thread only. */
	[[nodiscard]] FProjectileRegisteredNDCChannel* GetMutableChannel(uint16 ChannelIndex);

	/** Returns const channel metadata by index, or nullptr if invalid. Game thread only. */
	[[nodiscard]] const FProjectileRegisteredNDCChannel* GetChannel(uint16 ChannelIndex) const;

	/** Returns instrumentation stats for a channel index. */
	[[nodiscard]] FProjectileNDCChannelFrameStats GetChannelStats(uint16 ChannelIndex) const;

	/** Sets/gets last measured GT NDC flush duration in milliseconds. */
	void SetLastNDCFlushMs(double Ms) { LastNDCFlushMs = Ms; }
	[[nodiscard]] double GetLastNDCFlushMs() const { return LastNDCFlushMs; }

	/** Finds or creates a transient UInstancedStaticMeshComponent for the specified mesh/materials on GT. */
	[[nodiscard]] UInstancedStaticMeshComponent* GetOrCreateISMComponent(
		UStaticMesh* Mesh,
		TConstArrayView<UMaterialInterface*> Materials,
		const FProjectileISMPoolKey& Key);

	/** Finds an existing ISM instance ID allocated for Entity, if any. */
	[[nodiscard]] bool FindISMInstance(FMassEntityHandle Entity, FProjectileISMPoolKey& OutKey, FPrimitiveInstanceId& OutInstanceId) const;

	/** Records a newly allocated ISM instance ID for Entity and updates STAT_MassProjectile_ISMInstances. */
	void RegisterISMInstance(FMassEntityHandle Entity, const FProjectileISMPoolKey& Key, FPrimitiveInstanceId InstanceId);

	/** Batches removal of ISM instances for entities destroyed in the Destroy Funnel. */
	void ReleaseISMInstances(TConstArrayView<FMassEntityHandle> DestroyedEntities);

	/** Returns active tracked ISM instance count across all pools. Game thread only. */
	[[nodiscard]] int32 GetActiveISMInstanceCount() const { return EntityToISMInstance.Num(); }

	/** Returns number of active ISM component pools. Game thread only. */
	[[nodiscard]] int32 GetActiveISMPoolCount() const { return ISMPools.Num(); }

	/** Finds an ISM component pool by mesh pointer (first matching pool). Game thread only. */
	[[nodiscard]] UInstancedStaticMeshComponent* FindISMComponentForMesh(const UStaticMesh* Mesh) const;

private:
	struct FISMInstanceBinding
	{
		FProjectileISMPoolKey Key;
		FPrimitiveInstanceId InstanceId;
	};

	[[nodiscard]] uint16 RegisterResolvedAsset(UNiagaraDataChannelAsset* Asset, const FSoftObjectPath& AssetPath, EProjectileNDCChannelKind Kind, int32 MaxEntriesPerFrame);
	void EnsureISMHostActor();

	FDelegateHandle OnEntitiesDestroyedHandle;
	// Niagara caches pointers into each writer. Only the pointer array may relocate.
	TIndirectArray<FProjectileRegisteredNDCChannel> Channels;
	TMap<TPair<FSoftObjectPath, uint8>, uint16> AssetPathToChannelIndex;
	TMap<TPair<TObjectKey<UNiagaraDataChannelAsset>, uint8>, uint16> AssetObjToChannelIndex;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraDataChannelAsset>> KeepAliveChannelAssets;

	// Keys keep registered systems loaded. Values are owned components, created on first use.
	UPROPERTY(Transient)
	TMap<TObjectPtr<UNiagaraSystem>, TObjectPtr<UNiagaraComponent>> GlobalSystemComponents;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ISMHostActor{nullptr};

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> KeepAliveISMComponents;

	TMap<FProjectileISMPoolKey, TWeakObjectPtr<UInstancedStaticMeshComponent>> ISMPools;
	TMap<FMassEntityHandle, FISMInstanceBinding> EntityToISMInstance;

	double LastNDCFlushMs{0.0};
};
