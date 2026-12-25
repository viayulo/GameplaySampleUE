#pragma once

#include "EquipmentComponentSelector.h"
#include "EquipmentStateTreeTypes.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreeExecutionTypes.h"
#include "Templates/SharedPointer.h"

#include "EquipmentStateTreeEvaluator_SlotStatus.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

USTRUCT()
struct UE_API FEquipmentStateTreeEvaluator_SlotStatusInstanceData : public FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FEquipmentComponentSelector TriggerSelector;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Event"))
	FGameplayTagContainer ForwardedEventTags;

	UPROPERTY(EditAnywhere, Category = Output)
	TObjectPtr<UEquipmentInstance> SlotRoot;

	UPROPERTY(EditAnywhere, Category = Output)
	TObjectPtr<UEquipmentInstance> GrantingSource;

	UPROPERTY(EditAnywhere, Category = Output)
	TObjectPtr<UEquipmentInstance> ExecutionHost;

	UPROPERTY(EditAnywhere, Category = Output)
	bool bHasItem{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bIsEquipped{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bIsReadyForUse{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bHasResource{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bHasTrigger{};

	UPROPERTY(EditAnywhere, Category = Output, meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag ActiveWieldingPoint;

	UPROPERTY(EditAnywhere, Category = Output)
	float CurrentResource{};

	UPROPERTY(EditAnywhere, Category = Output)
	float MaxCapacity{};

	UPROPERTY(EditAnywhere, Category = Output)
	float NormalizedResource{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bInfiniteBalance{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bIsEmpty{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bCanReload{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bIsReloading{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bReloadBlocksTrigger{};

	UPROPERTY(EditAnywhere, Category = Output)
	bool bIsOverheated{};

	UPROPERTY(EditAnywhere, Category = Output)
	int32 ActiveTriggerModeIndex{ INDEX_NONE };

	TSharedPtr<struct FEquipmentAIEventBridge> Bridge;
};

USTRUCT(meta = (DisplayName = "Equipment Slot Status", Category = "Equipment"))
struct UE_API FEquipmentStateTreeEvaluator_SlotStatus : public FStateTreeEvaluatorCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEquipmentStateTreeEvaluator_SlotStatusInstanceData;

	[[nodiscard]] virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	[[nodiscard]] virtual bool Link(FStateTreeLinker& Linker) override;
	virtual void TreeStart(FStateTreeExecutionContext& Context) const override;
	virtual void Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void TreeStop(FStateTreeExecutionContext& Context) const override;

private:
	TStateTreeExternalDataHandle<APawn> PawnHandle;
};

#undef UE_API
