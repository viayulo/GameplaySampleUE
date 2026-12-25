#pragma once

#include "EquipmentLocalSystem.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerMode.h"

#include "EquipmentLocalSystemTestTypes.generated.h"

USTRUCT()
struct FTestEquipmentSignal : public FEquipmentSignalPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FName Label;
	UPROPERTY()
	double Count{};
	UPROPERTY()
	bool bHeld{};
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentLocalStep : public FEquipmentLocalSystem
{
	GENERATED_BODY()

	UPROPERTY()
	FName Label;

	UPROPERTY()
	int32 Occurrence{};

	virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const override
	{
		Out.Add({ FEquipmentComponent_TriggerMode::StaticStruct(), { NAME_None, Occurrence } });
		Out.Add({ FEquipmentComponent_TriggerMode::StaticStruct(), { NAME_None, 2 }, true });
	}

	virtual void Evaluate(FEquipmentLocalCall& Call) const override
	{
		if (Call.Inputs.Num() != 2 || !Call.Inputs[0].IsBound() || Call.Inputs[1].IsBound()) { return; }
		++Call.Scratch.Number;
		auto& Signal{ Call.Signals.AddDefaulted_GetRef() };
		Signal.SignalTag = EquipmentTags::Action_Reload;
		Signal.Target = Call.Inputs[0].Address;
		auto& Data{ Signal.Payload.InitializeAs<FTestEquipmentSignal>() };
		Data.Label = Label;
		Data.Count = Call.Scratch.Number;
		Data.bHeld = Call.Inputs[0].ReadModel.Get<FEquipmentTriggerReadModel>().bTriggerHeld;
	}
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentRateMode : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
	{
		Context.State.bTriggerHeld = true;
		Context.State.NextTriggerTime = Context.Now + Context.ScaleDuration(1.f);
		Context.State.LastTriggerTime = Context.TriggerRateMultiplier;
		return FEquipmentTriggerEvent::MakeComplete();
	}
};
