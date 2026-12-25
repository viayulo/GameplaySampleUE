#include "EquipmentTransferHandler.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentTransferHandler)

bool UEquipmentTransferHandler::CanAddEquipment_Implementation(
	UEquipmentManagerComponent* Manager,
	const FEquipmentAddParams& Params) const
{
	return true;
}

bool UEquipmentTransferHandler::CanRemoveEquipment_Implementation(
	UEquipmentManagerComponent* Manager,
	const FGameplayTag SlotTag,
	const FGameplayTag Reason,
	AActor* Instigator) const
{
	return true;
}

void UEquipmentTransferHandler::OnEquipmentAdded_Implementation(
	UEquipmentManagerComponent* Manager,
	UEquipmentInstance* Instance,
	const FGameplayTag SlotTag,
	AActor* Instigator)
{
}

void UEquipmentTransferHandler::OnEquipmentRemoved_Implementation(
	const FEquipmentSnapshotEntry& Snapshot,
	const FGameplayTag Reason,
	AActor* Instigator)
{
}
