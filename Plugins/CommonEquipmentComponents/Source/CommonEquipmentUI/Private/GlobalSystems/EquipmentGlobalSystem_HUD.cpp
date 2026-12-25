#include "GlobalSystems/EquipmentGlobalSystem_HUD.h"

#include "Components/EquipmentComponent_HUD.h"
#include "HUD/EquipmentHUDSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_HUD)

const UScriptStruct* UEquipmentGlobalSystem_HUD::GetTargetComponentType() const
{
	return FEquipmentComponent_HUD::StaticStruct();
}

void UEquipmentGlobalSystem_HUD::OnEquipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_HUD* Comp = ComponentData.GetPtr<FEquipmentComponent_HUD>();
	FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bIsEquipped = true;
	UEquipmentHUDSubsystem::Mount(Context.Instance, *Comp, *LocalState);
}

void UEquipmentGlobalSystem_HUD::OnEquipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_HUD* Comp = ComponentData.GetPtr<FEquipmentComponent_HUD>();
	FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bIsEquipped = true;
	UEquipmentHUDSubsystem::Mount(Context.Instance, *Comp, *LocalState);
}

void UEquipmentGlobalSystem_HUD::OnUnequipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!LocalState)
	{
		return;
	}

	LocalState->bIsEquipped = false;
	UEquipmentHUDSubsystem::Unmount(*LocalState);
}

void UEquipmentGlobalSystem_HUD::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!LocalState)
	{
		return;
	}

	LocalState->bIsEquipped = false;
	UEquipmentHUDSubsystem::Unmount(*LocalState);
}

void UEquipmentGlobalSystem_HUD::OnOwnerControllerChanged(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_HUD* Comp = ComponentData.GetPtr<FEquipmentComponent_HUD>();
	FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!Comp || !LocalState)
	{
		return;
	}

	UEquipmentHUDSubsystem::Unmount(*LocalState);
	if (LocalState->bIsEquipped)
	{
		UEquipmentHUDSubsystem::Mount(Context.Instance, *Comp, *LocalState);
	}
}
