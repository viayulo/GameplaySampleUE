#include "Spread/EquipmentSpread.h"

#include "Components/EquipmentComponent_Spread.h"
#include "Curves/RichCurve.h"
#include "EquipmentShot.h"
#include "Math/RandomStream.h"
#include "Math/UnrealMathUtility.h"
#include "Spread/EquipmentSpreadProfile.h"

namespace UE::Equipment::Spread
{
	FComponentState_Spread Effective(const FComponentState_Spread& Server, const FEquipmentShotState& Executed,
		const FEquipmentShotPrediction& Prediction, const UEquipmentSpreadProfile& Profile, const double Now)
	{
		FComponentState_Spread Result{ Server };
		for (const auto& Shot : Prediction.Pending)
		{
			if (Prediction.IsPending(Shot, Executed, Now))
			{
				Advance(Result, Profile, FMath::Max(Shot.Time, Result.LastShotTime));
			}
		}
		return Result;
	}

	float RemainingRecoveryWeight(const FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile, const double Now)
	{
		if (State.LastShotTime < 0.0 || Now < State.LastShotTime)
		{
			return 0.0f;
		}
		const double Elapsed{ Now - State.LastShotTime - Profile.RecoveryDelay };
		if (Elapsed < 0.0)
		{
			return 1.0f;
		}
		if (Elapsed >= Profile.RecoveryDuration)
		{
			return 0.0f;
		}
		const float Alpha{ static_cast<float>(Elapsed / Profile.RecoveryDuration) };
		const FRichCurve* const Curve{ Profile.RecoveryProgress.GetRichCurveConst() };
		return 1.0f - (Curve->GetNumKeys() < 2 ? Alpha : FMath::Clamp(Curve->Eval(Alpha), 0.0f, 1.0f));
	}

	void Advance(FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile, const double Now)
	{
		const float Weight{ RemainingRecoveryWeight(State, Profile, Now) };
		if (Weight <= 0.0f)
		{
			State.BurstCount = 0;
		}
		const float Scale{ Profile.SpreadByShot.GetRichCurveConst()->Eval(static_cast<float>(State.BurstCount), 1.0f) };
		const float Range{ FMath::Max(0.0f, Profile.MaxSpreadAngle - Profile.BaseSpreadAngle) };
		State.Bloom = FMath::Clamp(State.Bloom * Weight + FMath::Max(Scale, 0.0f) * Profile.SpreadPerShot, 0.0f, Range);
		State.LastShotTime = Now;
		++State.BurstCount;
	}

	float Angle(const FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile,
		const double Now, const bool bMoving, const bool bAiming)
	{
		const float Movement{ bMoving ? Profile.MovementMultiplier : 1.0f };
		const float Aim{ bAiming ? Profile.ADSMultiplier : 1.0f };
		const float Current{ Profile.BaseSpreadAngle + State.Bloom * RemainingRecoveryWeight(State, Profile, Now) };
		return FMath::Clamp(Current * Movement * Aim, 0.0f, MaxHalfAngleDegrees);
	}

	FVector Direction(const FRotator& View, const int32 Seed, const int32 Sequence, const float HalfAngle)
	{
		// A random-access sample is stable across preview queries, frame rates and local/server execution.
		const uint32 Key{ static_cast<uint32>(Seed) + static_cast<uint32>(Sequence) * 0x9e3779b9u };
		const FRandomStream Random{ static_cast<int32>(Key ^ (Key >> 16)) };
		const float Radius{ FMath::Sqrt(Random.GetFraction()) * FMath::Tan(FMath::DegreesToRadians(HalfAngle)) };
		const float Phase{ Random.GetFraction() * 2.0f * UE_PI };
		const FVector Ray{ 1.0, Radius * FMath::Cos(Phase), Radius * FMath::Sin(Phase) };
		return View.RotateVector(Ray.GetSafeNormal());
	}
}
