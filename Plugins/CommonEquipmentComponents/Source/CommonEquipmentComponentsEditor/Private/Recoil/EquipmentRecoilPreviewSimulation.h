#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Vector2D.h"

class UEquipmentRecoilProfile;

enum class EEquipmentRecoilPreviewPhase : uint8
{
	Idle,
	Firing,
	Kick,
	RecoveryDelay,
	Recovering,
	Settled
};

struct FEquipmentRecoilPreviewConfig
{
	float DistanceMeters{ 10.0f };
	int32 ShotCount{ 30 };
	float FireRateRPM{ 700.0f };
	int32 RandomSeed{ 1337 };
	bool bZeroVariation{ false };
};

struct FEquipmentRecoilPreviewShot
{
	int32 ShotIndex{ 0 };
	int32 PatternIndex{ 0 };
	float FireTime{ 0.0f };
	float YawDegrees{ 0.0f };
	float PitchDegrees{ 0.0f };
	FVector2D OffsetMeters{ FVector2D::ZeroVector };
};

struct FEquipmentRecoilPreviewSample
{
	float Time{ 0.0f };
	float YawDegrees{ 0.0f };
	float PitchDegrees{ 0.0f };
	FVector2D OffsetMeters{ FVector2D::ZeroVector };
	EEquipmentRecoilPreviewPhase Phase{ EEquipmentRecoilPreviewPhase::Idle };
	int32 ShotsFired{ 0 };
};

struct FEquipmentRecoilPreviewResult
{
	FEquipmentRecoilPreviewConfig Config;
	TArray<FEquipmentRecoilPreviewShot> Shots;
	TArray<FEquipmentRecoilPreviewSample> Samples;
	float BurstEndTime{ 0.0f };
	float TotalDuration{ 0.0f };
	FVector2D MinOffsetMeters{ FVector2D::ZeroVector };
	FVector2D MaxOffsetMeters{ FVector2D::ZeroVector };
	FVector2D MinAnglesDegrees{ FVector2D::ZeroVector };
	FVector2D MaxAnglesDegrees{ FVector2D::ZeroVector };
	FEquipmentRecoilPreviewSample FinalSample;

	[[nodiscard]] FEquipmentRecoilPreviewSample SampleAtTime(float TimeSeconds) const;
	[[nodiscard]] int32 CountShotsFiredAtTime(float TimeSeconds) const;
	[[nodiscard]] bool HasSettled() const { return FinalSample.Phase == EEquipmentRecoilPreviewPhase::Settled; }
	[[nodiscard]] FVector2D GetGroupSizeMeters() const { return MaxOffsetMeters - MinOffsetMeters; }
	[[nodiscard]] FVector2D GetGroupSizeDegrees() const { return MaxAnglesDegrees - MinAnglesDegrees; }
};

/** Independent of the preview's seed and Mean toggle. Grouping by shot lets playback reveal just the fired prefix. */
struct FEquipmentRecoilBurstDensity
{
	static constexpr int32 MaxBursts{ 4096 };
	static constexpr int32 FirstSeed{ 1337 };
	int32 NumBursts{ 0 };
	int32 FirstVariableShot{ INDEX_NONE };
	TArray<TArray<FVector2f>> ImpactsByShot;
	// Target offsets scale linearly with distance, so zoom and distance changes can reuse every impact.
	FVector2D MinAtOneMeter{ FVector2D::ZeroVector };
	FVector2D MaxAtOneMeter{ FVector2D::ZeroVector };

	[[nodiscard]] bool Initialize(const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewResult& Pattern);
	void AddBurst(const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewResult& Pattern);
};

class FEquipmentRecoilPreviewSimulation final
{
public:
	static constexpr float MinDistanceMeters{ 1.0f };
	static constexpr float MaxDistanceMeters{ 150.0f };
	static constexpr int32 MinShotCount{ 1 };
	static constexpr int32 MaxShotCount{ 60 };
	static constexpr float MinFireRateRPM{ 30.0f };
	static constexpr float MaxFireRateRPM{ 1500.0f };

	[[nodiscard]] static FVector2D ProjectAnglesToTargetMeters(float YawDegrees, float PitchDegrees, float DistanceMeters);
	[[nodiscard]] static FEquipmentRecoilPreviewResult Simulate(
		const UEquipmentRecoilProfile& Profile, const FEquipmentRecoilPreviewConfig& InConfig);
};
