#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"

#include "RangeTeam.generated.h"

/** Range teams affect target identification only. */
UENUM(BlueprintType)
enum class ERangeTeam : uint8
{
	Operators,
	Targets
};
