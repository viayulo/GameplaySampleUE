#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTaskBase.h"
#include "Templates/SharedPointer.h"

#include "EquipmentStateTreeTask_PullTrigger.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_PullTriggerInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Input"))
	FGameplayTag InputTag;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAITriggerPattern Pattern{ EEquipmentAITriggerPattern::Hold };

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIInputConflictPolicy ConflictPolicy{ EEquipmentAIInputConflictPolicy::FailIfActive };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bRequireRouteMatchesTarget{ true };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bAllowMultiTargetRoute{};

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float MinBurstDuration{ 0.4f };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float MaxBurstDuration{ 0.8f };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float TapIntervalSeconds{ 0.2f };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bStopWhenEmpty{ true };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bFailIfRouteReplaced{ true };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bCancelOnAbort{ true };

	TSharedPtr<struct FEquipmentAITriggerPress> Press;
};

USTRUCT(meta = (DisplayName = "Pull Equipment Trigger", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_PullTrigger : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_PullTriggerInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	[[nodiscard]] virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
