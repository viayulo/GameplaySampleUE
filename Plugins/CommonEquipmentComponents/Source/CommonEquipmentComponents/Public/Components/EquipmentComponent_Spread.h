#pragma once

#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentComponent_Spread.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentSpreadProfile;

USTRUCT()
struct FComponentState_Spread : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Seed{ 0 };

	UPROPERTY()
	int32 BurstCount{ 0 };

	UPROPERTY()
	float Bloom{ 0.0f };

	UPROPERTY()
	double LastShotTime{ -1.0 };
};

USTRUCT()
struct FEquipmentSpreadReadModel : public FEquipmentLocalReadModel
{
	GENERATED_BODY()

	UPROPERTY()
	float Bloom{};
	UPROPERTY()
	int32 BurstCount{};
};

/** Optional angular dispersion. The action supplies the geometry and traces. */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Spread"))
struct FEquipmentComponent_Spread : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_Spread)

	EQUIPMENT_COMPONENT_STATES(FComponentState_Spread, void)

	[[nodiscard]] virtual const UScriptStruct* GetLocalReadModelType() const override { return FEquipmentSpreadReadModel::StaticStruct(); }
	[[nodiscard]] virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(
		FConstStructView Replicated, FConstStructView Local, double ServerTime) const override
	{
		TInstancedStruct<FEquipmentLocalReadModel> Result;
		if (const auto* State{ Replicated.GetPtr<FComponentState_Spread>() })
		{
			auto& Model{ Result.InitializeAs<FEquipmentSpreadReadModel>() };
			Model.Bloom = State->Bloom;
			Model.BurstCount = State->BurstCount;
		}
		return Result;
	}

	/** Empty uses the built-in rifle tuning. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Spread")
	TObjectPtr<const UEquipmentSpreadProfile> Profile{ nullptr };

	/** Checked on the pawn or its gameplay tag component. Empty disables the ADS modifier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Spread")
	FGameplayTag AimingTag;
};

#undef UE_API
