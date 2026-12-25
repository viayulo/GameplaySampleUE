#pragma once

#include "EquipmentComponentSelector.h"
#include "EquipmentStateTreeTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionTypes.h"

#include "EquipmentStateTreeCondition_TriggerMode.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeCondition_TriggerModeInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter)
	FEquipmentComponentSelector TriggerSelector;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	int32 ExpectedModeIndex{};

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert{};
};

USTRUCT(meta = (DisplayName = "Equipment Trigger Mode", Category = "Equipment"))
struct UE_API FEquipmentStateTreeCondition_TriggerMode : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeCondition_TriggerModeInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
