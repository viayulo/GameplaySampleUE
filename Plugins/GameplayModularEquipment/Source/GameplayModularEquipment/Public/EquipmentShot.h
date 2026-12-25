#pragma once

#include "Containers/Array.h"
#include "Containers/EnumAsByte.h"
#include "EquipmentResourceTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Math/Vector.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentShot.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/** Geometry belongs to the action. It remains available on weapons without a dispersion profile. */
USTRUCT(BlueprintType)
struct FEquipmentShotSettings
{
	GENERATED_BODY()

	/** Socket or named scene component on the visual actor or pawn, when no matching muzzle is authored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace")
	FName MuzzleSocket{ TEXT("Muzzle") };

	/** Select the deepest matching muzzle in this host's execution partition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (Categories = "Equipment.Muzzle"))
	FGameplayTag MuzzleChannelTag;

	/** Minimum sweep radius. A larger projectile radius takes precedence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (ClampMin = "0", Units = "cm"))
	float ClearanceRadiusCm{ 0.0f };

	/** Use the safe anchor if the camera target is closer than this distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (ClampMin = "0", Units = "cm"))
	float MinConvergenceDistCm{ 5.0f };

	/** Maximum correction toward the target for an offset muzzle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (ClampMin = "0", ClampMax = "89"))
	float MaxDeflectionDegrees{ 45.0f };

	/** Camera trace distance in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (Units = "cm", ClampMin = "1"))
	float TraceRange{ 10000.0f };

	/** Collision channel for camera and hitscan traces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace")
	TEnumAsByte<ECollisionChannel> TraceChannel{ ECC_Visibility };
};

/** One authoritative count and settlement history per action host, including free and accurate shots. */
USTRUCT()
struct FEquipmentShotState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Sequence{};

	UPROPERTY()
	int32 UnkeyedSequence{};

	/** Highest processed attempt per recent source and activation. Zero closes the activation. */
	UPROPERTY()
	TArray<FEquipmentResourceOperation> ResolvedAttempts;

	UE_API bool RecordDecision(FEquipmentResourceOperation Through);
	[[nodiscard]] UE_API bool HasResolved(FEquipmentResourceOperation Operation) const;
};

/** Pending local executions are replayed in order over the latest authoritative baseline. */
struct FEquipmentShotPrediction
{
	struct FShot
	{
		FEquipmentResourceOperation Operation;
		double Time{};
		int32 UnkeyedSequence{};
	};

	TArray<FShot> Pending;
	double UnkeyedStart{ -1.0 };

	UE_API bool Predict(const FEquipmentShotState& Server, FEquipmentResourceOperation Operation, double Now);
	UE_API void Reject(FEquipmentResourceOperation Through);
	UE_API void Reconcile(const FEquipmentShotState& Server, double Now);
	[[nodiscard]] UE_API bool IsPending(const FShot& Shot, const FEquipmentShotState& Server, double Now) const;
	[[nodiscard]] UE_API int32 EffectiveSequence(const FEquipmentShotState& Server, double Now) const;
};

/** Only State is reflected. Client prediction and aim settings remain local across network updates. */
USTRUCT()
struct FEquipmentShotRuntime
{
	GENERATED_BODY()

	UPROPERTY()
	FEquipmentShotState State;

	FEquipmentShotPrediction Prediction;
	FEquipmentShotSettings PreviewSettings;
};

// Reflection copies the network baseline field by field. Never replace a client's pending queue.
template<>
struct TStructOpsTypeTraits<FEquipmentShotRuntime> : TStructOpsTypeTraitsBase2<FEquipmentShotRuntime>
{
	enum { WithCopy = false };
};

// CONTRACT: The effective projectile supplies its collision settings without a Mass dependency.
struct FEquipmentProjectileTraceParams
{
	float ProbeRadiusCm{ 0.0f };
	ECollisionChannel TraceChannel{ ECC_Visibility };
};

/** A single, non-consuming view of the next hitscan shot. No hit means the endpoint is at range. */
USTRUCT(BlueprintType)
struct [[nodiscard]] FEquipmentShotSolution
{
	GENERATED_BODY()

	/** True when an active shot provider resolved this shot, even on a miss. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	bool bValid{ false };

	/** Number of previously executed shots on this instance, independent of catch-up batches. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	int32 ShotSequence{ 0 };

	/** Effective half-angle in degrees. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	float SpreadAngle{ 0.0f };

	/** Display fraction between the resting and maximum cone. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	float NormalizedSpread{ 0.0f };

	/** Muzzle position, falling back to the camera when no muzzle was found. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	FVector Origin{ FVector::ZeroVector };

	/** Unit vector from the shot origin toward the target. Check muzzle obstruction before launching a projectile. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	FVector Direction{ FVector::ForwardVector };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	FVector SafeAnchor{ FVector::ZeroVector };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	float EffectiveSweepRadiusCm{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	TEnumAsByte<ECollisionChannel> EffectiveTraceChannel{ ECC_Visibility };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	bool bWasPulledBackFromObstruction{ false };

	/** First blocking point or the far end of the trace on a miss. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	FVector EndPoint{ FVector::ZeroVector };

	/** True when the configured socket or scene component was found. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	bool bHasMuzzle{ false };

	/** True when the muzzle cannot reach the point visible to the camera. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	bool bIsMuzzleObstructed{ false };

	/** Hitscan result. Check Blocking Hit before applying effects. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Shot")
	FHitResult Hit;
};

#undef UE_API
