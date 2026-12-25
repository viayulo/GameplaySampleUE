#pragma once

#include "Animation/AnimInstance.h"
#include "Templates/SubclassOf.h"

#include "EquipmentAnimationTestTypes.generated.h"

/** Records engine layer calls without requiring a skeletal asset or compiled animation Blueprint. */
UCLASS(Transient, NotBlueprintable)
class UEquipmentTestLayerGraph : public UAnimInstance
{
	GENERATED_BODY()

public:
	int32 Links{};
	int32 Unlinks{};

	virtual void LinkAnimClassLayers(TSubclassOf<UAnimInstance> InClass) override { ++Links; }
	virtual void UnlinkAnimClassLayers(TSubclassOf<UAnimInstance> InClass) override { ++Unlinks; }
};
