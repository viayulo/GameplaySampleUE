#pragma once

#include "GameplayTagContainer.h"
#include "HUD/EquipmentReticleProvider.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "RangeHitMessage.generated.h"

class APawn;

/** Local notification after the server acknowledges a range hit. */
USTRUCT(BlueprintType)
struct FRangeHitMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Range")
	TObjectPtr<APawn> Shooter;

	UPROPERTY(BlueprintReadWrite, Category = "Range")
	bool bCritical{};

	static void Publish(APawn& Shooter, bool bCritical);
	[[nodiscard]] static TUniquePtr<FEquipmentHitSubscription> Listen(const APawn& Shooter,
		FGameplayTag Channel, FOnEquipmentHitConfirmed Callback);
};
