#pragma once

#include "EquipmentComponent.h"
#include "EquipmentShot.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"

#include "EquipmentStateRegistry.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentDefinition;
class UEquipmentInstance;
struct FEquipmentReplicatedStateList;

/** Single replicated component state item inside FEquipmentReplicatedStateList. */
USTRUCT()
struct FEquipmentReplicatedStateItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NodeSerialId{};

	UPROPERTY()
	uint32 IntroducedTopologyRevision{};

	UPROPERTY()
	int32 ComponentIndex{ INDEX_NONE };

	UPROPERTY()
	TInstancedStruct<FEquipmentComponentState> State;

	UE_API void PreReplicatedRemove(const FEquipmentReplicatedStateList& InArraySerializer);
	UE_API void PostReplicatedAdd(const FEquipmentReplicatedStateList& InArraySerializer);
	UE_API void PostReplicatedChange(const FEquipmentReplicatedStateList& InArraySerializer);
};

/**
 * Replicated component state registry owned by UEquipmentInstance.
 * Maintains an O(1) (NodeSerialId, ComponentIndex) -> item index lookup because FastArray order is not preserved on clients.
 */
USTRUCT()
struct FEquipmentReplicatedStateList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentReplicatedStateItem> Items;

	UPROPERTY(NotReplicated)
	TObjectPtr<UEquipmentInstance> OwnerInstance{ nullptr };

	/** Initializes items for every component on Definition that declares a replicated state type. */
	UE_API void InitializeFromDefinition(const UEquipmentDefinition& Definition, UEquipmentInstance* InOwner);

	/** Associates the owning UEquipmentInstance for replication notifications. */
	void SetOwnerInstance(UEquipmentInstance* InOwner)
	{
		OwnerInstance = InOwner;
	}

	/** Rebuilds the transient (NodeSerialId, ComponentIndex) -> Items index map. */
	UE_API void RebuildLookup() const;

	/** Marks lookup as requiring rebuild on next access (e.g. after PreReplicatedRemove). */
	void MarkLookupDirty() const
	{
		bLookupDirty = true;
	}

	/** Returns mutable struct view for ComponentIndex, or empty view if that component has no replicated state. */
	[[nodiscard]] UE_API FStructView GetMutableStateView(int32 NodeSerialId, int32 ComponentIndex);

	/** Returns const struct view for ComponentIndex, or empty view if that component has no replicated state. */
	[[nodiscard]] UE_API FConstStructView GetStateView(int32 NodeSerialId, int32 ComponentIndex) const;

	/** Authority-only: marks the item for ComponentIndex dirty in FastArraySerializer. */
	UE_API bool MarkStateDirty(int32 NodeSerialId, int32 ComponentIndex);

	[[nodiscard]] int32 Num() const
	{
		return Items.Num();
	}

	UE_API void Reset();

	/** Called by FastArraySerializer after a batch of delta updates completes on clients. */
	UE_API void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FEquipmentReplicatedStateItem, FEquipmentReplicatedStateList>(Items, DeltaParms, *this);
	}

private:
	void EnsureLookupFresh() const;

	mutable TMap<TPair<int32, int32>, int32> ComponentIndexToItemIndex;
	mutable bool bLookupDirty{ false };
};

template <>
struct TStructOpsTypeTraits<FEquipmentReplicatedStateList> : public TStructOpsTypeTraitsBase2<FEquipmentReplicatedStateList>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

struct FEquipmentPartitionShotStateList;

USTRUCT()
struct FEquipmentPartitionShotStateItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NodeSerialId{};
	UPROPERTY()
	uint32 IntroducedTopologyRevision{};
	UPROPERTY()
	FEquipmentShotState State;

	UE_API void PreReplicatedRemove(const FEquipmentPartitionShotStateList& List);
	UE_API void PostReplicatedAdd(const FEquipmentPartitionShotStateList& List);
	UE_API void PostReplicatedChange(const FEquipmentPartitionShotStateList& List);
};

USTRUCT()
struct FEquipmentPartitionShotStateList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentPartitionShotStateItem> Items;
	UEquipmentInstance* Owner{};

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Info)
	{
		return FastArrayDeltaSerialize<FEquipmentPartitionShotStateItem, FEquipmentPartitionShotStateList>(Items, Info, *this);
	}
	UE_API void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&);
};

template<>
struct TStructOpsTypeTraits<FEquipmentPartitionShotStateList> : TStructOpsTypeTraitsBase2<FEquipmentPartitionShotStateList>
{
	enum { WithNetDeltaSerializer = true };
};

/**
 * Non-replicated per-instance component state array, index-aligned with UEquipmentDefinition::Components.
 */
USTRUCT()
struct FEquipmentLocalStateArray
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TInstancedStruct<FEquipmentComponentState>> States;

	/** Builds local state structs index-aligned with Definition.Components. */
	UE_API void InitializeFromDefinition(const UEquipmentDefinition& Definition);

	/** Returns mutable struct view for ComponentIndex, or empty view if that component has no local state. */
	[[nodiscard]] UE_API FStructView GetMutableStateView(int32 ComponentIndex);

	/** Returns const struct view for ComponentIndex, or empty view if that component has no local state. */
	[[nodiscard]] UE_API FConstStructView GetStateView(int32 ComponentIndex) const;

	[[nodiscard]] int32 Num() const
	{
		return States.Num();
	}

	UE_API void Reset();
};

#undef UE_API
