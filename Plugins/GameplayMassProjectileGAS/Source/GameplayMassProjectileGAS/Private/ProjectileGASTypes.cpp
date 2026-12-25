#include "ProjectileGASTypes.h"
#include "Curves/RichCurve.h"
#include "Math/UnrealMathUtility.h"

float FProjectileGASEffectConfigSharedFragment::EvaluateRadialFalloff(float LinearRatio) const
{
	const float ClampedRatio = FMath::Clamp(LinearRatio, 0.0f, 1.0f);
	if (const FRichCurve* Curve = RadialFalloff.GetRichCurveConst())
	{
		if (Curve->GetNumKeys() > 0)
		{
			return FMath::Clamp(Curve->Eval(ClampedRatio), 0.0f, 1.0f);
		}
	}
	return ClampedRatio;
}
