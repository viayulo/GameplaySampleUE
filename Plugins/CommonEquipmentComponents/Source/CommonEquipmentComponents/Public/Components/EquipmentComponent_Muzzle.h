#pragma once

#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "Math/Transform.h"
#include "UObject/NameTypes.h"

#include "EquipmentComponent_Muzzle.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Muzzle"))
struct FEquipmentComponent_Muzzle : public FEquipmentComponent
{
	GENERATED_BODY()

	[[nodiscard]] virtual bool RequiresGlobalSystem() const override { return false; }

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Muzzle", meta = (Categories = "Equipment.Muzzle"))
	FGameplayTag MuzzleChannelTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Muzzle")
	FName SocketName{ TEXT("Muzzle") };

	/** Socket transform in local mesh space, also available without loading any mesh on the server. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Muzzle")
	FTransform AuthoredRelativeTransform{ FTransform::Identity };
};

#undef UE_API
