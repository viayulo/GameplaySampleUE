#pragma once

#include "EquipmentActorInterface.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"

namespace UE::CommonEquipment::Visuals
{
	[[nodiscard]] inline FEquipmentActorPresentation Snapshot(const UEquipmentInstance& Item, FGameplayTag Point = {})
	{
		return { Item.GetInstanceSerialId(), Item.GetSlotTag(), Point };
	}

	[[nodiscard]] inline FEquipmentActorPresentation Snapshot(const FEquipmentGlobalContext& Context)
	{
		return Snapshot(Context.Instance, Context.ActiveWieldingPoint);
	}

	inline void SendEvent(AActor* Actor, const FEquipmentGlobalContext& Context, const FEquipmentEvent& Event)
	{
		auto Presentation{ Snapshot(Context) };
		// Event dispatch can run outside a lifecycle transition, including a targeted late binding.
		FEquipmentSlotStateSnapshot State;
		if (!Presentation.ActiveWieldingPoint.IsValid() && Context.Manager
			&& Context.Manager->GetEffectiveSlotState(Presentation.SlotTag, State)
			&& State.Instance.Get() == Context.Instance.GetRootInstance())
		{
			Presentation.ActiveWieldingPoint = State.ActiveWieldingPoint;
		}

		// Leave Instigator empty on the cosmetic copy. Payloads must contain presentation values only.
		FEquipmentEvent Visual;
		Visual.EventTag = Event.EventTag;
		Visual.Payload = Event.Payload;
		IEquipmentActorInterface::Execute_OnEquipmentEvent(Actor, Presentation, Visual);
	}
}
