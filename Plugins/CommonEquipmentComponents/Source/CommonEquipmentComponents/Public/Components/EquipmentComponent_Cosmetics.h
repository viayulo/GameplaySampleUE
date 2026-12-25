#pragma once

#include "EquipmentComponent.h"
#include "EquipmentTypes.h"
#include "UObject/PrimaryAssetId.h"

#include "EquipmentComponent_Cosmetics.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT(BlueprintType)
struct FComponentState_Cosmetics : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Cosmetics")
	FPrimaryAssetId SkinId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Cosmetics")
	FPrimaryAssetId CamoId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Cosmetics", meta = (ClampMin = "0", ClampMax = "1"))
	float Wear{ 0.0f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Cosmetics")
	int32 PatternSeed{ 0 };
};

USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Cosmetics"))
struct FEquipmentComponent_Cosmetics : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_Cosmetics)
	EQUIPMENT_COMPONENT_STATES(FComponentState_Cosmetics, void)
	[[nodiscard]] virtual EEquipmentStatePersistence GetStatePersistence() const override { return EEquipmentStatePersistence::Replicated; }

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cosmetics")
	bool bInheritParentCosmetics{ true };
};

#undef UE_API
