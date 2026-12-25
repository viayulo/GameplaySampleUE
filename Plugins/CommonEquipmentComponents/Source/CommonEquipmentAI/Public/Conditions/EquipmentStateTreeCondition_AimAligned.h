#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionTypes.h"

#include "EquipmentStateTreeCondition_AimAligned.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeCondition_AimAlignedInstanceData : public FEquipmentAIAimInputs
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0", ClampMax = "180"))
	float MaxAngleDegrees{ 5.f };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bIgnorePitch{};

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert{};
};

USTRUCT(meta = (DisplayName = "Equipment Aim Aligned", Category = "Equipment"))
struct UE_API FEquipmentStateTreeCondition_AimAligned : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeCondition_AimAlignedInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
