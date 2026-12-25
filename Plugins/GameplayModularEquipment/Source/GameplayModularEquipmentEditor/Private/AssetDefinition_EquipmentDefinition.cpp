#include "AssetDefinition_EquipmentDefinition.h"

#include "EquipmentDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_EquipmentDefinition)

#define LOCTEXT_NAMESPACE "AssetDefinition_EquipmentDefinition"

FText UAssetDefinition_EquipmentDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("AssetDefinition_EquipmentDefinition", "Equipment Definition");
}

FText UAssetDefinition_EquipmentDefinition::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("AssetDefinition_EquipmentDefinition_Description", "Defines an equipment item's allowed slots, wielding rules, and modular components.");
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentDefinition::GetAssetClass() const
{
	return UEquipmentDefinition::StaticClass();
}

#undef LOCTEXT_NAMESPACE
