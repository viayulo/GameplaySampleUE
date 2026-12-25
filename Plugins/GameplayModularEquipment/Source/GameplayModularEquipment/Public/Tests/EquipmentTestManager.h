#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"
#include <initializer_list>

namespace UE::Equipment::Tests
{
	/** Keep registration changes local to the scenario, including any simulated peers. */
	[[nodiscard]] inline UEquipmentGlobalSystemRegistry* MakeTestRegistry()
	{
		auto* Registry{ NewObject<UEquipmentGlobalSystemRegistry>() };
		Registry->RebuildRegistry();
		return Registry;
	}

	inline UEquipmentReloadCoordinatorComponent* AddReloadCoordinator(UEquipmentManagerComponent& Manager)
	{
		auto* Reload{ NewObject<UEquipmentReloadCoordinatorComponent>(Manager.GetOwner()) };
		Reload->Connect(&Manager);
		return Reload;
	}

	[[nodiscard]] inline UEquipmentManagerComponent* MakeTestManager(std::initializer_list<FGameplayTag> SlotTags,
		UEquipmentGlobalSystemRegistry* Registry = nullptr)
	{
		TArray<FEquipmentSlotConfig> Slots;
		for (const FGameplayTag& Tag : SlotTags)
		{
			Slots.Add(FEquipmentSlotConfig{ Tag, {} });
		}

		auto* Manager{ NewObject<UEquipmentManagerComponent>(NewObject<APawn>()) };
		Manager->SetGlobalSystemRegistryOverrideForTest(Registry ? Registry : MakeTestRegistry());
		Manager->SetSlotConfigsForTest(MoveTemp(Slots));
		return Manager;
	}
}

#endif
