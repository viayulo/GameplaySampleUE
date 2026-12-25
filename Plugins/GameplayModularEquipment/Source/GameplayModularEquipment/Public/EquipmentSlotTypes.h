#pragma once

#include "Engine/EngineTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentSlotTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentInstance;
class UEquipmentManagerComponent;
class USceneComponent;
struct FEquipmentSlotList;

/** Controls how conflicting equipped items are unequipped during a swap. */
UENUM(BlueprintType)
enum class EEquipmentSwapPolicy : uint8
{
	/** Conflicting items finish Unequipping before the new item begins Equipping. */
	Sequential,
	/** Conflicting items unequip concurrently as the new item begins Equipping. */
	Concurrent
};

/** Designer-configured loadout slot on UEquipmentManagerComponent. */
USTRUCT(BlueprintType)
struct FEquipmentSlotConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Slot", meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Slot", meta = (Categories = "Equipment.HolsterPoint"))
	FGameplayTag HolsterPointOverride;
};

USTRUCT(BlueprintType)
struct FEquipmentAttachTargetHandle
{
	GENERATED_BODY()

	[[nodiscard]] bool IsValid() const { return Id != 0 && Manager.IsValid(); }
	[[nodiscard]] bool operator==(const FEquipmentAttachTargetHandle&) const = default;

private:
	friend class UEquipmentManagerComponent;
	UPROPERTY(Transient)
	TWeakObjectPtr<UEquipmentManagerComponent> Manager;
	UPROPERTY(Transient)
	uint64 Id{};
};

USTRUCT(BlueprintType)
struct FEquipmentProvidedAttachTarget
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	FGameplayTag PointTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	FName SocketName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	FTransform RelativeOffset{ FTransform::Identity };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	int32 Priority{};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	FName ProviderId;
};

/** Resolved physical attach target for a wielding or holster point tag. */
USTRUCT(BlueprintType)
struct FEquipmentAttachTarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach")
	TWeakObjectPtr<USceneComponent> TargetComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach")
	FName SocketName{ NAME_None };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach")
	FTransform RelativeOffset{ FTransform::Identity };

	[[nodiscard]] bool IsValid() const
	{
		return TargetComponent.IsValid();
	}
};

/** Designer-configured attach target resolved against the owning pawn on BeginPlay. */
USTRUCT(BlueprintType)
struct FEquipmentAttachTargetConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach", meta = (Categories = "Equipment.WieldingPoint,Equipment.HolsterPoint"))
	FGameplayTag PointTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach", meta = (UseComponentPicker, AllowedClasses = "/Script/Engine.SceneComponent"))
	FComponentReference TargetComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach")
	FName SocketName{ NAME_None };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Attach")
	FTransform RelativeOffset{ FTransform::Identity };
};

/** Replicated slot entry inside FEquipmentSlotList. */
USTRUCT()
struct FEquipmentSlotEntry : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTag SlotTag;

	UPROPERTY()
	TObjectPtr<UEquipmentInstance> Instance{ nullptr };

	UPROPERTY()
	EEquipmentSlotActivation ActivationState{ EEquipmentSlotActivation::Empty };

	UPROPERTY()
	FGameplayTag ActiveWieldingPoint;

	UPROPERTY()
	float TransitionDuration{ 0.0f };

	UPROPERTY()
	double TransitionStartServerTime{ 0.0 };

	/** Server-only monotonic counter used to break conflict unequip ordering deterministically. */
	UPROPERTY(NotReplicated)
	uint64 EquipSequenceNumber{ 0 };

	UE_API void PreReplicatedRemove(const FEquipmentSlotList& InArraySerializer);
	UE_API void PostReplicatedAdd(const FEquipmentSlotList& InArraySerializer);
	UE_API void PostReplicatedChange(const FEquipmentSlotList& InArraySerializer);
};

/** Replicated FastArray of equipment slots owned by UEquipmentManagerComponent. */
USTRUCT()
struct FEquipmentSlotList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentSlotEntry> Items;

	UPROPERTY(NotReplicated)
	TObjectPtr<UEquipmentManagerComponent> OwnerManager{ nullptr };

	void SetOwnerManager(UEquipmentManagerComponent* InOwner)
	{
		OwnerManager = InOwner;
	}

	[[nodiscard]] UE_API const FEquipmentSlotEntry* FindEntry(FGameplayTag SlotTag) const;
	[[nodiscard]] UE_API FEquipmentSlotEntry* FindEntryMutable(FGameplayTag SlotTag);
	[[nodiscard]] UE_API const FEquipmentSlotEntry* FindEntryByInstance(const UEquipmentInstance* Instance) const;
	[[nodiscard]] UE_API FEquipmentSlotEntry* FindEntryByInstanceMutable(const UEquipmentInstance* Instance);

	UE_API void MarkEntryDirty(FEquipmentSlotEntry& Entry);

	UE_API void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FEquipmentSlotEntry, FEquipmentSlotList>(Items, DeltaParms, *this);
	}
};

template <>
struct TStructOpsTypeTraits<FEquipmentSlotList> : public TStructOpsTypeTraitsBase2<FEquipmentSlotList>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

/** Snapshot of a slot's runtime state used for Effective State diffing, prediction, and planning. */
struct [[nodiscard]] FEquipmentSlotStateSnapshot
{
	TWeakObjectPtr<UEquipmentInstance> Instance;
	EEquipmentSlotActivation ActivationState{ EEquipmentSlotActivation::Empty };
	FGameplayTag ActiveWieldingPoint;
	float TransitionDuration{ 0.0f };
	double TransitionStartTime{ 0.0 };
	uint64 EquipSequenceNumber{ 0 };

	static UE_API FEquipmentSlotStateSnapshot FromEntry(const FEquipmentSlotEntry& Entry);

	[[nodiscard]] bool operator==(const FEquipmentSlotStateSnapshot& Other) const
	{
		return Instance == Other.Instance
			&& ActivationState == Other.ActivationState
			&& ActiveWieldingPoint == Other.ActiveWieldingPoint;
	}

	[[nodiscard]] bool operator!=(const FEquipmentSlotStateSnapshot& Other) const
	{
		return !(*this == Other);
	}
};

/** Owning-client predicted overlay entry stamped with a monotonic RequestId. */
struct FEquipmentPredictedSlotEntry
{
	uint16 RequestId{ 0 };
	FGameplayTag SlotTag;
	FEquipmentSlotStateSnapshot PredictedState;
	bool bQueuedPhase{ false };
};

/** Most recent server rejection info surfaced in the Gameplay Debugger. */
struct FEquipmentRejectionInfo
{
	uint16 RequestId{ 0 };
	FGameplayTag ReasonTag;
	double ServerWorldTime{ 0.0 };
};

/** Kind of equip/unequip transition request passed to ResolveEquipPlan. */
enum class EEquipmentRequestKind : uint8
{
	Equip,
	Unequip,
	Swap
};

/** Pure input structure for ResolveEquipPlan. */
struct FEquipmentEquipRequest
{
	EEquipmentRequestKind Kind{ EEquipmentRequestKind::Equip };
	FGameplayTag SlotTag;
	FGameplayTag PreferredPoint;
	EEquipmentSwapPolicy SwapPolicy{ EEquipmentSwapPolicy::Sequential };
	double NowTime{ 0.0 };
};

/** One deterministic transition step produced by ResolveEquipPlan. */
struct FEquipmentTransitionStep
{
	FGameplayTag SlotTag;
	EEquipmentSlotActivation TargetState{ EEquipmentSlotActivation::Empty };
	FGameplayTag ActiveWieldingPoint;
	float Duration{ 0.0f };
	bool bInterrupted{ false };
	int32 PhaseIndex{ 0 };
	/** A slot may be cleared or reused while a conflict is unequipping. */
	TWeakObjectPtr<UEquipmentInstance> ExpectedInstance;
};

/** Complete deterministic transition plan produced by ResolveEquipPlan. */
struct FEquipmentTransitionPlan
{
	FGameplayTag TargetSlotTag;
	FGameplayTag ResolvedWieldingPoint;
	FGameplayTagContainer AdditionalOccupiedPoints;
	TArray<FEquipmentTransitionStep> Steps;
};

#undef UE_API
