#include "Spread/EquipmentSpreadProfile.h"

#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentSpreadProfile)

UEquipmentSpreadProfile::UEquipmentSpreadProfile()
{
	// Bloom applies to the next shot. Keep shots 1–2 centered, then taper to 0.0066° per shot.
	SpreadByShot.EditorCurveData.AddKey(0.0f, 0.0f);
	SpreadByShot.EditorCurveData.AddKey(1.0f, 1.0f);
	SpreadByShot.EditorCurveData.AddKey(2.0f, 1.0f);
	SpreadByShot.EditorCurveData.AddKey(3.0f, 0.06f);
}
