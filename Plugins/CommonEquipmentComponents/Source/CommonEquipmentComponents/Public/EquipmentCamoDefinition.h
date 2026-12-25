#pragma once

#include "Engine/DataAsset.h"
#include "Math/Color.h"
#include "UObject/PrimaryAssetId.h"

#include "EquipmentCamoDefinition.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

UCLASS(BlueprintType)
class UE_API UEquipmentCamoDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	[[nodiscard]] virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(TEXT("EquipmentCamo"), GetFName()); }

	UPROPERTY(EditDefaultsOnly, Category = "Camo")
	FLinearColor Tint{ FLinearColor::White };

	/** Materials using MF_EquipmentCamoLayer read six consecutive primitive data floats. */
	UPROPERTY(EditDefaultsOnly, Category = "Camo", meta = (ClampMin = "0"))
	int32 PrimitiveDataStart{ 0 };

	UPROPERTY(EditDefaultsOnly, Category = "Camo")
	bool bUseMaterialInstances{ false };
};

#undef UE_API
