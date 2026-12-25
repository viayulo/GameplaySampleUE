#include "AssetDefinition_EquipmentLocalSystemPreset.h"

#include "EquipmentLocalSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_EquipmentLocalSystemPreset)

#define LOCTEXT_NAMESPACE "AssetDefinition_EquipmentLocalSystemPreset"

TSoftClassPtr<UObject> UAssetDefinition_EquipmentLocalSystemPreset::GetAssetClass() const
{
	return UEquipmentLocalSystemPreset::StaticClass();
}

FText UAssetDefinition_EquipmentLocalSystemPreset::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentLocalSystemPreset", "Equipment Local System Preset");
}

FText UAssetDefinition_EquipmentLocalSystemPreset::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentLocalSystemPresetDescription",
		"Orders Local systems for one or more equipment definitions. Each item keeps its own state.");
}

UEquipmentLocalSystemPresetFactory::UEquipmentLocalSystemPresetFactory()
{
	SupportedClass = UEquipmentLocalSystemPreset::StaticClass();
}

#undef LOCTEXT_NAMESPACE
