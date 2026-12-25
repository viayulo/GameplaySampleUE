#pragma once

#include "EquipmentResourceTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "StructUtils/StructView.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class APawn;
class UEquipmentInstance;
class UEquipmentManagerComponent;

/** Execution context passed to stateless UEquipmentGlobalSystem hooks. */
struct FEquipmentGlobalContext
{
	explicit FEquipmentGlobalContext(UEquipmentInstance& InInstance, UEquipmentManagerComponent* InManager = nullptr)
		: Instance(InInstance)
		, Manager(InManager)
	{
	}

	UEquipmentInstance& Instance;
	UEquipmentManagerComponent* Manager{ nullptr };
	int32 ComponentIndex{ INDEX_NONE };
	FGameplayTag SlotTag;
	FGameplayTag ActiveWieldingPoint;
	FGameplayTag RemoveReason;
	/** Set only for resource commits with a shared operation identity. */
	FEquipmentResourceOperation ResourceOperation;
	FEquipmentReloadEntryKey CapturedReloadEntry;
	FGameplayTag CapturedReloadInteraction;
	EEquipmentTransitionFlags Flags{ EEquipmentTransitionFlags::None };
	float TransitionElapsed{ 0.0f };
	float TransitionDuration{ 0.0f };

	[[nodiscard]] UE_API bool HasAuthority() const;
	[[nodiscard]] UE_API bool IsLocallyControlled() const;
	[[nodiscard]] UE_API APawn* GetOwnerPawn() const;

	/** Authority-only: marks this component's replicated state item dirty for replication. */
	UE_API void MarkReplicatedStateDirty() const;

	/** During OnEquipmentEvent, return one request for the dispatcher's existing bounded FIFO. */
	void RequestFollowUpEvent(const FEquipmentEvent& Event) const
	{
		if (FollowUp) { FollowUp->Emplace(Event); }
	}

	template <typename T>
	[[nodiscard]] const T* GetReplicatedState() const
	{
		return ReplicatedState.GetPtr<T>();
	}

	/** Only an authority command may write the exact row bound for it. */
	template <typename T>
	[[nodiscard]] T* EditReplicatedState() const
	{
		return WritableReplicatedState().GetPtr<T>();
	}

	template <typename T>
	[[nodiscard]] T* GetLocalState() const
	{
		return LocalState.GetPtr<T>();
	}

private:
	friend class UEquipmentInstance;
	friend class UEquipmentManagerComponent;
	friend class UEquipmentGlobalSystem;
	friend struct FEquipmentInputRouter;
	friend struct FEquipmentLifecycleDispatcher;
	friend struct FEquipmentTestAccess;

	UE_API void BindState();
	[[nodiscard]] UE_API FStructView WritableReplicatedState() const;

	FConstStructView ReplicatedState;
	FStructView LocalState;
	TOptional<FEquipmentEvent>* FollowUp{};
};

#undef UE_API
