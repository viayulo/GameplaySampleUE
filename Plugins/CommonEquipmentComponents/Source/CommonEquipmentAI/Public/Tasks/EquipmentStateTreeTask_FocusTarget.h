#pragma once

#include "AIController.h"
#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "Tasks/StateTreeAITask.h"
#include "Templates/SharedPointer.h"

#include "EquipmentStateTreeTask_FocusTarget.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_FocusTargetInstanceData : public FEquipmentAIAimInputs
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter)
	uint8 FocusPriority{ EAIFocusPriority::Gameplay };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bUpdateEveryTick{};

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bClearFocusOnExit{ true };

	TSharedPtr<struct FEquipmentAIFocusGuard> Guard;
};

USTRUCT(meta = (DisplayName = "Focus Equipment Target", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_FocusTarget : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_FocusTargetInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	[[nodiscard]] virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
	TStateTreeExternalDataHandle<AAIController> AIControllerHandle;
};

#undef UE_API
