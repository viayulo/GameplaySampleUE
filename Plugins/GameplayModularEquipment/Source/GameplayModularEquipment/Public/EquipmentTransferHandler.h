#pragma once

#include "EquipmentLoadoutTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"

#include "EquipmentTransferHandler.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class AActor;
class UEquipmentInstance;
class UEquipmentManagerComponent;

/**
 * Optional authority-side extension point for validating and reacting to runtime Add/Remove/Transfer operations
 * without coupling the equipment plugins to project inventory, pickup, or drop implementations.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class UEquipmentTransferHandler : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Transfer")
	[[nodiscard]] UE_API bool CanAddEquipment(UEquipmentManagerComponent* Manager, const FEquipmentAddParams& Params) const;

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Transfer")
	[[nodiscard]] UE_API bool CanRemoveEquipment(UEquipmentManagerComponent* Manager, FGameplayTag SlotTag, FGameplayTag Reason, AActor* Instigator) const;

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Transfer")
	UE_API void OnEquipmentAdded(UEquipmentManagerComponent* Manager, UEquipmentInstance* Instance, FGameplayTag SlotTag, AActor* Instigator);

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Transfer")
	UE_API void OnEquipmentRemoved(const FEquipmentSnapshotEntry& Snapshot, FGameplayTag Reason, AActor* Instigator);
};

#undef UE_API
