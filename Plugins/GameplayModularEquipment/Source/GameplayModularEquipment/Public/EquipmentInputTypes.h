#pragma once

#include "EquipmentReloadTypes.h"

#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentInputTypes.generated.h"

class UEquipmentInstance;

UENUM(BlueprintType)
enum class EEquipmentModuleInputFilter : uint8
{
	AlwaysEligible,
	OnlyWhenActiveModule,
	OnlyWhenRootModuleActive
};

/** Maps a matched physical input rule to one equipped wielding point and logical equipment action tag. */
USTRUCT(BlueprintType)
struct FEquipmentInputRouteTarget
{
	GENERATED_BODY()

	/** Wielding point whose active Equipped/ready instance receives the routed action. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag WieldingPointTag;

	/** Logical action tag passed to global system OnActionInput (e.g. EquipmentAction.PrimaryUse). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input", meta = (Categories = "EquipmentAction"))
	FGameplayTag EquipmentActionTag;
};

/** Ordered routing rule matching a physical InputTag and current occupied wielding points. */
USTRUCT(BlueprintType)
struct FEquipmentInputRouteRule
{
	GENERATED_BODY()

	/** Static physical input tag emitted by the common input binder or AI. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input", meta = (Categories = "Input"))
	FGameplayTag InputTag;

	/** Query evaluated against currently occupied wielding points (empty matches always). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTagQuery OccupiedPointsQuery;

	/** Targets invoked when this rule wins. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	TArray<FEquipmentInputRouteTarget> Targets;

	/** If true, the manager enables conditional tick while this route is latched to emit Held events locally. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	bool bDispatchHeld{ false };
};

/** Synchronous acquisition constraints. Required identities must match the same target. */
struct FEquipmentInputPressFilter
{
	TWeakObjectPtr<UEquipmentInstance> RequiredRoot;
	TWeakObjectPtr<UEquipmentInstance> RequiredConsumer;
	bool bRequireSingleTarget{};
	bool bFailIfRouteActive{ true };
	bool bDisallowContextualReload{ true };
	/** Called once after replacement cancellation. Return false to veto the new press. */
	TFunction<bool()> OnBeforeDispatchPress;
};

struct FEquipmentInputRecipient
{
	TWeakObjectPtr<UEquipmentInstance> Instance;
	int32 ComponentIndex{ INDEX_NONE };
};

/** Single latched target captured on Pressed so Released/Canceled reach the exact same instance/action. */
struct FEquipmentLatchedInputTarget
{
	TWeakObjectPtr<UEquipmentInstance> RootInstance;
	FGameplayTag ActionTag;
	FEquipmentInputRecipient Consumer;
	FEquipmentReloadEntryKey ReloadEntry;
	FGameplayTag ReloadInteraction;
	FGameplayTag InputTag{};
	/** Local to this manager. Distinguishes replacement presses and repeated targets. */
	uint64 TargetId{};
	/** Only recipients that entered Pressed may receive Held or a terminal edge. */
	TArray<FEquipmentInputRecipient, TInlineAllocator<2>> Observers;
	bool bDispatchConsumer{};
	bool bForwardToServer{};
};

/** Active latched route for one physical InputTag on the local manager (and debug view). */
struct FEquipmentActiveInputRoute
{
	FGameplayTag InputTag;
	TArray<FEquipmentLatchedInputTarget> Targets;
	bool bDispatchHeld{ false };
	/** Local identity. A replacement press under the same tag always has a new id. */
	uint64 PressId{ 0 };
};

/** Reliable batched RPC payload for forwarding ServerOnly/Both action events from owning client to server. */
USTRUCT()
struct FEquipmentNetInputEvent
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UEquipmentInstance> Instance{ nullptr };

	UPROPERTY()
	FGameplayTag ActionTag;

	UPROPERTY()
	EEquipmentInputEvent Event{ EEquipmentInputEvent::Pressed };

	/** Distinguishes physical bindings that target the same logical action. */
	UPROPERTY()
	FGameplayTag InputTag{};
};
