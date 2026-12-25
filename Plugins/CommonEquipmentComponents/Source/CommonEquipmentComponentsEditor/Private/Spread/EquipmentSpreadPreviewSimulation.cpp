#include "Spread/EquipmentSpreadPreviewSimulation.h"

#include "Components/EquipmentComponent_Spread.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Spread/EquipmentSpreadMath.h"
#include "Spread/EquipmentSpreadProfile.h"

namespace
{
	constexpr float SampleRateHz{ 120.0f };
	constexpr double MaxRecoveryTailSeconds{ 30.0 };
	constexpr double MinTailDurationSeconds{ 0.20 };

	[[nodiscard]] FEquipmentSpreadPreviewConfig SanitizeConfig(const FEquipmentSpreadPreviewConfig& InConfig)
	{
		FEquipmentSpreadPreviewConfig Out{ InConfig };
		Out.DistanceMeters = FMath::Clamp(InConfig.DistanceMeters,
			FEquipmentSpreadPreviewSimulation::MinDistanceMeters,
			FEquipmentSpreadPreviewSimulation::MaxDistanceMeters);
		Out.ShotCount = FMath::Clamp(InConfig.ShotCount,
			FEquipmentSpreadPreviewSimulation::MinShotCount,
			FEquipmentSpreadPreviewSimulation::MaxShotCount);
		Out.FireRateRPM = FMath::Clamp(InConfig.FireRateRPM,
			FEquipmentSpreadPreviewSimulation::MinFireRateRPM,
			FEquipmentSpreadPreviewSimulation::MaxFireRateRPM);
		Out.RandomSeed = FMath::Max(1, InConfig.RandomSeed);
		return Out;
	}

	[[nodiscard]] EEquipmentSpreadPreviewPhase ClassifyRecoveryPhase(
		const FComponentState_Spread& State,
		const UEquipmentSpreadProfile& Profile,
		const double TimeSeconds)
	{
		if (State.LastShotTime < 0.0 || State.Bloom <= UE_SMALL_NUMBER)
		{
			return EEquipmentSpreadPreviewPhase::Settled;
		}
		const double ElapsedSinceShot{ TimeSeconds - State.LastShotTime };
		if (ElapsedSinceShot + UE_KINDA_SMALL_NUMBER < static_cast<double>(Profile.RecoveryDelay))
		{
			return EEquipmentSpreadPreviewPhase::RecoveryDelay;
		}
		const float Weight{ UE::Equipment::Spread::RemainingRecoveryWeight(State, Profile, TimeSeconds) };
		return Weight > UE_SMALL_NUMBER
			? EEquipmentSpreadPreviewPhase::Recovering
			: EEquipmentSpreadPreviewPhase::Settled;
	}
}

float FEquipmentSpreadPreviewSimulation::ConeRadiusMeters(const float HalfAngleDegrees, const float DistanceMeters)
{
	const float SafeDistance{ FMath::Max(DistanceMeters, MinDistanceMeters) };
	const float SafeAngle{ FMath::Clamp(HalfAngleDegrees, 0.0f, UE::Equipment::Spread::MaxHalfAngleDegrees) };
	return SafeDistance * FMath::Tan(FMath::DegreesToRadians(SafeAngle));
}

FVector2D FEquipmentSpreadPreviewSimulation::ProjectDirectionToTargetMeters(
	const FVector& Direction, const float DistanceMeters)
{
	const float SafeDistance{ FMath::Max(DistanceMeters, MinDistanceMeters) };
	const double ForwardX{ FMath::Max(Direction.X, static_cast<double>(UE_SMALL_NUMBER)) };
	const double RayScale{ static_cast<double>(SafeDistance) / ForwardX };
	return FVector2D{ Direction.Y * RayScale, Direction.Z * RayScale };
}

FEquipmentSpreadPreviewSample FEquipmentSpreadPreviewResult::SampleAtTime(const float TimeSeconds) const
{
	if (Samples.IsEmpty())
	{
		return FEquipmentSpreadPreviewSample{};
	}
	// Equal times belong to the last sample at the boundary, including the first shot at zero.
	if (TimeSeconds < Samples[0].Time)
	{
		return Samples[0];
	}
	if (TimeSeconds >= Samples.Last().Time)
	{
		return Samples.Last();
	}

	int32 Low{ 0 };
	int32 High{ Samples.Num() - 1 };
	while (Low + 1 < High)
	{
		const int32 Mid{ (Low + High) / 2 };
		if (Samples[Mid].Time <= TimeSeconds)
		{
			Low = Mid;
		}
		else
		{
			High = Mid;
		}
	}

	const FEquipmentSpreadPreviewSample& A{ Samples[Low] };
	const FEquipmentSpreadPreviewSample& B{ Samples[High] };
	const float Span{ B.Time - A.Time };
	const float Alpha{ Span > UE_SMALL_NUMBER ? FMath::Clamp((TimeSeconds - A.Time) / Span, 0.0f, 1.0f) : 0.0f };

	FEquipmentSpreadPreviewSample Out;
	Out.Time = TimeSeconds;
	Out.SpreadAngleDegrees = FMath::Lerp(A.SpreadAngleDegrees, B.SpreadAngleDegrees, Alpha);
	Out.BloomDegrees = FMath::Lerp(A.BloomDegrees, B.BloomDegrees, Alpha);
	Out.ConeRadiusMeters = FEquipmentSpreadPreviewSimulation::ConeRadiusMeters(Out.SpreadAngleDegrees, Config.DistanceMeters);
	Out.Phase = A.Phase;
	Out.ShotsFired = CountShotsFiredAtTime(TimeSeconds);
	return Out;
}

int32 FEquipmentSpreadPreviewResult::CountShotsFiredAtTime(const float TimeSeconds) const
{
	int32 Count{ 0 };
	for (const FEquipmentSpreadPreviewShot& Shot : Shots)
	{
		if (Shot.FireTime <= TimeSeconds + UE_KINDA_SMALL_NUMBER)
		{
			++Count;
		}
		else
		{
			break;
		}
	}
	return Count;
}

FEquipmentSpreadPreviewResult FEquipmentSpreadPreviewSimulation::Simulate(
	const UEquipmentSpreadProfile& Profile, const FEquipmentSpreadPreviewConfig& InConfig)
{
	using namespace UE::Equipment::Spread;

	FEquipmentSpreadPreviewResult Result;
	Result.Config = SanitizeConfig(InConfig);
	Result.bInvalidBounds = Profile.BaseSpreadAngle > Profile.MaxSpreadAngle;

	const int32 ShotCount{ Result.Config.ShotCount };
	const double ShotInterval{ 60.0 / static_cast<double>(Result.Config.FireRateRPM) };
	const float MoveMult{ Result.Config.bMoving ? Profile.MovementMultiplier : 1.0f };
	const float AimMult{ Result.Config.bAiming ? Profile.ADSMultiplier : 1.0f };
	const float ModifierScale{ MoveMult * AimMult };

	Result.EffectiveBaseAngleDegrees = FMath::Clamp(Profile.BaseSpreadAngle * ModifierScale, 0.0f, MaxHalfAngleDegrees);
	Result.EffectiveMaxAngleDegrees = FMath::Clamp(FMath::Max(Profile.BaseSpreadAngle, Profile.MaxSpreadAngle) * ModifierScale, 0.0f, MaxHalfAngleDegrees);
	Result.PeakAngleDegrees = Result.EffectiveBaseAngleDegrees;
	Result.BaseConeRadiusMeters = ConeRadiusMeters(Result.EffectiveBaseAngleDegrees, Result.Config.DistanceMeters);
	Result.MaxConeRadiusMeters = ConeRadiusMeters(Result.EffectiveMaxAngleDegrees, Result.Config.DistanceMeters);

	FComponentState_Spread State;
	State.Seed = Result.Config.RandomSeed;

	Result.Shots.Reserve(ShotCount);
	Result.Samples.Reserve(512);

	const auto PushSample = [&](const double TimeSeconds, const EEquipmentSpreadPreviewPhase Phase, const int32 ShotsFired)
	{
		const float CurrentAngle{ Angle(State, Profile, TimeSeconds, Result.Config.bMoving, Result.Config.bAiming) };
		const float Weight{ RemainingRecoveryWeight(State, Profile, TimeSeconds) };
		Result.PeakAngleDegrees = FMath::Max(Result.PeakAngleDegrees, CurrentAngle);

		FEquipmentSpreadPreviewSample Sample;
		Sample.Time = static_cast<float>(TimeSeconds);
		Sample.SpreadAngleDegrees = CurrentAngle;
		Sample.BloomDegrees = State.Bloom * Weight;
		Sample.ConeRadiusMeters = ConeRadiusMeters(CurrentAngle, Result.Config.DistanceMeters);
		Sample.Phase = Phase;
		Sample.ShotsFired = ShotsFired;

		// Preserve instant-step transitions when two samples share the same timestamp (e.g. shot jump or 0s recovery)
		if (!Result.Samples.IsEmpty()
			&& FMath::IsNearlyEqual(Result.Samples.Last().Time, Sample.Time, UE_KINDA_SMALL_NUMBER)
			&& FMath::IsNearlyEqual(Result.Samples.Last().SpreadAngleDegrees, Sample.SpreadAngleDegrees, 1e-4f))
		{
			Result.Samples.Last() = Sample;
			return;
		}
		Result.Samples.Add(Sample);
	};

	PushSample(0.0, EEquipmentSpreadPreviewPhase::Idle, 0);

	for (int32 ShotIdx{ 0 }; ShotIdx < ShotCount; ++ShotIdx)
	{
		const double FireTime{ static_cast<double>(ShotIdx) * ShotInterval };
		if (ShotIdx > 0)
		{
			const double PrevTime{ static_cast<double>(ShotIdx - 1) * ShotInterval };
			const double DelayEnd{ PrevTime + static_cast<double>(Profile.RecoveryDelay) };
			const int32 Steps{ FMath::Max(1, FMath::CeilToInt32((FireTime - PrevTime) * static_cast<double>(SampleRateHz))) };
			bool bAddedDelayEdge{ false };

			for (int32 Step{ 1 }; Step <= Steps; ++Step)
			{
				const double SampleTime{ PrevTime + (FireTime - PrevTime) * (static_cast<double>(Step) / static_cast<double>(Steps)) };
				if (!bAddedDelayEdge && DelayEnd > PrevTime && DelayEnd < FireTime && SampleTime >= DelayEnd)
				{
					PushSample(FMath::Max(PrevTime, DelayEnd - 1e-4), EEquipmentSpreadPreviewPhase::RecoveryDelay, ShotIdx);
					PushSample(DelayEnd, ClassifyRecoveryPhase(State, Profile, DelayEnd), ShotIdx);
					bAddedDelayEdge = true;
				}
				PushSample(SampleTime, ClassifyRecoveryPhase(State, Profile, SampleTime), ShotIdx);
			}
		}

		// Runtime evaluates spread before advancing bloom on shot execution.
		const float PreShotWeight{ RemainingRecoveryWeight(State, Profile, FireTime) };
		const int32 EffectiveBurstIndex{ PreShotWeight <= 0.0f ? 0 : State.BurstCount };
		const float ShotAngle{ Angle(State, Profile, FireTime, Result.Config.bMoving, Result.Config.bAiming) };
		const FVector ShotDir{ ShotAngle > 0.0f
			? Direction(FRotator::ZeroRotator, State.Seed, ShotIdx, ShotAngle)
			: FVector::ForwardVector };
		const FVector2D OffsetMeters{ ProjectDirectionToTargetMeters(ShotDir, Result.Config.DistanceMeters) };

		FEquipmentSpreadPreviewShot Shot;
		Shot.ShotIndex = ShotIdx;
		Shot.BurstIndex = EffectiveBurstIndex;
		Shot.FireTime = static_cast<float>(FireTime);
		Shot.SpreadAngleDegrees = ShotAngle;
		Shot.OffsetMeters = OffsetMeters;
		Shot.RadiusMeters = static_cast<float>(OffsetMeters.Size());
		Result.Shots.Add(Shot);

		Advance(State, Profile, FireTime);
		PushSample(FireTime, ShotIdx + 1 < ShotCount ? EEquipmentSpreadPreviewPhase::Firing : ClassifyRecoveryPhase(State, Profile, FireTime), ShotIdx + 1);
	}

	// Keep the solver's timestamp. The float timestamps in the result are for playback only.
	const double BurstEnd{ State.LastShotTime };
	Result.BurstEndTime = static_cast<float>(BurstEnd);
	const double DelayEnd{ BurstEnd + Profile.RecoveryDelay };
	const double RecoverySeconds{ static_cast<double>(Profile.RecoveryDelay) + Profile.RecoveryDuration };
	const double TailDuration{ State.Bloom > UE_SMALL_NUMBER
		? FMath::Clamp(RecoverySeconds, MinTailDurationSeconds, MaxRecoveryTailSeconds)
		: MinTailDurationSeconds };
	const int32 TailSteps{ FMath::CeilToInt32(TailDuration * SampleRateHz) };
	bool bAddedTailDelayEdge{ false };

	for (int32 Step{ 1 }; Step <= TailSteps; ++Step)
	{
		const double SampleTime{ BurstEnd + TailDuration * (static_cast<double>(Step) / TailSteps) };
		if (!bAddedTailDelayEdge && State.Bloom > UE_SMALL_NUMBER && DelayEnd > BurstEnd && SampleTime >= DelayEnd)
		{
			PushSample(FMath::Max(BurstEnd, DelayEnd - 1e-4), EEquipmentSpreadPreviewPhase::RecoveryDelay, ShotCount);
			PushSample(DelayEnd, ClassifyRecoveryPhase(State, Profile, DelayEnd), ShotCount);
			bAddedTailDelayEdge = true;
		}
		// Avoid subtracting large absolute times to decide whether the final sample reached the endpoint.
		if (Step == TailSteps && TailDuration >= RecoverySeconds)
		{
			State.Bloom = 0.0f;
		}
		PushSample(SampleTime, ClassifyRecoveryPhase(State, Profile, SampleTime), ShotCount);
	}

	Result.PeakConeRadiusMeters = ConeRadiusMeters(Result.PeakAngleDegrees, Result.Config.DistanceMeters);

	double SumRadius{ 0.0 };
	float MaxRadius{ 0.0f };
	for (const FEquipmentSpreadPreviewShot& Shot : Result.Shots)
	{
		SumRadius += static_cast<double>(Shot.RadiusMeters);
		MaxRadius = FMath::Max(MaxRadius, Shot.RadiusMeters);
	}
	Result.MeanHitRadiusMeters = Result.Shots.IsEmpty() ? 0.0f : static_cast<float>(SumRadius / static_cast<double>(Result.Shots.Num()));
	Result.MaxHitRadiusMeters = MaxRadius;

	if (!Result.Samples.IsEmpty())
	{
		Result.TotalDuration = Result.Samples.Last().Time;
		Result.FinalSample = Result.Samples.Last();
	}

	return Result;
}
