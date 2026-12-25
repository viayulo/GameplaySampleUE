#pragma once

#include "CoreTypes.h"
#include "Curves/CurveFloat.h"
#include "Engine/DataAsset.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentSpreadProfile.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

/** Designer tuning. All angles are cone half-angles. No per-player state lives on this asset. */
UCLASS(BlueprintType, Const, meta = (DisplayName = "Equipment Spread Profile"))
class UE_API UEquipmentSpreadProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UEquipmentSpreadProfile();

	/** Half-angle of a fully recovered stationary shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spread", meta = (Units = "deg", ClampMin = "0", ClampMax = "89"))
	float BaseSpreadAngle{ 0.0f };

	/** Maximum half-angle before movement and ADS scaling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spread", meta = (Units = "deg", ClampMin = "0", ClampMax = "89"))
	float MaxSpreadAngle{ 0.33f };

	/** Extra angular spread accumulated per successful shot at unit multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spread", meta = (Units = "deg", ClampMin = "0"))
	float SpreadPerShot{ 0.11f };

	/** X = zero-based shot in this burst. Y = multiplier on the increase after this shot. Empty uses 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spread")
	FRuntimeFloatCurve SpreadByShot;

	/** Wait after the last shot before spread begins to decrease. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery", meta = (Units = "s", ClampMin = "0"))
	float RecoveryDelay{ 0.10f };

	/** Time to return to the base angle after the delay. Zero gives instant recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery", meta = (Units = "s", ClampMin = "0"))
	float RecoveryDuration{ 0.25f };

	/** Normalized time to fraction recovered. Empty uses linear recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recovery")
	FRuntimeFloatCurve RecoveryProgress;

	/** Scale the current cone while the pawn has horizontal velocity. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Modifiers", meta = (ClampMin = "0"))
	float MovementMultiplier{ 1.5f };

	/** Scale the cone while the equipment Aiming Tag is present. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Modifiers", meta = (ClampMin = "0"))
	float ADSMultiplier{ 1.0f };
};

#undef UE_API
