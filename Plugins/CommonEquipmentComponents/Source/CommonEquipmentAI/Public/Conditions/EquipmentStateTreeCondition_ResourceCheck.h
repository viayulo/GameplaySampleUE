#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionTypes.h"

#include "EquipmentStateTreeCondition_ResourceCheck.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeCondition_ResourceCheckInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIResourceCheck Mode{ EEquipmentAIResourceCheck::HasAtLeastAmount };

	UPROPERTY(EditAnywhere, Category = Parameter)
	float Threshold{ 1.f };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert{};
};

USTRUCT(meta = (DisplayName = "Equipment Resource Check", Category = "Equipment"))
struct UE_API FEquipmentStateTreeCondition_ResourceCheck : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeCondition_ResourceCheckInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
