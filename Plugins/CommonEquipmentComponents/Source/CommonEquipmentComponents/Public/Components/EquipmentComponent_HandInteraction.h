#pragma once

#include "Containers/Array.h"
#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "Math/Transform.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentComponent_HandInteraction.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UAnimMontage;

UENUM(BlueprintType)
enum class EEquipmentHand : uint8
{
	Left,
	Right
};

UENUM(BlueprintType)
enum class EEquipmentControlHandPolicy : uint8
{
	FollowOwner,
	AlwaysLeft,
	AlwaysRight
};

/** Roles are relative to the item's control hand, including when that hand is temporarily free. */
UENUM(BlueprintType)
enum class EEquipmentHandUse : uint8
{
	TwoHanded,
	ControlOnly,
	SupportOnly,
	HandsFree
};

UENUM(BlueprintType)
enum class EEquipmentHandRole : uint8
{
	Free,
	Control,
	Support
};

USTRUCT(BlueprintType)
struct FEquipmentHoldingPose
{
	GENERATED_BODY()

	/** An empty point keeps the normal Equipment Actor point and offset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pose", meta = (Categories = "Equipment.WieldingPoint,Equipment.HolsterPoint"))
	FGameplayTag AttachPoint;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pose")
	FTransform AttachOffset{ FTransform::Identity };

	/** Optional cosmetic animation scaled to the mode's entry duration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pose")
	TObjectPtr<UAnimMontage> EnterMontage;
};

USTRUCT(BlueprintType)
struct FEquipmentHoldingCapabilities
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capabilities")
	bool bCanFire{ true };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capabilities")
	bool bCanReload{ true };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capabilities")
	bool bCanAim{ true };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capabilities")
	bool bCanSprint{ true };
};

USTRUCT(BlueprintType)
struct FEquipmentHoldingMode
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding")
	FName Name;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding")
	EEquipmentHandUse HandUse{ EEquipmentHandUse::TwoHanded };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding")
	FEquipmentHoldingCapabilities Capabilities;

	/** Time before hands become available when entering this mode or changing sides. Zero is instant. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding", meta = (ClampMin = "0", Units = "s"))
	float EnterDuration{};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding")
	FEquipmentHoldingPose LeftControl;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Holding")
	FEquipmentHoldingPose RightControl;

	[[nodiscard]] const FEquipmentHoldingPose& Pose(EEquipmentHand Control) const
	{
		return Control == EEquipmentHand::Left ? LeftControl : RightControl;
	}
};

/** Optional root item configuration. The first compatible mode wins, including on release. */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Hand Interaction"))
struct FEquipmentComponent_HandInteraction : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_HandInteraction)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hands")
	EEquipmentControlHandPolicy ControlHandPolicy{ EEquipmentControlHandPolicy::FollowOwner };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hands", meta = (TitleProperty = "Name"))
	TArray<FEquipmentHoldingMode> HoldingModes;

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif
};

#undef UE_API
