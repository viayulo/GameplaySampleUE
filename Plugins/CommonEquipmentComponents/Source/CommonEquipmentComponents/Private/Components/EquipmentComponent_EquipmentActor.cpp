#include "Components/EquipmentComponent_EquipmentActor.h"

#include "EquipmentActorInterface.h"
#include "GameFramework/Actor.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_EquipmentActor)

#if WITH_EDITOR
void FEquipmentComponent_EquipmentActor::ValidateComponent(
	const int32 ComponentIndex,
	FDataValidationContext& Context) const
{
	for (const auto& Target : ProvidedTargets)
	{
		if (!ActorClass || !Target.PointTag.IsValid() || !Target.RelativeOffset.IsValid())
		{
			Context.AddError(INVTEXT("An equipment actor provider needs a replicated actor class, valid point and valid offset."));
		}
	}
	if (ActorClass && !ActorClass->ImplementsInterface(UEquipmentActorInterface::StaticClass()))
	{
		Context.AddError(FText::Format(
			NSLOCTEXT(
				"CommonEquipmentComponents",
				"EquipmentActorMissingInterface",
				"Component[{0}] (EquipmentActor): ActorClass '{1}' must implement UEquipmentActorInterface."),
			FText::AsNumber(ComponentIndex),
			FText::FromString(GetNameSafe(ActorClass.Get()))));
	}
}
#endif
