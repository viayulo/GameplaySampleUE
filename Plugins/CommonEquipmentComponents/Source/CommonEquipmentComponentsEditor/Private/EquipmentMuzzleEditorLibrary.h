#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "EquipmentMuzzleEditorLibrary.generated.h"

class UEquipmentDefinition;
class FDataValidationContext;

UCLASS()
class UEquipmentMuzzleEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void ValidateMuzzles(const UEquipmentDefinition& Definition, FDataValidationContext& Context);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Editor")
	[[nodiscard]] static bool BakeMuzzleTransformFromMesh(UEquipmentDefinition* Definition, int32 ComponentIndex);
};
