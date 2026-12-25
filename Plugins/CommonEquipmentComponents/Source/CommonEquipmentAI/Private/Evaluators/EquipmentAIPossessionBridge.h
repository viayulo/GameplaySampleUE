#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"

#include "EquipmentAIPossessionBridge.generated.h"

class APawn;
class AController;
struct FEquipmentAIEventBridge;

/** Dynamic pawn delegate receiver. The evaluator owns this object and the reverse edge is weak. */
UCLASS(Transient)
class UEquipmentAIPossessionBridge final : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<FEquipmentAIEventBridge> Listener;

	UFUNCTION()
	void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
};
