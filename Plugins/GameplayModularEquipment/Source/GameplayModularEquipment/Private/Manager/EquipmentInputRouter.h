#pragma once

#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Array.h"
#include "EquipmentInputTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"

class UEquipmentInstance;
class UEquipmentManagerComponent;

/** Routes input against the manager's current occupancy, latched targets and outgoing RPC batch. */
struct FEquipmentInputRouter
{
	UEquipmentManagerComponent& Manager;
	FEquipmentManagerAccess::FInput Routing{ Manager };

	uint64 HandleRawInput(FGameplayTag InputTag, EEquipmentInputEvent Event);
	[[nodiscard]] uint64 TryBeginInputPress(FGameplayTag InputTag, const FEquipmentInputPressFilter& Filter);
	void HandleServerBatch(const TArray<FEquipmentNetInputEvent>& Events);
	void Tick();
	void CancelAll();
	void CancelLatchedRoutesForInstance(UEquipmentInstance* Instance);

private:
	[[nodiscard]] bool ResolveRoute(FGameplayTag InputTag, FEquipmentActiveInputRoute& Route);
	[[nodiscard]] uint64 DispatchPress(FGameplayTag InputTag, const FEquipmentInputPressFilter* Filter);
	void DispatchHeld(const FEquipmentActiveInputRoute& Route);
	[[nodiscard]] const FEquipmentInputRouteRule* ResolveRuleCached(FGameplayTag InputTag);
	[[nodiscard]] UEquipmentInstance* FindInstanceAtWieldingPoint(FGameplayTag WieldingPointTag) const;
	[[nodiscard]] FEquipmentLatchedInputTarget ResolvePressTarget(UEquipmentInstance& Instance, FGameplayTag ActionTag,
		FGameplayTag InputTag, bool bFromServerRpc);
	void DispatchInput(const FEquipmentLatchedInputTarget& Target, EEquipmentInputEvent InputEvent,
		bool bFromServerRpc = false, bool bAllowServerBatchQueue = true);
	void FlushPendingServerInputEvents();
};
