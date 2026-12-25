#pragma once

#include "Containers/Map.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/SubclassOf.h"
#include "Templates/Tuple.h"
#include "UObject/ObjectKey.h"

#include "EquipmentAnimLayerSubsystem.generated.h"

class UAnimInstance;

/** Shared across equipment managers in one world. Keys do not keep animation graphs alive. */
UCLASS()
class UEquipmentAnimLayerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Acquire(UAnimInstance& Graph, TSubclassOf<UAnimInstance> Layer);
	void Release(TObjectKey<UAnimInstance> Graph, TSubclassOf<UAnimInstance> Layer);

private:
	using FLayerKey = TPair<TObjectKey<UAnimInstance>, FObjectKey>;
	TMap<FLayerKey, int32> Owners;
};
