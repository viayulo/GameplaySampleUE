#pragma once

#include "EquipmentDataAssetEditor.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPtr.h"

#include "AssetDefinition_EquipmentDefinition.generated.h"

struct FAssetData;

/**
 * Content Browser asset definition for UEquipmentDefinition assets,
 * placing them under the dedicated "Equipment" asset category.
 */
UCLASS()
class UAssetDefinition_EquipmentDefinition : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

protected:
	//~ Begin UAssetDefinition Interface
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	//~ End UAssetDefinition Interface
};
