#pragma once

#include "Delegates/Delegate.h"
#include "EquipmentLoadoutTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentLoadoutProvider.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentManagerComponent;

DECLARE_DELEGATE_TwoParams(FOnEquipmentLoadoutResolved, EEquipmentLoadoutResult /*Result*/, const FEquipmentLoadoutSnapshot& /*Snapshot*/);

/**
 * Authority-only asynchronous loadout source (e.g. save game, backend profile, persistent inventory)
 * evaluated sequentially by UEquipmentManagerComponent::LoadoutProviders.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class UEquipmentLoadoutProvider : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Begins asynchronous resolution for Manager and invokes Callback exactly once with the outcome.
	 * Default C++ implementation forwards to Blueprint K2_RequestLoadout if implemented, else returns NotAvailable.
	 */
	UE_API virtual void RequestLoadout(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback);

protected:
	/** Create a request-scoped copy of the configured provider, including a separate Blueprint event frame. */
	[[nodiscard]] UE_API UEquipmentLoadoutProvider* CreateBlueprintRequest(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback);

	/** Runs on a fresh request instance. Complete that same instance with FinishLoadoutRequest. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Equipment|Loadout", meta = (DisplayName = "Request Loadout"))
	void K2_RequestLoadout(UEquipmentManagerComponent* Manager);

	/** Completes a pending Blueprint K2_RequestLoadout request. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Loadout")
	UE_API void FinishLoadoutRequest(EEquipmentLoadoutResult Result, const FEquipmentLoadoutSnapshot& Snapshot);

private:
	friend class UEquipmentManagerComponent;
	void CancelBlueprintRequest();

	/** The configured provider keeps the request alive until completion, timeout or cancellation. */
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UEquipmentLoadoutProvider> ActiveBlueprintRequest{ nullptr };

	/** Bound only on a request instance. Never reused by a later request. */
	FOnEquipmentLoadoutResolved ActiveCallback;
};

#undef UE_API
