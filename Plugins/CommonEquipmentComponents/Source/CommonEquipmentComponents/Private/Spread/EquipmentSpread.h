#pragma once

#include "CoreTypes.h"
#include "Spread/EquipmentSpreadMath.h"

class UEquipmentSpreadProfile;
struct FComponentState_Spread;
struct FEquipmentShotState;
struct FEquipmentShotPrediction;

namespace UE::Equipment::Spread
{
	[[nodiscard]] FComponentState_Spread Effective(const FComponentState_Spread& Server, const FEquipmentShotState& Executed,
		const FEquipmentShotPrediction& Prediction, const UEquipmentSpreadProfile& Profile, double Now);
}
