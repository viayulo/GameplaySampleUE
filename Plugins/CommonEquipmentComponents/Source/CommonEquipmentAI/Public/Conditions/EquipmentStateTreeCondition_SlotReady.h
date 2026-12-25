#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionTypes.h"

#include "EquipmentStateTreeCondition_SlotReady.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeCondition_SlotReadyInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float Tolerance{};

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag RequiredWieldingPoint;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert{};
};

USTRUCT(meta = (DisplayName = "Equipment Slot Ready", Category = "Equipment"))
struct UE_API FEquipmentStateTreeCondition_SlotReady : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeCondition_SlotReadyInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
