#pragma once

#include "Containers/Array.h"
#include "EquipmentReloadTypes.h"
#include "Net/Serialization/FastArraySerializer.h"

#include "EquipmentReloadHistory.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentReloadCoordinatorComponent;
struct FEquipmentReloadHistory;

USTRUCT()
struct FEquipmentReloadHistoryItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 HostSerial{};

	UPROPERTY()
	int32 ComponentIndex{ INDEX_NONE };

	UPROPERTY()
	TArray<FEquipmentReloadTransitionRecord> RecentTransitions;

	UE_API void PostReplicatedAdd(const FEquipmentReloadHistory& History);
	UE_API void PostReplicatedChange(const FEquipmentReloadHistory& History);
};

/** Kept separate from the balance so ordinary shot replication never resends reload history. */
USTRUCT()
struct FEquipmentReloadHistory : public FFastArraySerializer
{
	GENERATED_BODY()

	static constexpr int32 Limit{ 16 };

	UPROPERTY()
	TArray<FEquipmentReloadHistoryItem> Items;

	UPROPERTY(NotReplicated)
	TObjectPtr<UEquipmentReloadCoordinatorComponent> Owner{ nullptr };

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
	{
		return FastArrayDeltaSerialize<FEquipmentReloadHistoryItem, FEquipmentReloadHistory>(Items, Params, *this);
	}
};

template <>
struct TStructOpsTypeTraits<FEquipmentReloadHistory> : TStructOpsTypeTraitsBase2<FEquipmentReloadHistory>
{
	enum { WithNetDeltaSerializer = true };
};

#undef UE_API
