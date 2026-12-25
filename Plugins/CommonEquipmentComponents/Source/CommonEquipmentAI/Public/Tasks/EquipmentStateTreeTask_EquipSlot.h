#pragma once

#include "EquipmentStateTreeTypes.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeTaskBase.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentStateTreeTask_EquipSlot.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeTask_EquipSlotInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag PreferredPoint;

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAIEquipAction Action{ EEquipmentAIEquipAction::Swap };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bWaitUntilReady{ true };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0"))
	float TimeoutSeconds{ 5.f };

	TWeakObjectPtr<UEquipmentManagerComponent> BoundManager;
	TWeakObjectPtr<UEquipmentInstance> ExpectedInstance;
	FGameplayTag BoundSlotTag;
	FGameplayTag BoundPreferredPoint;
	EEquipmentAIEquipAction BoundAction{};
	float Elapsed{};
};

USTRUCT(meta = (DisplayName = "Equip Slot", Category = "Equipment"))
struct UE_API FEquipmentStateTreeTask_EquipSlot : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeTask_EquipSlotInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	[[nodiscard]] virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	[[nodiscard]] virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
