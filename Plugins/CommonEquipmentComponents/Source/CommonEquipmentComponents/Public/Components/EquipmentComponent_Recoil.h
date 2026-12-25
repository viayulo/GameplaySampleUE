#pragma once

#include "Delegates/IDelegateInstance.h"
#include "EquipmentComponent.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentComponent_Recoil.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentInstance;
class UEquipmentRecoilCameraModifier;
class UEquipmentRecoilProfile;

/** At most one active camera modifier for this partition's effective Recoil. */
USTRUCT()
struct FComponentLocalState_Recoil : public FEquipmentComponentState
{
	GENERATED_BODY()

private:
	friend class UEquipmentGlobalSystem_Recoil;

	bool bEquipped{};
	TWeakObjectPtr<UEquipmentInstance> Root;
	FDelegateHandle TreeHandle;
	TWeakObjectPtr<UEquipmentRecoilCameraModifier> Modifier;
};

/** Apply camera recoil to the local player's control rotation on every executed shot. */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Recoil"))
struct FEquipmentComponent_Recoil : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_Recoil)

	EQUIPMENT_COMPONENT_STATES(void, FComponentLocalState_Recoil)

	/** Optional tuning for both axes. Leave empty to use the built-in rifle profile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recoil")
	TObjectPtr<const UEquipmentRecoilProfile> Profile{ nullptr };
};

#undef UE_API
