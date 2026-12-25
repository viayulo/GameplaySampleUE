#pragma once

#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentComponentSelector.generated.h"

UENUM(BlueprintType)
enum class EEquipmentSelectorScope : uint8
{
	DeclaringNode,
	ExecutionHost,
	EffectiveInPartition
};

USTRUCT()
struct FEquipmentComponentAddress
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NodeSerialId{};
	UPROPERTY()
	int32 ComponentIndex{ INDEX_NONE };

	[[nodiscard]] bool operator==(const FEquipmentComponentAddress&) const = default;
};

/** A name selects exactly one matching component, including derived types. Only an unnamed selector uses order. */
USTRUCT(BlueprintType)
struct FEquipmentComponentSelector
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Selection")
	FName ComponentId{ NAME_None };

	/** Zero-based position among compatible components when ComponentId is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Selection", meta = (ClampMin = "0"))
	int32 Occurrence{};

	/** Local preset inputs can bind against a mounted item's execution partition. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Selection")
	EEquipmentSelectorScope Scope{ EEquipmentSelectorScope::DeclaringNode };

	[[nodiscard]] bool IsValid() const { return !ComponentId.IsNone() || Occurrence >= 0; }
};
