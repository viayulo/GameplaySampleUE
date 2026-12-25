#pragma once

#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentComponent_Projectile.generated.h"

class UMassEntityConfigAsset;

UENUM(BlueprintType)
enum class EEquipmentProjectileObstructionPolicy : uint8
{
	PullBack,
	BlockTrigger
};

USTRUCT(BlueprintType)
struct FEquipmentComponent_Projectile : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UMassEntityConfigAsset> Config;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile", meta = (ClampMin = "1", ClampMax = "64"))
	uint8 PelletCount{ 1 };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile", meta = (ClampMin = "0", ClampMax = "90"))
	float PelletSpreadHalfAngleDeg{ 0.f };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	FGameplayTag GroupTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	EEquipmentProjectileObstructionPolicy ObstructionPolicy{ EEquipmentProjectileObstructionPolicy::PullBack };

	UPROPERTY(EditDefaultsOnly, Category = "Projectile", meta = (ClampMin = "0"))
	float MaxPoseOriginToleranceCm{ 50.f };

	UPROPERTY(EditDefaultsOnly, Category = "Projectile", meta = (ClampMin = "0", ClampMax = "180"))
	float MaxAimDirectionToleranceDeg{ 5.f };
};
