#pragma once

#include "Math/UnrealMathUtility.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"

#include <type_traits>

#include "EquipmentTriggerTypes.generated.h"

/** Base struct for trigger-mode-specific per-instance runtime state stored inside FEquipmentTriggerRuntimeState. */
USTRUCT(BlueprintType)
struct FEquipmentTriggerModeState
{
	GENERATED_BODY()
};

/** Common per-weapon runtime state shared across all trigger modes. */
USTRUCT(BlueprintType)
struct FEquipmentTriggerRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	double NextTriggerTime{ 0.0 };

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	double LastTriggerTime{ -1.0 };

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	double BufferedPressTime{ -1.0 };

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	bool bReleaseBuffered{ false };

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	bool bTriggerHeld{ false };

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	int32 ShotsThisActivation{ 0 };

	UPROPERTY(Transient, meta = (ExcludeBaseStruct))
	TInstancedStruct<FEquipmentTriggerModeState> ModeState;

	/** Preserves cadence anchor (NextTriggerTime / LastTriggerTime) while clearing mode state, buffers, and hold state. */
	void ResetForModeSwitch()
	{
		BufferedPressTime = -1.0;
		bReleaseBuffered = false;
		bTriggerHeld = false;
		ShotsThisActivation = 0;
		ModeState.Reset();
	}
};

/** Output event produced by an FEquipmentTriggerMode transition step. */
UENUM(BlueprintType)
enum class EEquipmentTriggerEventType : uint8
{
	None,
	Trigger,
	WaitUntil,
	WaitForRelease,
	ChargeReady,
	Blocked,
	Failed,
	Complete
};

/** Result of evaluating a trigger input or wait expiration on a trigger mode. */
USTRUCT(BlueprintType)
struct [[nodiscard("The event determines the next trigger action or wait.")]] FEquipmentTriggerEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	EEquipmentTriggerEventType Type{ EEquipmentTriggerEventType::None };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	double WaitUntilTime{ 0.0 };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	int32 ShotCount{ 1 };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	float NormalizedPower{ 1.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	bool bBypassCadence{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	FGameplayTag EventTag;

	static FEquipmentTriggerEvent MakeNone()
	{
		return FEquipmentTriggerEvent();
	}

	static FEquipmentTriggerEvent MakeTrigger(
		const int32 InShotCount = 1,
		const float InNormalizedPower = 1.0f,
		const bool bInBypassCadence = false,
		const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::Trigger;
		Out.ShotCount = FMath::Max(1, InShotCount);
		Out.NormalizedPower = FMath::Clamp(InNormalizedPower, 0.0f, 1.0f);
		Out.bBypassCadence = bInBypassCadence;
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeWaitUntil(
		const double InWaitUntilTime,
		const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::WaitUntil;
		Out.WaitUntilTime = InWaitUntilTime;
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeWaitForRelease(const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::WaitForRelease;
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeChargeReady(
		const FGameplayTag InEventTag = FGameplayTag(),
		const float InNormalizedPower = 1.0f)
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::ChargeReady;
		Out.NormalizedPower = FMath::Clamp(InNormalizedPower, 0.0f, 1.0f);
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeBlocked(const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::Blocked;
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeFailed(const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::Failed;
		Out.EventTag = InEventTag;
		return Out;
	}

	static FEquipmentTriggerEvent MakeComplete(const FGameplayTag InEventTag = FGameplayTag())
	{
		FEquipmentTriggerEvent Out;
		Out.Type = EEquipmentTriggerEventType::Complete;
		Out.EventTag = InEventTag;
		return Out;
	}
};

enum class EEquipmentTriggerStep : uint8 { Press, Release, Elapsed, Result, Cancel, ClearHeld };

/** Resolved inputs for one operation. No owner, ability or equipment references. */
struct FEquipmentTriggerInput
{
	EEquipmentTriggerStep Step{};
	double Now{};
	double Tolerance{};
	float TriggerRate{ 1.f };
	float ChargeRate{ 1.f };
	FGameplayTagContainer Tags;
	bool bSucceeded{};
};

struct [[nodiscard("Use the event and deadlines to advance the trigger.")]] FEquipmentTriggerOutput
{
	FEquipmentTriggerEvent Event;
	double PreviousDeadline{};
	double NextDeadline{};
};

/** Mutable context passed into immutable FEquipmentTriggerMode strategy methods. */
struct FEquipmentTriggerContext
{
	FEquipmentTriggerContext(
		FEquipmentTriggerRuntimeState& InState,
		const FStructView InModeState,
		const double InNow, float InTriggerRate = 1.0f, float InChargeRate = 1.0f,
		const FGameplayTagContainer& InOwnerTags = FGameplayTagContainer::EmptyContainer)
		: State(InState)
		, ModeState(InModeState)
		, Now(InNow)
		, TriggerRateMultiplier(FMath::Max(0.001f, InTriggerRate))
		, ChargeRateMultiplier(FMath::Max(0.001f, InChargeRate))
		, OwnerTags(InOwnerTags)
	{
	}

	FEquipmentTriggerRuntimeState& State;
	FStructView ModeState;
	double Now{ 0.0 };
	float TriggerRateMultiplier{ 1.0f };
	float ChargeRateMultiplier{ 1.0f };

	/** Wielder tags at dispatch. The snapshot belongs to this callback's context. */
	[[nodiscard]] const FGameplayTagContainer& GetOwnerTags() const { return OwnerTags; }

	[[nodiscard]] float ScaleRPM(float Base) const { return Base * TriggerRateMultiplier; }
	[[nodiscard]] float ScaleDuration(float Base) const { return Base / FMath::Max(0.001f, ChargeRateMultiplier); }

	template <typename T>
	[[nodiscard]] T* GetModeState() const
	{
		static_assert(std::is_base_of_v<FEquipmentTriggerModeState, T>, "T must derive from FEquipmentTriggerModeState.");
		return ModeState.IsValid() ? ModeState.GetPtr<T>() : nullptr;
	}

private:
	FGameplayTagContainer OwnerTags;
};
