#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "CoreTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Math/Transform.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"

#include "EquipmentAttachmentTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentDefinition;
class UEquipmentInstance;

// CONTRACT: A manager assigns positive serials to all live nodes. Zero is never a usable identity.
namespace UE::Equipment
{
	inline constexpr int32 MaxAttachmentDepth{ 8 };
}

UENUM(BlueprintType)
enum class EEquipmentPartRole : uint8
{
	RootOrStandalone,
	HostModifier,
	IndependentSubEquipment
};

USTRUCT(BlueprintType)
struct FEquipmentAttachmentSlotConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment", meta = (Categories = "AttachSlot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment", meta = (Categories = "Equipment.Part"))
	FGameplayTagQuery AllowedPartQuery;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment")
	FName ParentSocketName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment")
	FTransform AttachOffset{ FTransform::Identity };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment")
	TSoftObjectPtr<UEquipmentDefinition> DefaultPart;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attachment")
	bool bRequired{ false };
};

USTRUCT(BlueprintType)
struct FEquipmentAttachPartParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attachment")
	TObjectPtr<UEquipmentInstance> ParentInstance{ nullptr };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attachment", meta = (Categories = "AttachSlot"))
	FGameplayTag AttachSlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attachment")
	TObjectPtr<const UEquipmentDefinition> Definition{ nullptr };
};

/** Persistent component state record stored in a loadout snapshot (all fields SaveGame-serialized). */
USTRUCT(BlueprintType)
struct FEquipmentPersistentStateRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	FSoftObjectPath ComponentType;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	EEquipmentStateScope Scope{ EEquipmentStateScope::Replicated };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	FInstancedStruct State;

	/** Required stable key within the exact component type on this definition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	FName PersistenceId{ NAME_None };
};


// INVARIANT: ParentIndex is INDEX_NONE for the root or an earlier nonempty record.
USTRUCT(BlueprintType)
struct FEquipmentAttachedPartRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	int32 ParentIndex{ INDEX_NONE };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout", meta = (Categories = "AttachSlot"))
	FGameplayTag AttachSlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	FPrimaryAssetId DefinitionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	bool bExplicitlyEmpty{ false };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	TArray<FEquipmentPersistentStateRecord> States;
};

USTRUCT()
struct FEquipmentAttachmentEntry
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTag AttachSlotTag;

	UPROPERTY()
	TObjectPtr<UEquipmentInstance> Instance{ nullptr };
};

USTRUCT()
struct FEquipmentAttachmentList
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentAttachmentEntry> Items;

	TMap<FGameplayTag, int32> SlotTagToItemIndex;

	void Reindex()
	{
		SlotTagToItemIndex.Reset();
		for (int32 Index{ 0 }; Index < Items.Num(); ++Index)
		{
			SlotTagToItemIndex.Add(Items[Index].AttachSlotTag, Index);
		}
	}
};

/** One replicated property. A selection and its request receipt always travel together. */
USTRUCT()
struct FEquipmentTopologyManifest
{
	GENERATED_BODY()

	UPROPERTY()
	bool bTopologyInitialized{};
	UPROPERTY()
	uint32 TopologyRevision{};
	UPROPERTY()
	uint32 TopologyDigest{};
	UPROPERTY()
	int32 ActiveModuleSerialId{};
	UPROPERTY()
	uint16 ActiveModuleRequestId{};
	UPROPERTY()
	TArray<int32> ExpectedNodeSerials;

	UE_API bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
	[[nodiscard]] bool operator==(const FEquipmentTopologyManifest&) const = default;
};

template<>
struct TStructOpsTypeTraits<FEquipmentTopologyManifest> : TStructOpsTypeTraitsBase2<FEquipmentTopologyManifest>
{
	enum { WithNetSerializer = true, WithIdenticalViaEquality = true };
};

USTRUCT()
struct FEquipmentTopologyItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NodeSerialId{};
	UPROPERTY()
	int32 ParentSerialId{};
	UPROPERTY()
	FGameplayTag AttachSlotTag;
	UPROPERTY()
	FPrimaryAssetId DefinitionId;
	UPROPERTY()
	uint32 RowRevision{};
};

USTRUCT()
struct FEquipmentTopologyList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentTopologyItem> Items;
	UEquipmentInstance* Owner{};

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Info)
	{
		return FastArrayDeltaSerialize<FEquipmentTopologyItem, FEquipmentTopologyList>(Items, Info, *this);
	}

	[[nodiscard]] UE_API uint32 Digest(int32 RootSerial, const FPrimaryAssetId& RootId) const;
	[[nodiscard]] UE_API bool Matches(const FEquipmentTopologyManifest& Manifest, int32 RootSerial, const FPrimaryAssetId& RootId) const;
	UE_API void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&);
};

template<>
struct TStructOpsTypeTraits<FEquipmentTopologyList> : TStructOpsTypeTraitsBase2<FEquipmentTopologyList>
{
	enum { WithNetDeltaSerializer = true };
};

/** Canonical preorder is the array index. Keep removed nodes reachable until their last hook. */
USTRUCT()
struct FEquipmentAppliedNode
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UEquipmentInstance> Node{};
	int32 ParentSerialId{};
	int32 ExecutionHostSerialId{};
	FGameplayTag AttachSlotTag;
};

#undef UE_API
