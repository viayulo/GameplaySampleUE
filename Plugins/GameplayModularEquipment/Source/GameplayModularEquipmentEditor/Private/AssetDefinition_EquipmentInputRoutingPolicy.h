#pragma once

#include "EquipmentDataAssetEditor.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPtr.h"

#include "AssetDefinition_EquipmentInputRoutingPolicy.generated.h"

struct FAssetData;

UCLASS()
class UAssetDefinition_EquipmentInputRoutingPolicy : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentInputRoutingPolicyFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentInputRoutingPolicyFactory();
};
