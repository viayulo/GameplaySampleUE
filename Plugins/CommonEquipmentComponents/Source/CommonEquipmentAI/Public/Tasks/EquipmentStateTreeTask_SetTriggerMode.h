#pragma once

#include "EquipmentComponentSelector.h"
#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTaskBase.h"

#include "EquipmentStateTreeTask_SetTriggerMode.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_SetTriggerModeInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter)
	FEquipmentComponentSelector TriggerSelector;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bCycle{};

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	int32 TargetModeIndex{};
};

USTRUCT(meta = (DisplayName = "Set Equipment Trigger Mode", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_SetTriggerMode : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_SetTriggerModeInstanceData;

	FEquipmentStateTreeTask_SetTriggerMode() { bShouldCallTick = false; }

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
