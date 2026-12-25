#pragma once

#if WITH_GAMEPLAY_DEBUGGER

#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"

class UEquipmentInstance;
class UEquipmentManagerComponent;

/** Read-only debug context passed to FEquipmentComponent::GetGameplayDebuggerInfo. */
struct FEquipmentComponentDebugContext
{
	int32 ComponentIndex{ INDEX_NONE };
	FGameplayTag SlotTag;
	EEquipmentSlotActivation ActivationState{ EEquipmentSlotActivation::Empty };
	FConstStructView ReplicatedState;
	FConstStructView LocalState;
	double ServerWorldTime{ 0.0 };
	bool bIsServerView{ true };

	template <typename T>
	[[nodiscard]] const T* GetReplicatedState() const
	{
		return ReplicatedState.GetPtr<T>();
	}

	template <typename T>
	[[nodiscard]] const T* GetLocalState() const
	{
		return LocalState.GetPtr<T>();
	}
};

/** Only the integration debugger has access to live game objects. */
struct FEquipmentGlobalDebugContext : FEquipmentComponentDebugContext
{
	FEquipmentGlobalDebugContext(const UEquipmentInstance& InInstance, const UEquipmentManagerComponent* InManager)
		: Instance(InInstance), Manager(InManager) {}
	const UEquipmentInstance& Instance;
	const UEquipmentManagerComponent* Manager{};
};

#endif // WITH_GAMEPLAY_DEBUGGER
