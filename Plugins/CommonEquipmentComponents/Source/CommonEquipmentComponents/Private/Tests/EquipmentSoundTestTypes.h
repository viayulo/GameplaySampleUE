#pragma once

#include "EquipmentInstance.h"
#include "EquipmentLocalSystem.h"
#include "GlobalSystems/EquipmentGlobalSystem_Sound.h"

#include "EquipmentSoundTestTypes.generated.h"

/** Exercise production routing, but record the confirmed multicast instead of playing audio. */
UCLASS(Hidden)
class UEquipmentSoundRecordingSystem : public UEquipmentGlobalSystem_Sound
{
	GENERATED_BODY()

public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual int32 GetPriority() const override { return 100; }

	virtual void DeliverSignal(UEquipmentInstance& Item, const FEquipmentLocalEvent& Event,
		const FEquipmentLocalSignal& Signal) const override
	{
		if (Event.bFromAuthority)
		{
			Item.OnLocalSignal.Broadcast(Event, Signal);
			return;
		}
		Super::DeliverSignal(Item, Event, Signal);
	}
};
