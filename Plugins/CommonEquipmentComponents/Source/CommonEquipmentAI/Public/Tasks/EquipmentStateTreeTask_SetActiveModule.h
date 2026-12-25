#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTaskBase.h"

#include "EquipmentStateTreeTask_SetActiveModule.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_SetActiveModuleInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "AttachSlot"))
	TArray<FGameplayTag> ModuleSlotPath;
};

USTRUCT(meta = (DisplayName = "Set Active Equipment Module", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_SetActiveModule : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_SetActiveModuleInstanceData;

	FEquipmentStateTreeTask_SetActiveModule() { bShouldCallTick = false; }

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
