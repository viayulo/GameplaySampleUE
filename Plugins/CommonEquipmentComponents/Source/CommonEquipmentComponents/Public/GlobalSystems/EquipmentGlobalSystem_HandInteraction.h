#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_HandInteraction.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

/** Join the pawn's hand solver for the entire wielding lifetime, including equip and stow transitions. */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_HandInteraction : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;

private:
	static void Participate(const FEquipmentGlobalContext& Context, bool bActive);
};

#undef UE_API
