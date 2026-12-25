#pragma once

#include "GameplayTagContainer.h"
#include "Misc/EnumClassFlags.h"
#include "StructUtils/InstancedStruct.h"

#include "EquipmentTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/** Declares which state registries a component uses for persistence/snapshots. */
UENUM(BlueprintType)
enum class EEquipmentStatePersistence : uint8
{
	None,
	Replicated,
	Local,
	Both
};

/** Scope selector for querying component runtime state. */
UENUM(BlueprintType)
enum class EEquipmentStateScope : uint8
{
	Replicated,
	Local
};

/** Runtime activation lifecycle state of an equipment slot. */
UENUM(BlueprintType)
enum class EEquipmentSlotActivation : uint8
{
	Empty,
	Slotted,
	Equipping,
	Equipped,
	Unequipping
};

/** Logical input events routed to equipment global systems. */
UENUM(BlueprintType)
enum class EEquipmentInputEvent : uint8
{
	Pressed,
	Held,
	Released,
	Canceled
};

/** Network dispatch policy declared by a global system for an action input. */
UENUM(BlueprintType)
enum class EEquipmentInputNetPolicy : uint8
{
	LocalOnly,
	ServerOnly,
	Both
};

/** Declares how a global system participates in routed action input for a given ActionTag. */
UENUM(BlueprintType)
enum class EEquipmentActionInputRole : uint8
{
	/** Ignores this routed action input. */
	None,
	/** Exclusive consumer: the first Consumer in component order owns the action across all network roles. */
	Consumer,
	/** Passive observer: receives OnActionObserved without consuming the action or being suppressed by a Consumer. */
	Observer
};

/** Flags describing the origin and semantics of a lifecycle transition hook. */
UENUM(BlueprintType, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EEquipmentTransitionFlags : uint8
{
	None = 0 UMETA(Hidden),
	Predicted = 1 << 0,
	Rollback = 1 << 1,
	Synthesized = 1 << 2,
	Interrupted = 1 << 3,
	SkipTransition = 1 << 4
};
ENUM_CLASS_FLAGS(EEquipmentTransitionFlags);

/** Client readiness gate state for a replicated UEquipmentInstance. */
UENUM(BlueprintType)
enum class EEquipmentReadinessState : uint8
{
	WaitingForInstance,
	WaitingForDefinition,
	DefinitionLoadFailed,
	WaitingForStates,
	Ready
};

/** Local event payload dispatched through the UEquipmentInstance event bus. */
USTRUCT(BlueprintType)
struct FEquipmentEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment", meta = (Categories = "Equipment.Event"))
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment")
	FInstancedStruct Payload;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment")
	TWeakObjectPtr<UObject> Instigator;
};

/** First-class wielding and transition timing configuration on UEquipmentDefinition. */
USTRUCT(BlueprintType)
struct FEquipmentWieldingRule
{
	GENERATED_BODY()

	/** False for passive slot-only items such as armor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding")
	bool bWieldable{ true };

	/** Primary wielding point tag claimed first when equipping. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (EditCondition = "bWieldable", Categories = "Equipment.WieldingPoint"))
	FGameplayTag PreferredWieldingPoint;

	/** Ordered fallback wielding points (e.g. dual-wield off-hand). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (EditCondition = "bWieldable", Categories = "Equipment.WieldingPoint"))
	FGameplayTagContainer AlternateWieldingPoints;

	/** Extra points simultaneously claimed while wielded (e.g. a 2H rifle claiming Hand.OffHand). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (EditCondition = "bWieldable", Categories = "Equipment.WieldingPoint"))
	FGameplayTagContainer AdditionalOccupiedPoints;

	/** Logical point where the item is stowed while Slotted or Unequipping. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (Categories = "Equipment.HolsterPoint"))
	FGameplayTag HolsterPoint;

	/** Duration in seconds for the Equipping transition (>= 0). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0", Units = "s", EditCondition = "bWieldable"))
	float EquipDuration{ 0.0f };

	/** Duration in seconds for the Unequipping transition (>= 0). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Wielding", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0", Units = "s", EditCondition = "bWieldable"))
	float UnequipDuration{ 0.0f };

	/** Returns true if Point matches PreferredWieldingPoint or any entry in AlternateWieldingPoints. */
	[[nodiscard]] bool IsAllowedWieldingPoint(const FGameplayTag Point) const
	{
		if (!bWieldable || !Point.IsValid())
		{
			return false;
		}
		return Point == PreferredWieldingPoint || AlternateWieldingPoints.HasTagExact(Point);
	}
};

#undef UE_API
