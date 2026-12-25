#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_HUD.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

/**
 * Stateless global system mounting Reticle and optional ResourceBar widgets into the local player's
 * UEquipmentHUDSubsystem while equipped, and notifying mounted ViewModels on dual-wield changes.
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_HUD : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;

	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
};

#undef UE_API
