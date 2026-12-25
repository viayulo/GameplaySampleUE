#pragma once

#include "GameplayTagContainer.h"
#include "Trigger/TriggerMode_SemiAuto.h"

#include "EquipmentTriggerTestTypes.generated.h"

USTRUCT(meta = (Hidden))
struct FTestTriggerMode_Cover : public FTriggerMode_SemiAuto
{
	GENERATED_BODY()

	FGameplayTagQuery CoverCondition;

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
	{
		return CoverCondition.Matches(Context.GetOwnerTags()) ? Super::OnPress(Context) : FEquipmentTriggerEvent::MakeBlocked();
	}
};
