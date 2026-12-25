#pragma once

#include "Components/EquipmentComponent_Cosmetics.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "StructUtils/StructView.h"

#include "EquipmentGlobalSystem_Cosmetics.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentInstance;

UCLASS(MinimalAPI, Hidden)
class UEquipmentGlobalSystem_Cosmetics : public UEquipmentGlobalSystem
{
	GENERATED_BODY()
public:
	[[nodiscard]] virtual const UScriptStruct* GetTargetComponentType() const override;
	virtual void OnReplicatedStateChanged(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Cosmetics")
	[[nodiscard]] static UE_API bool SetCosmetics(UEquipmentInstance* Node, const FComponentState_Cosmetics& Cosmetics);
	[[nodiscard]] static UE_API FComponentState_Cosmetics Resolve(const UEquipmentInstance& Node);
};

#undef UE_API
