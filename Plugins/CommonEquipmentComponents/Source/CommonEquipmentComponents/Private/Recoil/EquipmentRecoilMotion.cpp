#include "Recoil/EquipmentRecoilMotion.h"

#include "Containers/AllowShrinking.h"
#include "Math/UnrealMathUtility.h"
#include "Recoil/EquipmentRecoilProfile.h"

namespace UE::Equipment::Recoil
{
	void FAxisMotion::Kick(const float Angle, const FEquipmentRecoilAxis& Axis, const FEquipmentRecoilRecovery& Recovery, const int32 ShotIndex)
	{
		Impulses.Add({ Angle, Recovery.GetRecoveryRatio(ShotIndex), 0.0f });
		TimeToReturn = Axis.KickDuration + Recovery.RecoveryDelay;
		ReturnStart = 0.0f;
		ReturnElapsed = 0.0f;
	}

	float FAxisMotion::Advance(const FEquipmentRecoilAxis& Axis, const FEquipmentRecoilRecovery& Recovery, const float DeltaTime,
		const float Input, const double View, const double Min, const double Max, const bool bAllowCounterInput)
	{
		// Overlapping shots keep their individual curve phase, including shots batched on a slow frame.
		float KickDelta{ 0.0f };
		float RecoveryDelta{ 0.0f };
		const float Duration{ FMath::Max(Axis.KickDuration, UE_SMALL_NUMBER) };
		for (int32 Index{ Impulses.Num() - 1 }; Index >= 0; --Index)
		{
			FImpulse& Impulse{ Impulses[Index] };
			const float Before{ Axis.GetKickProgress(Impulse.Age / Duration) };
			Impulse.Age += DeltaTime;
			const float Delta{ Impulse.Angle * (Axis.GetKickProgress(Impulse.Age / Duration) - Before) };
			KickDelta += Delta;
			RecoveryDelta += Delta * Impulse.RecoveryRatio;
			if (Impulse.Age >= Duration)
			{
				Impulses.RemoveAtSwap(Index, 1, EAllowShrinking::No);
			}
		}

		// Only rotation that can actually reach the camera may pull the player back later.
		const double AfterInput{ View + Input };
		const double WithoutKick{ FMath::ClampAngle(AfterInput, Min, Max) };
		const double WithKick{ FMath::ClampAngle(AfterInput + KickDelta, Min, Max) };
		const float Applied{ static_cast<float>(FMath::FindDeltaAngleDegrees(WithoutKick, WithKick)) };
		// Share camera clipping proportionally across the impulses that contributed to this frame.
		if (KickDelta != 0.0f)
		{
			Recoverable += RecoveryDelta * FMath::Clamp(Applied / KickDelta, 0.0f, 1.0f);
		}
		if (bAllowCounterInput && Input * Recoverable < 0.0f)
		{
			// Opposing input is already in the controller delta. Consume only the outstanding return.
			Recoverable += FMath::Sign(Input) * FMath::Min(FMath::Abs(Input), FMath::Abs(Recoverable));
		}

		const float ReturnTime{ DeltaTime - TimeToReturn };
		TimeToReturn = FMath::Max(0.0f, -ReturnTime);
		if (ReturnTime <= 0.0f || Recoverable == 0.0f)
		{
			return Applied;
		}

		if (ReturnStart == 0.0f)
		{
			ReturnStart = Recoverable;
		}
		const float ReturnDuration{ FMath::Abs(ReturnStart) / FMath::Max(Recovery.RecoverySpeed, UE_SMALL_NUMBER) };
		const float Before{ Recovery.GetRecoveryProgress(ReturnElapsed / ReturnDuration) };
		ReturnElapsed += ReturnTime;
		const float Progress{ Recovery.GetRecoveryProgress(ReturnElapsed / ReturnDuration) };
		const float Step{ FMath::Abs(ReturnStart) * FMath::Max(0.0f, Progress - Before) };
		const float Returned{ Progress >= 1.0f ? Recoverable : FMath::Sign(Recoverable) * FMath::Min(Step, FMath::Abs(Recoverable)) };
		Recoverable -= Returned;
		return Applied - Returned;
	}
}
