#include "Components/EquipmentComponent_Sound.h"

#include "Components/EquipmentComponent_Resource.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_Sound)

void FEquipmentLocalSystem_Sound::DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const
{
	Out.Add({ FEquipmentComponent_Sound::StaticStruct(), SoundSelector });
	if (bRequireItemBalance)
	{
		// Bind the gate even when its pool is missing, so a required balance fails closed.
		Out.Add({ FEquipmentComponent_Resource::StaticStruct(), ResourceSelector, true });
	}
}

void FEquipmentLocalSystem_Sound::Evaluate(FEquipmentLocalCall& Call) const
{
	if (Call.Inputs.IsEmpty() || !Call.Inputs[0].IsBound()) { return; }
	const auto* Pool{ bRequireItemBalance && Call.Inputs.Num() > 1
		? Call.Inputs[1].ReadModel.GetPtr<FEquipmentResourceReadModel>() : nullptr };
	const bool bMuted{ bSuppress || (bRequireItemBalance && (!Pool || !Pool->bHasItemBalance || Pool->Amount < MinimumAmount)) };
	for (int32 Index{ Call.Signals.Num() - 1 }; Index >= 0; --Index)
	{
		auto& Request{ Call.Signals[Index] };
		if (Request.SignalTag != EquipmentTags::Signal_Sound || Request.Target != Call.Inputs[0].Address) { continue; }
		if (bMuted) { Call.Signals.RemoveAt(Index, 1, EAllowShrinking::No); }
		else if (!VariantId.IsNone()) { Request.Payload.InitializeAs<FEquipmentSoundSignalPayload>().VariantId = VariantId; }
	}
}
