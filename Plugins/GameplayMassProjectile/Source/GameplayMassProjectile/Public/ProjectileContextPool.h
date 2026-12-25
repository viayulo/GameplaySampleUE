#pragma once

#include "Containers/Array.h"
#include "Containers/StaticArray.h"
#include "CoreTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class FReferenceCollector;
class UObject;
class UProjectileLauncherComponent;

/**
 * Non-trivial per-projectile launch context stored out-of-line in FProjectileContextPool.
 * Written only on the game thread at spawn commit and destroy funnel; read-only during simulation.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileContextSlot
{
	TWeakObjectPtr<AActor> Instigator;
	FObjectKey InstigatorKey;
	TWeakObjectPtr<UObject> SourceObject;
	TWeakObjectPtr<UObject> NetworkSourceObject;
	TWeakObjectPtr<UProjectileLauncherComponent> Launcher;
	TArray<TWeakObjectPtr<AActor>> ActorsToIgnore;
	TArray<uint32> IgnoredActorIds;
	FInstancedStruct CustomPayload;
	FGameplayTag GroupTag;
	uint16 Generation{1};
	bool bOccupied{false};
};

/**
 * Fixed-capacity paged pool mapping 32-bit ContextHandles (20-bit index + 12-bit generation)
 * to stable FProjectileContextSlot memory that never relocates during parallel reads.
 */
class GAMEPLAYMASSPROJECTILE_API FProjectileContextPool
{
public:
	static constexpr uint32 InvalidHandle = 0;
	static constexpr uint32 IndexBits = 20;
	static constexpr uint32 IndexMask = (1u << IndexBits) - 1u;
	static constexpr uint32 GenerationBits = 12;
	static constexpr uint32 GenerationMask = (1u << GenerationBits) - 1u;
	static constexpr uint32 SlotsPerPage = 1024;
	static constexpr uint32 MaxPages = 1024;

	/** Allocates a context slot on the game thread and returns its packed generation-tagged handle. */
	[[nodiscard("Keep the context handle to release the slot.")]]
	uint32 Allocate(
		TWeakObjectPtr<AActor> InInstigator,
		FObjectKey InInstigatorKey,
		TWeakObjectPtr<UObject> InSourceObject,
		TArray<TWeakObjectPtr<AActor>>&& InActorsToIgnore,
		FInstancedStruct&& InCustomPayload,
		FGameplayTag InGroupTag,
		TWeakObjectPtr<UProjectileLauncherComponent> InLauncher = nullptr,
		TWeakObjectPtr<UObject> InNetworkSourceObject = nullptr);

	/** Releases a context slot on the game thread and increments its generation. Returns false if stale or invalid. */
	bool Release(uint32 Handle);

	/** Resolves a handle to its slot if occupied and generation matches; returns nullptr otherwise. Safe for parallel reads. */
	[[nodiscard]] const FProjectileContextSlot* Resolve(uint32 Handle) const;

	/** Returns the number of currently occupied context slots. */
	[[nodiscard]] uint32 GetActiveCount() const { return ActiveCount; }

	/** Clears all pages and resets pool allocation state. Game thread only. */
	void Reset();

	void AddReferencedObjects(FReferenceCollector& Collector);

private:
	struct FPage
	{
		FProjectileContextSlot Slots[SlotsPerPage];
	};

	[[nodiscard]] static constexpr uint32 MakeHandle(uint32 Index, uint16 Generation)
	{
		return ((static_cast<uint32>(Generation) & GenerationMask) << IndexBits) | (Index & IndexMask);
	}

	[[nodiscard]] static constexpr uint32 ExtractIndex(uint32 Handle)
	{
		return Handle & IndexMask;
	}

	[[nodiscard]] static constexpr uint16 ExtractGeneration(uint32 Handle)
	{
		return static_cast<uint16>((Handle >> IndexBits) & GenerationMask);
	}

	TStaticArray<TUniquePtr<FPage>, MaxPages> Pages;
	TArray<uint32> FreeIndices;
	uint32 NextFreshIndex{0};
	uint32 ActiveCount{0};
};
