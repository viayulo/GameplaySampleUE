#pragma once

#include "CoreTypes.h"
#include "Math/Color.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPtr.h"

#include "EquipmentReticleStyle.generated.h"

class UMaterialInterface;

/** Which reticle occupies the player's HUD while this equipment is active. */
UENUM(BlueprintType)
enum class EEquipmentReticleVisibility : uint8
{
	/** Use the HUD's idle widget until aiming. With no idle widget, keep the equipment reticle visible. */
	Automatic,
	/** Use the equipment reticle even at rest. */
	AlwaysVisible,
	/** At rest, show the HUD's idle widget or leave the view clear if none is assigned. */
	OnlyWhenAiming,
	/** Leave the HUD's idle widget in control even when aiming. */
	Hidden
};

UENUM(BlueprintType)
enum class EEquipmentReticleDotMode : uint8
{
	Hidden,
	FixedCenter,
	PredictedShot
};

UENUM(BlueprintType)
enum class EEquipmentReticleShape : uint8
{
	Crosshair,
	/** Four arcs separated at the cardinal axes. Target feedback colors the ring instead of a dot. */
	SplitRing
};

UENUM(BlueprintType)
enum class EEquipmentReticleAmmoDisplay : uint8
{
	None,
	/** A continuous quarter circle from the right to the bottom of the reticle. */
	LowerRightArc,
	/** One dot per loaded round, evenly spaced along the lower quarter circle. */
	BottomDots
};

/** Sizes use reference pixels at a 1200-pixel view height. The projected shot offset is already DPI-correct. */
USTRUCT(BlueprintType)
struct FEquipmentReticleStyle
{
	GENERATED_BODY()

	/** The HUD slot switches the whole reticle. Native hit markers are independent. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	EEquipmentReticleVisibility Visibility{ EEquipmentReticleVisibility::Automatic };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	EEquipmentReticleShape Shape{ EEquipmentReticleShape::Crosshair };

	/** Crosshair dot position and target feedback source. Split Ring keeps the center clear. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	EEquipmentReticleDotMode DotMode{ EEquipmentReticleDotMode::PredictedShot };

	/** Require aiming feedback to show the arms or ring. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	bool bArmsOnlyWhenAiming{ false };

	/** Optional UI material or instance. The native marks below also cover asynchronous loading. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** Inside gap of the arms or radius of the ring at rest. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float MinimumGap{ 34.0f };

	/** Inside radius at full spread, before the shot pulse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float MaximumGap{ 43.0f };

	/** Length of each of the four arms. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float ArmLength{ 21.0f };

	/** Width of the arms or ring and diameter of the inner markers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float ArmThickness{ 2.0f };

	/** Additional outward motion on a successful shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float ShotPulseAmount{ 2.0f };

	/** Seconds for the shot pulse to fade. Zero disables the pulse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0", Units = "s"))
	float ShotPulseDuration{ 0.025f };

	/** Fade time after a hit confirmation message. Zero disables the marker. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0", Units = "s"))
	float HitMarkerDuration{ 0.22f };

	/** Diameter of the center or predicted dot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0"))
	float CenterDotSize{ 2.0f };

	/** Draw four smaller markers inside the arms. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	bool bShowInnerIndicators{ true };

	/** Uses the HUD's selected resource pool. Reserve ammo is excluded. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	EEquipmentReticleAmmoDisplay AmmoDisplay{ EEquipmentReticleAmmoDisplay::None };

	/** Fixed distance from the aim center so spread and recoil never move the ammo readout. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (ClampMin = "0", EditCondition = "AmmoDisplay != EEquipmentReticleAmmoDisplay::None"))
	float AmmoRadius{ 72.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (EditCondition = "AmmoDisplay != EEquipmentReticleAmmoDisplay::None"))
	FLinearColor AmmoTint{ FLinearColor::White };

	/** Replace the aim marks with a progress ring for each active reload stage, even at the hip. Hidden still suppresses it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	bool bShowReloadReticle{ false };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle", meta = (EditCondition = "bShowReloadReticle"))
	FLinearColor ReloadTint{ 1.f, .28f, .035f, 1.f };

	/** Normal color of the arms and dot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor Tint{ FLinearColor::White };

	/** Dot color when cover blocks the muzzle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor ObstructedTint{ 1.0f, 0.18f, 0.03f, 1.0f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor TargetTint{ FLinearColor::Red };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor FriendlyTint{ FLinearColor::Green };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor CriticalHitTint{ 1.f, .55f, .03f, 1.f };

	/** Set alpha to zero to disable the native shadow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reticle")
	FLinearColor ShadowTint{ 0.075f, 0.075f, 0.075f, 0.8f };
};
