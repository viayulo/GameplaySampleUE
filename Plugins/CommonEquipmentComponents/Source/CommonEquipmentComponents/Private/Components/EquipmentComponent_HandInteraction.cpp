#include "Components/EquipmentComponent_HandInteraction.h"

#if WITH_EDITOR
#include "Containers/Set.h"
#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_HandInteraction)

#if WITH_EDITOR
void FEquipmentComponent_HandInteraction::ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const
{
	if (HoldingModes.IsEmpty())
	{
		Context.AddError(INVTEXT("Equipment Hand Interaction requires at least one holding mode."));
	}
	TSet<FName> Names;
	TSet<EEquipmentHandUse> Uses;
	for (const auto& Mode : HoldingModes)
	{
		if (Mode.Name.IsNone() || Names.Contains(Mode.Name))
		{
			Context.AddError(INVTEXT("Holding modes require unique, nonempty names."));
		}
		if (Uses.Contains(Mode.HandUse))
		{
			Context.AddError(INVTEXT("Two holding modes with the same hand use would make the later mode unreachable."));
		}
		if (!FMath::IsFinite(Mode.EnterDuration) || Mode.EnterDuration < 0.f
			|| !Mode.LeftControl.AttachOffset.IsValid() || !Mode.RightControl.AttachOffset.IsValid())
		{
			Context.AddError(INVTEXT("Holding modes need a finite, nonnegative entry duration and valid attachment transforms."));
		}
		Names.Add(Mode.Name);
		Uses.Add(Mode.HandUse);
	}
}
#endif
