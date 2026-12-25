#pragma once

#include "EquipmentCapabilities.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentStateTreeTypes.h"
#include "StateTreeTaskBase.h"
#include "Templates/Function.h"

#include "EquipmentAIStateTreeTestTypes.generated.h"

USTRUCT(meta = (Hidden))
struct FEquipmentAITestWait : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FEquipmentAITarget;
	FEquipmentAITestWait() { bShouldCallTick = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
};

USTRUCT(meta = (Hidden))
struct FEquipmentAITestInput : public FEquipmentComponent
{
	GENERATED_BODY()

	float Amount{ 2.f };
	float Capacity{ 4.f };
	bool bInfinite{};
	TFunction<void(EEquipmentInputEvent)> OnInput;
};

UCLASS()
class UEquipmentAITestSystem : public UEquipmentGlobalSystem, public IEquipmentResourceHandler
{
	GENERATED_BODY()

public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual const UScriptStruct* GetTargetComponentType() const override { return FEquipmentAITestInput::StaticStruct(); }
	virtual const IEquipmentResourceHandler* AsResourceHandler() const override { return this; }

	virtual bool MatchesResourceComponent(FConstStructView, FGameplayTag Id) const override { return !Id.IsValid(); }
	virtual bool QueryResourceInfo(const FEquipmentGlobalContext&, FConstStructView Component, FEquipmentResourceQuery& Out) const override
	{
		const auto& Pool{ Component.Get<FEquipmentAITestInput>() };
		Out.CurrentAmount = Pool.Amount;
		Out.MaxCapacity = Pool.Capacity;
		Out.bInfiniteBalance = Pool.bInfinite;
		Out.bCanReload = true;
		return true;
	}

	virtual EEquipmentActionInputRole GetActionInputRole(const FEquipmentGlobalContext&, FConstStructView, FGameplayTag, int32&) const override
	{
		return EEquipmentActionInputRole::Consumer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView, FGameplayTag) const override
	{
		return EEquipmentInputNetPolicy::Both;
	}

	virtual void OnActionInput(const FEquipmentGlobalContext&, FConstStructView Component, FGameplayTag, EEquipmentInputEvent Event) const override
	{
		const auto& Callback{ Component.Get<FEquipmentAITestInput>().OnInput };
		if (Callback) { Callback(Event); }
	}
};
