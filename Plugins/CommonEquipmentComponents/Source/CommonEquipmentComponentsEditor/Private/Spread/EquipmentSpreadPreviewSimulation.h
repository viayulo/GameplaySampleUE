#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Vector2D.h"

class UEquipmentSpreadProfile;

enum class EEquipmentSpreadPreviewPhase : uint8
{
	Idle,
	Firing,
	RecoveryDelay,
	Recovering,
	Settled
};

struct FEquipmentSpreadPreviewConfig
{
	float DistanceMeters{ 25.0f };
	int32 ShotCount{ 30 };
	float FireRateRPM{ 700.0f };
	int32 RandomSeed{ 1337 };
	bool bMoving{ false };
	bool bAiming{ false };
};

struct FEquipmentSpreadPreviewShot
{
	int32 ShotIndex{ 0 };
	int32 BurstIndex{ 0 };
	float FireTime{ 0.0f };
	float SpreadAngleDegrees{ 0.0f };
	FVector2D OffsetMeters{ FVector2D::ZeroVector };
	float RadiusMeters{ 0.0f };
};

struct FEquipmentSpreadPreviewSample
{
	float Time{ 0.0f };
	float SpreadAngleDegrees{ 0.0f };
	float BloomDegrees{ 0.0f };
	float ConeRadiusMeters{ 0.0f };
	EEquipmentSpreadPreviewPhase Phase{ EEquipmentSpreadPreviewPhase::Idle };
	int32 ShotsFired{ 0 };
};

struct FEquipmentSpreadPreviewResult
{
	FEquipmentSpreadPreviewConfig Config;
	TArray<FEquipmentSpreadPreviewShot> Shots;
	TArray<FEquipmentSpreadPreviewSample> Samples;
	float BurstEndTime{ 0.0f };
	float TotalDuration{ 0.0f };
	float EffectiveBaseAngleDegrees{ 0.0f };
	float EffectiveMaxAngleDegrees{ 0.0f };
	float PeakAngleDegrees{ 0.0f };
	float BaseConeRadiusMeters{ 0.0f };
	float MaxConeRadiusMeters{ 0.0f };
	float PeakConeRadiusMeters{ 0.0f };
	float MeanHitRadiusMeters{ 0.0f };
	float MaxHitRadiusMeters{ 0.0f };
	bool bInvalidBounds{ false };
	FEquipmentSpreadPreviewSample FinalSample;

	[[nodiscard]] bool HasSettled() const { return FinalSample.Phase == EEquipmentSpreadPreviewPhase::Settled; }
	[[nodiscard]] FEquipmentSpreadPreviewSample SampleAtTime(float TimeSeconds) const;
	[[nodiscard]] int32 CountShotsFiredAtTime(float TimeSeconds) const;
};

class FEquipmentSpreadPreviewSimulation final
{
public:
	static constexpr float MinDistanceMeters{ 1.0f };
	static constexpr float MaxDistanceMeters{ 150.0f };
	static constexpr int32 MinShotCount{ 1 };
	static constexpr int32 MaxShotCount{ 60 };
	static constexpr float MinFireRateRPM{ 30.0f };
	static constexpr float MaxFireRateRPM{ 1500.0f };

	[[nodiscard]] static float ConeRadiusMeters(float HalfAngleDegrees, float DistanceMeters);
	[[nodiscard]] static FVector2D ProjectDirectionToTargetMeters(const FVector& Direction, float DistanceMeters);
	[[nodiscard]] static FEquipmentSpreadPreviewResult Simulate(
		const UEquipmentSpreadProfile& Profile, const FEquipmentSpreadPreviewConfig& InConfig);
};
