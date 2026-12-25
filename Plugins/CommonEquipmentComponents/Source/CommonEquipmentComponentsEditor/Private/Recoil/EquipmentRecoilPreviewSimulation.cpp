#include "Recoil/EquipmentRecoilPreviewSimulation.h"

#include "Math/RandomStream.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Recoil/EquipmentRecoilMotion.h"
#include "Recoil/EquipmentRecoilProfile.h"

namespace
{
	constexpr float SubstepDeltaSeconds{ 1.0f / 240.0f };
	constexpr float SampleIntervalSeconds{ 1.0f / 120.0f };
	constexpr double MaxPostBurstSeconds{ 30.0 };
	constexpr double CameraPitchMinDegrees{ -89.9 };
	constexpr double CameraPitchMaxDegrees{ 89.9 };
	constexpr double CameraYawMinDegrees{ 0.0 };
	constexpr double CameraYawMaxDegrees{ 359.999 };
	constexpr float MaxProjectionAngleDegrees{ 85.0f };

	struct FRecoilPreviewMotion
	{
		UE::Equipment::Recoil::FAxisMotion Pitch;
		UE::Equipment::Recoil::FAxisMotion Yaw;
		double PitchDegrees{ 0.0 };
		double YawDegrees{ 0.0 };

		void Kick(const UEquipmentRecoilProfile& Profile, int32 PatternIndex, FRandomStream* Stream)
		{
			const auto Sample = [Stream](const FEquipmentRecoilAxis::FShotKick& Kick)
			{
				return Kick.GetAngle(Stream && Kick.VariationDegrees > 0.0f
					? static_cast<float>(Stream->FRandRange(-1.0f, 1.0f)) : 0.0f);
			};
			const float PitchAngle{ Sample(Profile.Pitch.GetShotKick(PatternIndex)) };
			const float YawAngle{ Sample(Profile.Yaw.GetShotKick(PatternIndex)) };
			Pitch.Kick(PitchAngle, Profile.Pitch, Profile.GetVerticalRecovery(), PatternIndex);
			Yaw.Kick(YawAngle, Profile.Yaw, Profile.GetHorizontalRecovery(), PatternIndex);
		}

		void Advance(const UEquipmentRecoilProfile& Profile, float DeltaTime)
		{
			PitchDegrees += Pitch.Advance(Profile.Pitch, Profile.GetVerticalRecovery(), DeltaTime, 0.0f,
				PitchDegrees, CameraPitchMinDegrees, CameraPitchMaxDegrees);
			YawDegrees += Yaw.Advance(Profile.Yaw, Profile.GetHorizontalRecovery(), DeltaTime, 0.0f,
				YawDegrees, CameraYawMinDegrees, CameraYawMaxDegrees, Profile.bEnableHorizontalCounterInput);
			PitchDegrees = FMath::Clamp(PitchDegrees, CameraPitchMinDegrees, CameraPitchMaxDegrees);
		}

		[[nodiscard]] bool IsActive() const { return Pitch.IsActive() || Yaw.IsActive(); }
	};

	[[nodiscard]] FEquipmentRecoilPreviewConfig SanitizeConfig(const FEquipmentRecoilPreviewConfig& InConfig)
	{
		FEquipmentRecoilPreviewConfig Out{ InConfig };
		Out.DistanceMeters = FMath::Clamp(InConfig.DistanceMeters,
			FEquipmentRecoilPreviewSimulation::MinDistanceMeters,
			FEquipmentRecoilPreviewSimulation::MaxDistanceMeters);
		Out.ShotCount = FMath::Clamp(InConfig.ShotCount,
			FEquipmentRecoilPreviewSimulation::MinShotCount,
			FEquipmentRecoilPreviewSimulation::MaxShotCount);
		Out.FireRateRPM = FMath::Clamp(InConfig.FireRateRPM,
			FEquipmentRecoilPreviewSimulation::MinFireRateRPM,
			FEquipmentRecoilPreviewSimulation::MaxFireRateRPM);
		return Out;
	}

	[[nodiscard]] EEquipmentRecoilPreviewPhase ClassifyPhase(
		const bool bHasRemainingShots,
		const UE::Equipment::Recoil::FAxisMotion& Pitch,
		const UE::Equipment::Recoil::FAxisMotion& Yaw)
	{
		if (bHasRemainingShots)
		{
			return EEquipmentRecoilPreviewPhase::Firing;
		}
		if (Pitch.HasActiveImpulses() || Yaw.HasActiveImpulses())
		{
			return EEquipmentRecoilPreviewPhase::Kick;
		}
		if (Pitch.IsWaitingToReturn() || Yaw.IsWaitingToReturn())
		{
			return EEquipmentRecoilPreviewPhase::RecoveryDelay;
		}
		if (Pitch.IsActive() || Yaw.IsActive())
		{
			return EEquipmentRecoilPreviewPhase::Recovering;
		}
		return EEquipmentRecoilPreviewPhase::Settled;
	}
}

bool FEquipmentRecoilBurstDensity::Initialize(
	const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewResult& Pattern)
{
	*this = FEquipmentRecoilBurstDensity{};
	const auto Varies = [](const FEquipmentRecoilAxis::FShotKick& Kick)
	{
		return Kick.VariationDegrees > 0.0f && Kick.Strength != 0.0f;
	};
	// The last kick cannot affect any of the displayed impacts.
	for (int32 Index{ 0 }; Index + 1 < Pattern.Shots.Num(); ++Index)
	{
		const int32 PatternIndex{ Pattern.Shots[Index].PatternIndex };
		if (Varies(Profile.Pitch.GetShotKick(PatternIndex)) || Varies(Profile.Yaw.GetShotKick(PatternIndex)))
		{
			FirstVariableShot = Index + 1;
			ImpactsByShot.SetNum(Pattern.Shots.Num());
			for (int32 Shot{ FirstVariableShot }; Shot < ImpactsByShot.Num(); ++Shot)
			{
				ImpactsByShot[Shot].Reserve(MaxBursts);
			}
			return true;
		}
	}
	return false;
}

void FEquipmentRecoilBurstDensity::AddBurst(
	const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewResult& Pattern)
{
	check(NumBursts < MaxBursts && ImpactsByShot.Num() == Pattern.Shots.Num());
	FRandomStream Stream{ FirstSeed + NumBursts };
	FRecoilPreviewMotion Motion;
	const double Interval{ 60.0f / Pattern.Config.FireRateRPM };
	double Time{ 0.0 };
	// Use the same shot indices and 240 Hz integration as the visible path. Skip its timeline and recovery tail.
	for (int32 Index{ 1 }; Index < Pattern.Shots.Num(); ++Index)
	{
		Motion.Kick(Profile, Pattern.Shots[Index - 1].PatternIndex, &Stream);
		const double NextTime{ Index * Interval };
		while (Time + UE_KINDA_SMALL_NUMBER < NextTime && Motion.IsActive())
		{
			const double Step{ FMath::Min(static_cast<double>(SubstepDeltaSeconds), NextTime - Time) };
			Motion.Advance(Profile, static_cast<float>(Step));
			Time += Step;
		}
		if (!Motion.IsActive())
		{
			Time = NextTime;
		}
		if (Index >= FirstVariableShot)
		{
			const FVector2D Offset{ FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(
				static_cast<float>(Motion.YawDegrees), static_cast<float>(Motion.PitchDegrees), 1.0f) };
			ImpactsByShot[Index].Emplace(Offset);
			MinAtOneMeter = MinAtOneMeter.ComponentMin(Offset);
			MaxAtOneMeter = MaxAtOneMeter.ComponentMax(Offset);
		}
	}
	++NumBursts;
}

FVector2D FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(
	const float YawDegrees, const float PitchDegrees, const float DistanceMeters)
{
	const float SafeDistance{ FMath::Max(DistanceMeters, MinDistanceMeters) };
	const double SafePitch{ FMath::Clamp(static_cast<double>(PitchDegrees), -MaxProjectionAngleDegrees, MaxProjectionAngleDegrees) };
	const double SafeYaw{ FMath::Clamp(static_cast<double>(YawDegrees), -MaxProjectionAngleDegrees, MaxProjectionAngleDegrees) };
	const FVector Forward{ FRotator{ SafePitch, SafeYaw, 0.0 }.Vector() };
	const double ForwardX{ FMath::Max(Forward.X, static_cast<double>(UE_SMALL_NUMBER)) };
	const double RayScale{ static_cast<double>(SafeDistance) / ForwardX };
	return FVector2D{ Forward.Y * RayScale, Forward.Z * RayScale };
}

FEquipmentRecoilPreviewSample FEquipmentRecoilPreviewResult::SampleAtTime(const float TimeSeconds) const
{
	if (Samples.IsEmpty())
	{
		return FEquipmentRecoilPreviewSample{};
	}
	if (TimeSeconds <= Samples[0].Time)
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

	const FEquipmentRecoilPreviewSample& A{ Samples[Low] };
	const FEquipmentRecoilPreviewSample& B{ Samples[High] };
	const float Span{ B.Time - A.Time };
	const float Alpha{ Span > UE_SMALL_NUMBER ? FMath::Clamp((TimeSeconds - A.Time) / Span, 0.0f, 1.0f) : 0.0f };

	FEquipmentRecoilPreviewSample Out;
	Out.Time = TimeSeconds;
	Out.YawDegrees = FMath::Lerp(A.YawDegrees, B.YawDegrees, Alpha);
	Out.PitchDegrees = FMath::Lerp(A.PitchDegrees, B.PitchDegrees, Alpha);
	Out.OffsetMeters = FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(
		Out.YawDegrees, Out.PitchDegrees, Config.DistanceMeters);
	Out.Phase = A.Phase;
	Out.ShotsFired = CountShotsFiredAtTime(TimeSeconds);
	return Out;
}

int32 FEquipmentRecoilPreviewResult::CountShotsFiredAtTime(const float TimeSeconds) const
{
	int32 Count{ 0 };
	for (const FEquipmentRecoilPreviewShot& Shot : Shots)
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

FEquipmentRecoilPreviewResult FEquipmentRecoilPreviewSimulation::Simulate(
	const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewConfig& InConfig)
{
	FEquipmentRecoilPreviewResult Result;
	Result.Config = SanitizeConfig(InConfig);

	const int32 ShotCount{ Result.Config.ShotCount };
	const float ShotInterval{ 60.0f / Result.Config.FireRateRPM };
	const double LastFireTime{ (ShotCount - 1) * static_cast<double>(ShotInterval) };
	const double SimulationDeadline{ LastFireTime + MaxPostBurstSeconds };
	FRandomStream RandomStream{ Result.Config.RandomSeed };

	Result.Shots.Reserve(ShotCount);
	Result.Samples.Reserve(FMath::Max(512, FMath::CeilToInt32(LastFireTime / SampleIntervalSeconds) + ShotCount));

	FRecoilPreviewMotion Motion;
	double CurrentTime{ 0.0 };
	double LastShotTime{ -1.0 };
	double NextSampleTime{ 0.0 };
	int32 NextShotIndex{ 0 };
	int32 PatternIndex{ 0 };

	const auto RecordSample = [&](const EEquipmentRecoilPreviewPhase Phase, const bool bForce)
	{
		if (!bForce && CurrentTime + UE_KINDA_SMALL_NUMBER < NextSampleTime)
		{
			return;
		}
		if (!Result.Samples.IsEmpty() && FMath::IsNearlyEqual(Result.Samples.Last().Time, static_cast<float>(CurrentTime), UE_KINDA_SMALL_NUMBER))
		{
			FEquipmentRecoilPreviewSample& Back{ Result.Samples.Last() };
			Back.YawDegrees = static_cast<float>(Motion.YawDegrees);
			Back.PitchDegrees = static_cast<float>(Motion.PitchDegrees);
			Back.OffsetMeters = ProjectAnglesToTargetMeters(Back.YawDegrees, Back.PitchDegrees, Result.Config.DistanceMeters);
			Back.Phase = Phase;
			Back.ShotsFired = Result.Shots.Num();
			return;
		}

		FEquipmentRecoilPreviewSample Sample;
		Sample.Time = static_cast<float>(CurrentTime);
		Sample.YawDegrees = static_cast<float>(Motion.YawDegrees);
		Sample.PitchDegrees = static_cast<float>(Motion.PitchDegrees);
		Sample.OffsetMeters = ProjectAnglesToTargetMeters(Sample.YawDegrees, Sample.PitchDegrees, Result.Config.DistanceMeters);
		Sample.Phase = Phase;
		Sample.ShotsFired = Result.Shots.Num();
		Result.Samples.Add(Sample);
		NextSampleTime = CurrentTime + static_cast<double>(SampleIntervalSeconds);
	};

	const auto FireNextShot = [&]()
	{
		if (LastShotTime < 0.0 || CurrentTime - LastShotTime + UE_KINDA_SMALL_NUMBER >= static_cast<double>(Profile.PatternResetDelay))
		{
			PatternIndex = 0;
		}

		FEquipmentRecoilPreviewShot Shot;
		Shot.ShotIndex = NextShotIndex;
		Shot.PatternIndex = PatternIndex;
		Shot.FireTime = static_cast<float>(CurrentTime);
		Shot.YawDegrees = static_cast<float>(Motion.YawDegrees);
		Shot.PitchDegrees = static_cast<float>(Motion.PitchDegrees);
		Shot.OffsetMeters = ProjectAnglesToTargetMeters(Shot.YawDegrees, Shot.PitchDegrees, Result.Config.DistanceMeters);
		Result.Shots.Add(Shot);

		Motion.Kick(Profile, PatternIndex, Result.Config.bZeroVariation ? nullptr : &RandomStream);
		LastShotTime = CurrentTime;
		++PatternIndex;
		++NextShotIndex;

		RecordSample(ClassifyPhase(NextShotIndex < ShotCount, Motion.Pitch, Motion.Yaw), true);
	};

	RecordSample(EEquipmentRecoilPreviewPhase::Idle, true);

	// The safety limit bounds only the recovery tail, even at the slowest cadence.
	while (CurrentTime < SimulationDeadline)
	{
		while (NextShotIndex < ShotCount)
		{
			const double NextShotTime{ static_cast<double>(NextShotIndex) * static_cast<double>(ShotInterval) };
			if (CurrentTime + UE_KINDA_SMALL_NUMBER >= NextShotTime)
			{
				FireNextShot();
			}
			else
			{
				break;
			}
		}

		const bool bHasRemainingShots{ NextShotIndex < ShotCount };
		if (!bHasRemainingShots && !Motion.IsActive())
		{
			break;
		}

		double StepDelta{ static_cast<double>(SubstepDeltaSeconds) };
		if (bHasRemainingShots)
		{
			const double NextShotTime{ static_cast<double>(NextShotIndex) * static_cast<double>(ShotInterval) };
			const double TimeToNextShot{ NextShotTime - CurrentTime };
			if (TimeToNextShot > UE_KINDA_SMALL_NUMBER && TimeToNextShot < StepDelta)
			{
				StepDelta = TimeToNextShot;
			}
		}
		StepDelta = FMath::Min(StepDelta, SimulationDeadline - CurrentTime);

		const float DeltaFloat{ static_cast<float>(StepDelta) };
		Motion.Advance(Profile, DeltaFloat);
		CurrentTime += StepDelta;

		const bool bStillRemaining{ NextShotIndex < ShotCount };
		const bool bSettled{ !bStillRemaining && !Motion.IsActive() };
		RecordSample(ClassifyPhase(bStillRemaining, Motion.Pitch, Motion.Yaw), bSettled || CurrentTime >= SimulationDeadline);
		if (bSettled)
		{
			break;
		}
	}

	if (!Result.Shots.IsEmpty())
	{
		Result.BurstEndTime = Result.Shots.Last().FireTime;
		Result.MinOffsetMeters = Result.Shots[0].OffsetMeters;
		Result.MaxOffsetMeters = Result.Shots[0].OffsetMeters;
		Result.MinAnglesDegrees = FVector2D{ Result.Shots[0].YawDegrees, Result.Shots[0].PitchDegrees };
		Result.MaxAnglesDegrees = Result.MinAnglesDegrees;

		for (const FEquipmentRecoilPreviewShot& Shot : Result.Shots)
		{
			Result.MinOffsetMeters.X = FMath::Min(Result.MinOffsetMeters.X, Shot.OffsetMeters.X);
			Result.MinOffsetMeters.Y = FMath::Min(Result.MinOffsetMeters.Y, Shot.OffsetMeters.Y);
			Result.MaxOffsetMeters.X = FMath::Max(Result.MaxOffsetMeters.X, Shot.OffsetMeters.X);
			Result.MaxOffsetMeters.Y = FMath::Max(Result.MaxOffsetMeters.Y, Shot.OffsetMeters.Y);

			Result.MinAnglesDegrees.X = FMath::Min(Result.MinAnglesDegrees.X, static_cast<double>(Shot.YawDegrees));
			Result.MinAnglesDegrees.Y = FMath::Min(Result.MinAnglesDegrees.Y, static_cast<double>(Shot.PitchDegrees));
			Result.MaxAnglesDegrees.X = FMath::Max(Result.MaxAnglesDegrees.X, static_cast<double>(Shot.YawDegrees));
			Result.MaxAnglesDegrees.Y = FMath::Max(Result.MaxAnglesDegrees.Y, static_cast<double>(Shot.PitchDegrees));
		}
	}

	if (!Result.Samples.IsEmpty())
	{
		Result.TotalDuration = Result.Samples.Last().Time;
		Result.FinalSample = Result.Samples.Last();
	}

	return Result;
}
