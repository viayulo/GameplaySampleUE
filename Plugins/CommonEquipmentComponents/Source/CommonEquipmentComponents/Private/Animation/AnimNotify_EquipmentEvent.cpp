#include "Animation/AnimNotify_EquipmentEvent.h"

#include "Components/SkeletalMeshComponent.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNotify_EquipmentEvent)

void UAnimNotify_EquipmentEvent::Notify(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	if (!MeshComp || !EventTag.IsValid())
	{
		return;
	}

	const AActor* Owner = MeshComp->GetOwner();
	const UEquipmentManagerComponent* Manager = Owner
		? Owner->FindComponentByClass<UEquipmentManagerComponent>()
		: nullptr;
	if (!Manager)
	{
		return;
	}

	FEquipmentEvent Event;
	Event.EventTag = EventTag;
	Event.Instigator = MeshComp;

	for (const FEquipmentSlotConfig& Config : Manager->GetSlotConfigs())
	{
		FEquipmentSlotStateSnapshot Snap;
		if (!Manager->GetEffectiveSlotState(Config.SlotTag, Snap))
		{
			continue;
		}

		const bool bActiveTransitionOrWielded = Snap.ActivationState == EEquipmentSlotActivation::Equipping
			|| Snap.ActivationState == EEquipmentSlotActivation::Equipped
			|| Snap.ActivationState == EEquipmentSlotActivation::Unequipping;
		if (!bActiveTransitionOrWielded)
		{
			continue;
		}

		if (TargetWieldingPoint.IsValid() && Snap.ActiveWieldingPoint != TargetWieldingPoint)
		{
			continue;
		}

		if (UEquipmentInstance* Inst = Snap.Instance.Get())
		{
			Inst->BroadcastEquipmentEvent(Event);
		}
	}
}

FString UAnimNotify_EquipmentEvent::GetNotifyName_Implementation() const
{
	return EventTag.IsValid() ? EventTag.ToString() : TEXT("EquipmentEvent");
}
