#include "Recoil/EquipmentRecoilProfile.h"

#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Serialization/Archive.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentRecoilProfile)

void FEquipmentRecoilAxis::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading() && VariationDegrees_DEPRECATED >= 0.0f)
	{
		// Replace the inherited rifle yaw key as well as handling an initially empty pitch curve.
		VariationDegreesByShot.EditorCurveData.UpdateOrAddKey(0.0f, VariationDegrees_DEPRECATED);
		VariationDegrees_DEPRECATED = -1.0f;
	}
}

UEquipmentRecoilProfile::UEquipmentRecoilProfile()
{
	// Starting values based on ERP_SampleRifle_ADS.
	Pitch.BaseKickDegrees = 0.885f;
	Pitch.KickDuration = 0.085f;
	Pitch.KickProgress.EditorCurveData.AddKey(0.0f, 0.0f);
	Pitch.KickProgress.EditorCurveData.AddKey(0.20f, 0.16f);
	Pitch.KickProgress.EditorCurveData.AddKey(0.40f, 0.47f);
	Pitch.KickProgress.EditorCurveData.AddKey(0.60f, 0.73f);
	Pitch.KickProgress.EditorCurveData.AddKey(0.80f, 0.91f);
	Pitch.KickProgress.EditorCurveData.AddKey(1.0f, 1.0f);
	Pitch.StrengthByShot.EditorCurveData.AddKey(0.0f, 1.0f);
	Pitch.StrengthByShot.EditorCurveData.AddKey(1.0f, 0.41f);
	Pitch.StrengthByShot.EditorCurveData.AddKey(2.0f, 0.154f);
	Pitch.StrengthByShot.EditorCurveData.AddKey(18.0f, 0.145f);
	Pitch.StrengthByShot.EditorCurveData.AddKey(32.0f, 0.168f);

	Yaw.BaseKickDegrees = 0.086f;
	Yaw.VariationDegreesByShot.EditorCurveData.AddKey(0.0f, 0.078f);
	Yaw.KickDuration = 0.078f;
	Yaw.KickProgress.EditorCurveData.AddKey(0.0f, 0.0f);
	Yaw.KickProgress.EditorCurveData.AddKey(0.20f, 0.04f);
	Yaw.KickProgress.EditorCurveData.AddKey(0.40f, 0.16f);
	Yaw.KickProgress.EditorCurveData.AddKey(0.60f, 0.36f);
	Yaw.KickProgress.EditorCurveData.AddKey(0.80f, 0.64f);
	Yaw.KickProgress.EditorCurveData.AddKey(1.0f, 1.0f);

	const auto InitRifleVerticalRecovery = [](FEquipmentRecoilRecovery& Target)
	{
		Target.RecoveryRatio = 0.45f;
		Target.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 0.85f);
		Target.RecoveryRatioByShot.EditorCurveData.AddKey(2.0f, 0.85f);
		Target.RecoveryRatioByShot.EditorCurveData.AddKey(31.0f, 0.0f);
		Target.RecoverySpeed = 10.0f;
		Target.RecoveryDelay = 0.025f;
	};
	InitRifleVerticalRecovery(Recovery);
	InitRifleVerticalRecovery(VerticalRecovery);

	HorizontalRecovery.RecoveryRatio = 0.67f;
	HorizontalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 1.0f);
	HorizontalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(2.0f, 0.66f);
	HorizontalRecovery.RecoverySpeed = 6.65f;
	HorizontalRecovery.RecoveryDelay = 0.025f;

	bSeparateAxisRecovery = false;
	bEnableHorizontalCounterInput = false;
	PatternResetDelay = 0.40f;
}
