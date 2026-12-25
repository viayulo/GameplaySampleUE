#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_Sound.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_Sound : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	UE_API virtual void ContributeDefaultSignals(FConstStructView Config, int32 Index, const FEquipmentLocalEvent& Event,
		TArray<FEquipmentLocalSignal>& Signals) const override;
	UE_API virtual void DeliverSignal(UEquipmentInstance& Item, const FEquipmentLocalEvent& Event,
		const FEquipmentLocalSignal& Signal) const override;
};

#undef UE_API
