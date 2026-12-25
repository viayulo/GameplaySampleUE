#include "EquipmentLoadoutProvider.h"

#include "EquipmentManagerComponent.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentLoadoutProvider)

void UEquipmentLoadoutProvider::RequestLoadout(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback)
{
	static const FName K2RequestLoadoutName = GET_FUNCTION_NAME_CHECKED(UEquipmentLoadoutProvider, K2_RequestLoadout);
	if (GetClass()->IsFunctionImplementedInScript(K2RequestLoadoutName))
	{
		UEquipmentLoadoutProvider* Request{ CreateBlueprintRequest(Manager, MoveTemp(Callback)) };
		Request->K2_RequestLoadout(&Manager);
		return;
	}

	Callback.ExecuteIfBound(EEquipmentLoadoutResult::NotAvailable, FEquipmentLoadoutSnapshot());
}

UEquipmentLoadoutProvider* UEquipmentLoadoutProvider::CreateBlueprintRequest(
	UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback)
{
	CancelBlueprintRequest();
	// Self identifies the invocation even across latent nodes, without changing Blueprint pins.
	ActiveBlueprintRequest = NewObject<UEquipmentLoadoutProvider>(
		&Manager, GetClass(), NAME_None, RF_Transient, this, /*bCopyTransientsFromClassDefaults=*/true);
	ActiveBlueprintRequest->ActiveCallback = MoveTemp(Callback);
	return ActiveBlueprintRequest.Get();
}

void UEquipmentLoadoutProvider::CancelBlueprintRequest()
{
	if (ActiveBlueprintRequest)
	{
		ActiveBlueprintRequest->ActiveCallback.Unbind();
		ActiveBlueprintRequest = nullptr;
	}
}

void UEquipmentLoadoutProvider::FinishLoadoutRequest(const EEquipmentLoadoutResult Result, const FEquipmentLoadoutSnapshot& Snapshot)
{
	FOnEquipmentLoadoutResolved CallbackToInvoke{ MoveTemp(ActiveCallback) };
	ActiveCallback.Unbind();
	CallbackToInvoke.ExecuteIfBound(Result, Snapshot);
}
