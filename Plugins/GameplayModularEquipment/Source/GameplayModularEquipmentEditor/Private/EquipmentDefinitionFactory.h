#pragma once

#include "EquipmentDataAssetEditor.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentDefinitionFactory.generated.h"

/**
 * Content Browser factory for creating new UEquipmentDefinition assets.
 */
UCLASS()
class UEquipmentDefinitionFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentDefinitionFactory();
};
