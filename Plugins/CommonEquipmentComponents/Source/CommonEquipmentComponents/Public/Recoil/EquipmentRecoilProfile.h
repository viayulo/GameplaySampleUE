#pragma once

#include "CoreTypes.h"
#include "Curves/CurveFloat.h"
#include "Curves/RichCurve.h"
#include "Engine/DataAsset.h"
#include "Math/UnrealMathUtility.h"
#include "UObject/ObjectMacros.h"
#include "UObject/StructOpsTypeTraits.h"

#include "EquipmentRecoilProfile.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class FArchive;

/** Automatic return tuning shared by both axes or assigned individually to vertical (pitch) and horizontal (yaw). */
USTRUCT(BlueprintType)
struct UE_API FEquipmentRecoilRecovery
{
	GENERATED_BODY()

	/** Fraction of each kick eligible for automatic return when Recovery Ratio By Shot is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery", meta = (ClampMin = "0", ClampMax = "1"))
	float RecoveryRatio{ 1.0f };

	/** X = consecutive shot index starting at 0. Y = fraction of this kick to recover, clamped to [0, 1]. Empty uses Recovery Ratio. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery")
	FRuntimeFloatCurve RecoveryRatioByShot;

	/** Average return speed. Duration equals the remaining recoverable angle divided by this speed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery", meta = (ClampMin = "0.001", Units = "deg/s"))
	float RecoverySpeed{ 10.0f };

	/** Additional wait after the axis reaches its latest peak. A new shot restarts the wait. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery", meta = (ClampMin = "0", Units = "s"))
	float RecoveryDelay{ 0.025f };

	/** Optional. X = normalized return time. Y = fraction returned, from 0 to 1. Empty gives constant speed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Recovery")
	FRuntimeFloatCurve RecoveryProgress;

	[[nodiscard]] float GetRecoveryRatio(int32 ShotIndex) const
	{
		const FRichCurve* const Curve{ RecoveryRatioByShot.GetRichCurveConst() };
		const float Ratio{ Curve->GetNumKeys() ? Curve->Eval(static_cast<float>(ShotIndex)) : RecoveryRatio };
		return FMath::Clamp(Ratio, 0.0f, 1.0f);
	}

	[[nodiscard]] float GetRecoveryProgress(float NormalizedTime) const
	{
		const float Alpha{ FMath::Clamp(NormalizedTime, 0.0f, 1.0f) };
		const FRichCurve* const Keys{ RecoveryProgress.GetRichCurveConst() };
		if (Alpha <= 0.0f || Alpha >= 1.0f || Keys->GetNumKeys() < 2)
		{
			return Alpha;
		}
		return FMath::Clamp(Keys->Eval(Alpha), 0.0f, 1.0f);
	}
};

/** Kick and shot-pattern settings for one camera axis. Positive pitch moves up and positive yaw moves right. */
USTRUCT(BlueprintType)
struct UE_API FEquipmentRecoilAxis
{
	GENERATED_BODY()

	/** Signed angle before the shot multiplier. On yaw this sets the directional bias. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Kick", meta = (Units = "deg"))
	float BaseKickDegrees{ 0.0f };

	/** X = consecutive shot index starting at 0. Y = deviation in degrees on either side of the base kick, before Strength By Shot. Empty or negative gives zero. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Kick")
	FRuntimeFloatCurve VariationDegreesByShot;

	/** Time from the shot to peak displacement. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Kick", meta = (ClampMin = "0.001", Units = "s"))
	float KickDuration{ 0.07f };

	/** X = elapsed fraction of kick duration. Y = fraction of the kick applied, from 0 to 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Kick")
	FRuntimeFloatCurve KickProgress;

	/** X = consecutive shot index starting at 0. Y = multiplier on base angle and variation. Empty uses 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pattern")
	FRuntimeFloatCurve StrengthByShot;

	/** Evaluate the curves once for both the sampled kick and its preview limits. */
	struct FShotKick
	{
		float BaseDegrees;
		float VariationDegrees;
		float Strength;

		[[nodiscard]] float GetAngle(float SignedSample) const
		{
			return (BaseDegrees + VariationDegrees * FMath::Clamp(SignedSample, -1.0f, 1.0f)) * Strength;
		}
	};

	[[nodiscard]] FShotKick GetShotKick(int32 ShotIndex) const
	{
		const float Index{ static_cast<float>(ShotIndex) };
		const FRichCurve* const Variation{ VariationDegreesByShot.GetRichCurveConst() };
		return { BaseKickDegrees, Variation->GetNumKeys() ? FMath::Max(0.0f, Variation->Eval(Index)) : 0.0f,
			StrengthByShot.GetRichCurveConst()->Eval(Index, 1.0f) };
	}

	/** The caller supplies one random sample in [-1, 1] per shot and axis. */
	[[nodiscard]] float GetShotAngle(int32 ShotIndex, float SignedSample) const
	{
		return GetShotKick(ShotIndex).GetAngle(SignedSample);
	}

	[[nodiscard]] float GetKickProgress(float NormalizedTime) const
	{
		const float Alpha{ FMath::Clamp(NormalizedTime, 0.0f, 1.0f) };
		const FRichCurve* const Keys{ KickProgress.GetRichCurveConst() };
		if (Alpha <= 0.0f || Alpha >= 1.0f || Keys->GetNumKeys() < 2)
		{
			return Alpha;
		}
		return FMath::Clamp(Keys->Eval(Alpha), 0.0f, 1.0f);
	}

	void PostSerialize(const FArchive& Ar);

private:
	/** Load-only. A negative sentinel distinguishes an absent legacy property from an explicit zero. */
	UPROPERTY()
	float VariationDegrees_DEPRECATED{ -1.0f };
};

template <>
struct TStructOpsTypeTraits<FEquipmentRecoilAxis> : TStructOpsTypeTraitsBase2<FEquipmentRecoilAxis>
{
	enum { WithPostSerialize = true };
};

/** Shared tuning for one equipment type. Keep shot counters and outstanding recoil on the firing instance. */
UCLASS(BlueprintType, Const, meta = (DisplayName = "Equipment Recoil Profile"))
class UE_API UEquipmentRecoilProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UEquipmentRecoilProfile();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil")
	FEquipmentRecoilAxis Pitch;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil")
	FEquipmentRecoilAxis Yaw;

	/** When disabled, vertical (pitch) and horizontal (yaw) share one Recovery block. Enable to tune each axis separately. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil|Recovery", meta = (DisplayName = "Separate Vertical and Horizontal Recovery"))
	bool bSeparateAxisRecovery{ false };

	/** Shared automatic return settings applied to both vertical (pitch) and horizontal (yaw) recoil. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil|Recovery",
		meta = (EditCondition = "!bSeparateAxisRecovery", EditConditionHides))
	FEquipmentRecoilRecovery Recovery;

	/** Automatic return settings for vertical (pitch) recoil when axis recovery is separated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil|Recovery",
		meta = (DisplayName = "Vertical Recovery (Pitch)", EditCondition = "bSeparateAxisRecovery", EditConditionHides))
	FEquipmentRecoilRecovery VerticalRecovery;

	/** Automatic return settings for horizontal (yaw) recoil when axis recovery is separated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil|Recovery",
		meta = (DisplayName = "Horizontal Recovery (Yaw)", EditCondition = "bSeparateAxisRecovery", EditConditionHides))
	FEquipmentRecoilRecovery HorizontalRecovery;

	/** Opposing horizontal look input reduces the remaining yaw recovery. Vertical counter-input is always active. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil", meta = (DisplayName = "Horizontal Counter-Input"))
	bool bEnableHorizontalCounterInput{ false };

	/** After this gap between successful shots, the next shot samples index 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recoil|Timing", meta = (ClampMin = "0", Units = "s"))
	float PatternResetDelay{ 0.40f };

	[[nodiscard]] const FEquipmentRecoilRecovery& GetVerticalRecovery() const
	{
		return bSeparateAxisRecovery ? VerticalRecovery : Recovery;
	}

	[[nodiscard]] const FEquipmentRecoilRecovery& GetHorizontalRecovery() const
	{
		return bSeparateAxisRecovery ? HorizontalRecovery : Recovery;
	}
};

#undef UE_API
