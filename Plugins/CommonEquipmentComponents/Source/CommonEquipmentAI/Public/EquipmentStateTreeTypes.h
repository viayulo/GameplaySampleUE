#pragma once

#include "AITypes.h"
#include "Containers/Array.h"
#include "GameplayTagContainer.h"
#include "Math/Vector.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentStateTreeTypes.generated.h"

#define UE_API COMMONEQUIPMENTAI_API

class AActor;
class APawn;
class UEquipmentInstance;
class UEquipmentManagerComponent;

UENUM(BlueprintType)
enum class EEquipmentAITargetScope : uint8
{
	ActiveModule, SlotRoot, ExplicitModulePath
};

UENUM(BlueprintType)
enum class EEquipmentAITriggerPattern : uint8
{
	Hold, TapOnce, TapRepeat
};

UENUM(BlueprintType)
enum class EEquipmentAIInputConflictPolicy : uint8
{
	FailIfActive, ReplaceExisting
};

UENUM(BlueprintType)
enum class EEquipmentAIReloadDispatchMode : uint8
{
	InputRouting, NativeCoordinator
};

UENUM(BlueprintType)
enum class EEquipmentAIReloadJoinPolicy : uint8
{
	StartOrJoin, StartOnly, JoinOnly
};

UENUM(BlueprintType)
enum class EEquipmentAIEquipAction : uint8
{
	Equip, Swap, Unequip
};

UENUM(BlueprintType)
enum class EEquipmentAIResourceCheck : uint8
{
	HasAtLeastAmount, BelowOrEqualAmount, HasAtLeastRatio, BelowOrEqualRatio, IsEmpty, CanReload, IsReloading, ReloadBlocksTrigger, IsOverheated
};

USTRUCT()
struct UE_API FEquipmentAITarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	EEquipmentAITargetScope TargetScope{ EEquipmentAITargetScope::ActiveModule };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (EditCondition = "TargetScope == EEquipmentAITargetScope::ExplicitModulePath", Categories = "AttachSlot"))
	TArray<FGameplayTag> ModuleSlotPath;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bUseRootWeaponHost{};
};

USTRUCT()
struct UE_API FEquipmentAIAimInputs
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Input, meta = (Optional))
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FVector FocalPoint{ FAISystem::InvalidLocation };

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bUseTargetOffsetFocalPoint{};

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (EditCondition = "bUseTargetOffsetFocalPoint"))
	FVector TargetOffset{ FVector::ZeroVector };
};

#undef UE_API
