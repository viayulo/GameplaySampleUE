#pragma once

#include "EquipmentDataAssetEditor.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPtr.h"

#include "AssetDefinition_EquipmentLocalSystemPreset.generated.h"

struct FAssetData;

UCLASS()
class UAssetDefinition_EquipmentLocalSystemPreset : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;
};

UCLASS()
class UEquipmentLocalSystemPresetFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentLocalSystemPresetFactory();
};
