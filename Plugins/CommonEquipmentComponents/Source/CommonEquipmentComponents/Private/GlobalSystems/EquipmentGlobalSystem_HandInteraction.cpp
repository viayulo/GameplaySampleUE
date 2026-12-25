#include "GlobalSystems/EquipmentGlobalSystem_HandInteraction.h"

#include "Components/EquipmentComponent_HandInteraction.h"
#include "EquipmentInstance.h"
#include "Hands/EquipmentHandInteractionComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_HandInteraction)

const UScriptStruct* UEquipmentGlobalSystem_HandInteraction::GetTargetComponentType() const
{
	return FEquipmentComponent_HandInteraction::StaticStruct();
}

void UEquipmentGlobalSystem_HandInteraction::Participate(const FEquipmentGlobalContext& Context, bool bActive)
{
	if (Context.Instance.GetParentInstance()) { return; }
	if (auto* Hands{ UEquipmentHandInteractionComponent::Find(Context.Instance) })
	{
		Hands->SetParticipating(Context.Instance, bActive);
	}
}

void UEquipmentGlobalSystem_HandInteraction::OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	Participate(Context, true);
}

void UEquipmentGlobalSystem_HandInteraction::OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	Participate(Context, true);
}

void UEquipmentGlobalSystem_HandInteraction::OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	Participate(Context, false);
}

void UEquipmentGlobalSystem_HandInteraction::OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	Participate(Context, false);
}
