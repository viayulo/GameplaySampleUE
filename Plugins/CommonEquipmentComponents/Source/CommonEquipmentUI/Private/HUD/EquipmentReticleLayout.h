#pragma once

#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"

namespace UE::Equipment::Reticle
{
	// Scalar values exposed to UI materials through ReticleDot.
	enum class EDot : uint8 { Hidden, Normal, Hostile, Friendly, Obstructed };

	// Reference pixels, scaled with the rest of the HUD.
	inline constexpr double DotDeadZoneRadius{ 2.0 };

	[[nodiscard]] inline bool IsInsideDotDeadZone(const double DistanceSquared, const double HudScale)
	{
		return DistanceSquared <= FMath::Square(DotDeadZoneRadius * HudScale);
	}

	/** A circular arc of up to 90 degrees, clockwise in screen space. */
	struct [[nodiscard]] FArc
	{
		FArc(float Radius, float StartDegrees, float SweepDegrees)
		{
			const FVector2f Right{ Radius, 0.f };
			Start = Right.GetRotated(StartDegrees);
			End = Right.GetRotated(StartDegrees + SweepDegrees);
			// Tangent lengths for a cubic approximation of the circular arc.
			const float K{ (4.f / 3.f) * FMath::Tan(FMath::DegreesToRadians(SweepDegrees * .25f)) };
			Control1 = Start + FVector2f{ -Start.Y, Start.X } * K;
			Control2 = End - FVector2f{ -End.Y, End.X } * K;
		}

		FVector2f Start;
		FVector2f Control1;
		FVector2f Control2;
		FVector2f End;
	};

	[[nodiscard]] inline FArc RingSegment(float Radius, int32 Quadrant)
	{
		constexpr float HalfGap{ 9.f };
		return { Radius, Quadrant * 90.f + HalfGap, 90.f - 2.f * HalfGap };
	}

	/** The reload sweep starts at twelve o'clock. Each cubic covers at most one quadrant. */
	[[nodiscard]] inline float ReloadSweep(float Progress, int32 Quadrant)
	{
		return FMath::Clamp(Progress * 360.f - Quadrant * 90.f, 0.f, 90.f);
	}

	[[nodiscard]] inline FArc AmmoFill(float Radius, float Fraction, float EndDegrees = 90.f)
	{
		const float Sweep{ 90.f * FMath::Clamp(Fraction, 0.f, 1.f) };
		return { Radius, EndDegrees - Sweep, Sweep };
	}

	[[nodiscard]] inline FVector2f AmmoDot(float Radius, int32 Index, int32 Capacity)
	{
		// Use the full magazine as the denominator so surviving dots don't slide when firing.
		const float T{ Capacity > 1 ? static_cast<float>(Index) / (Capacity - 1) : .5f };
		return FVector2f{ 0.f, Radius }.GetRotated(45.f - T * 90.f);
	}
}

struct [[nodiscard]] FEquipmentReticleLayout
{
	FEquipmentReticleLayout(const FEquipmentReticleStyle& Style, const FVector2f& Size,
		const float Spread, const float Pulse, const FVector2f& PredictedOffset, const bool bHasPrediction,
		const FEquipmentReticleFeedback& Feedback = {}, const bool bObstructed = false, const bool bShowAimMarks = true,
		const bool bShowReload = false)
		: Center{ Size * 0.5f }
		, Scale{ Size.Y / 1200.0f }
		, Gap{ (FMath::Lerp(Style.MinimumGap, Style.MaximumGap, Spread) + Style.ShotPulseAmount * Pulse) * Scale }
		, InnerGap{ FMath::Lerp(14.0f, 22.0f, Spread) * Scale }
		, AmmoDisplay{ bShowAimMarks ? Style.AmmoDisplay : EEquipmentReticleAmmoDisplay::None }
		, Dot{ Center }
		, DotTint{ Style.Tint }
	{
		using UE::Equipment::Reticle::EDot;
		// Preserve the equipped ammo display while aiming, even as the reload ring replaces the sights.
		if (bShowReload) return;
		const bool bShowShape{ bShowAimMarks && (!Style.bArmsOnlyWhenAiming || Feedback.bAiming) };
		const bool bRing{ Style.Shape == EEquipmentReticleShape::SplitRing };
		bDrawArms = bShowShape && !bRing;
		bDrawRing = bShowShape && bRing;
		bDrawDot = bShowAimMarks && !bRing && Style.DotMode != EEquipmentReticleDotMode::Hidden;

		if (!bShowAimMarks || Style.DotMode == EEquipmentReticleDotMode::Hidden) return;

		EDot Target{ EDot::Normal };
		if (Feedback.Target == EEquipmentReticleTarget::Hostile)
		{
			Target = EDot::Hostile;
			DotTint = Style.TargetTint;
		}
		else if (Feedback.Target == EEquipmentReticleTarget::Friendly)
		{
			Target = EDot::Friendly;
			DotTint = Style.FriendlyTint;
		}
		else if (bObstructed)
		{
			Target = EDot::Obstructed;
			DotTint = Style.ObstructedTint;
		}
		// Split rings share the targeting colors but keep the material's center dot hidden.
		if (bRing) return;
		DotState = Target;

		if (bHasPrediction && Style.DotMode == EEquipmentReticleDotMode::PredictedShot
			&& !UE::Equipment::Reticle::IsInsideDotDeadZone(PredictedOffset.SizeSquared(), Scale))
		{
			// Prediction is already expressed in widget units, unlike the reference-pixel style.
			Dot += PredictedOffset;
		}
	}

	FVector2f Center;
	float Scale;
	float Gap;
	float InnerGap;
	bool bDrawArms{};
	bool bDrawRing{};
	bool bDrawDot{};
	EEquipmentReticleAmmoDisplay AmmoDisplay;
	FVector2f Dot;
	FLinearColor DotTint;
	UE::Equipment::Reticle::EDot DotState{ UE::Equipment::Reticle::EDot::Hidden };
};
