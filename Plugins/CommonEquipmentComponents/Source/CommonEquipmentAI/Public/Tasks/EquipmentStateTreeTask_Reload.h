#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTaskBase.h"
#include "Templates/SharedPointer.h"

#include "EquipmentStateTreeTask_Reload.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_ReloadInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	FEquipmentStateTreeTask_ReloadInstanceData();

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIReloadDispatchMode DispatchMode{ EEquipmentAIReloadDispatchMode::InputRouting };

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIReloadJoinPolicy JoinPolicy{ EEquipmentAIReloadJoinPolicy::StartOrJoin };

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIInputConflictPolicy ConflictPolicy{ EEquipmentAIInputConflictPolicy::FailIfActive };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Input"))
	FGameplayTag ReloadInputTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bAllowStowed{};

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float InteractiveStepDelaySeconds{ 0.25f };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0", ClampMax = "1"))
	float EarlyFinishFillRatio{ 1.f };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	int32 MaxInteractionRetriesPerEntry{ 2 };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float InteractiveRetryCooldownSeconds{ 0.15f };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float InteractiveWaitTimeoutSeconds{ 5.f };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInterruptOwnedReloadOnExit{};

	TSharedPtr<struct FEquipmentAIReloadRun> Run;
};

USTRUCT(meta = (DisplayName = "Reload Equipment", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_Reload : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_ReloadInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	[[nodiscard]] virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
