#pragma once

#include "EquipmentGlobalContext.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentCapabilities.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"
#include "UObject/Object.h"

#include "EquipmentGlobalSystem.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class AActor;
class UEquipmentDefinition;
class FDataValidationContext;
struct FEquipmentGlobalDebugContext;
struct FEquipmentLocalEvent;
struct FEquipmentLocalSignal;

/**
 * Stateless Global integration bound by the equipment manager for one component type.
 * Executed on its class default object. Never pass a Global context to a component or a Local system.
 * On non-authority machines, lifecycle hooks must be idempotent and reversible to support prediction rollback.
 */
UCLASS(MinimalAPI, Abstract, Const)
class UEquipmentGlobalSystem : public UObject
{
	GENERATED_BODY()

protected:
	/** Reacquire a typed binding after an engine callback. Remote peers can change only local state. */
	[[nodiscard]] static UE_API FEquipmentGlobalContext BindForUpdate(UEquipmentInstance& Item, int32 Index,
		const UScriptStruct* ExpectedComponent);

public:
	/** Pure projection of one row. Borrowed inputs must not be retained or used for external work. */
	[[nodiscard]] UE_API virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(FConstStructView Config,
		FConstStructView Replicated, FConstStructView Local, double ServerTime) const;

	/** Append value requests only. Called for each pinned binding, even without a preset. */
	virtual void ContributeDefaultSignals(FConstStructView Config, int32 Index, const FEquipmentLocalEvent& Event,
		TArray<FEquipmentLocalSignal>& Signals) const {}

	/** Consume a value request after Local evaluation finishes. Only Global integrations receive an item. */
	virtual void DeliverSignal(UEquipmentInstance& Item, const FEquipmentLocalEvent& Event,
		const FEquipmentLocalSignal& Signal) const {}
#if WITH_EDITOR
	virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const {}
#endif
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const { return {}; }
#endif

	/** Returns the FEquipmentComponent-derived UScriptStruct this global system handles. */
	[[nodiscard]] virtual const UScriptStruct* GetTargetComponentType() const PURE_VIRTUAL(UEquipmentGlobalSystem::GetTargetComponentType, return nullptr;);

	/** Return false for global systems enabled only through explicit RegisterGlobalSystem calls. */
	[[nodiscard]] virtual bool ShouldAutoRegister() const
	{
		return true;
	}

	/** Priority when multiple global systems target the same component struct; highest priority wins. */
	[[nodiscard]] virtual int32 GetPriority() const
	{
		return 0;
	}

	/**
	 * Declares whether this global system ignores, exclusively consumes, or passively observes ActionTag.
	 * Must evaluate identically from ComponentData/context on owning client and authority so consumer selection is consistent across network roles.
	 */
	[[nodiscard]] virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const
	{
		OutInputPriority = 0;
		return EEquipmentActionInputRole::None;
	}

	virtual void OnParentAttachmentChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnExecutionPartitionChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnModuleDeactivated(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}

	/** Declares where OnActionInput (Consumer) or OnActionObserved (Observer) executes for ActionTag. */
	[[nodiscard]] virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const
	{
		return EEquipmentInputNetPolicy::LocalOnly;
	}

	/** Normalize a detached state copy for persistence. Keep session-specific data out of transfers and saves. */
	virtual void PreparePersistentState(FConstStructView ComponentData, EEquipmentStateScope Scope,
		FStructView StateCopy, double ServerTime) const {}

	/** Rebase the validated state on the destination clock before slotting or replication. */
	virtual void OnPersistentStateRestored(FConstStructView ComponentData, EEquipmentStateScope Scope,
		FStructView State, double ServerTime) const {}

	virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}
	virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}

	/** Invoked on the single winning Consumer for ActionTag when GetInputNetPolicy includes the current execution pass. */
	virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const
	{
	}

	/** Invoked on all opted-in Observers for ActionTag when GetInputNetPolicy includes the current execution pass. */
	virtual void OnActionObserved(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const
	{
	}

	/** Invoked on non-authority instances when replicated state for this component arrives or changes, before external delegates fire. */
	virtual void OnReplicatedStateChanged(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData) const
	{
	}

	virtual void OnEquipmentEvent(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		const FEquipmentEvent& Event) const
	{
	}

	virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const {}

	[[nodiscard]] virtual AActor* GetVisualActor(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
	{
		return nullptr;
	}

	[[nodiscard]] virtual const IEquipmentResourceHandler* AsResourceHandler() const { return nullptr; }
	[[nodiscard]] virtual const IEquipmentReloadHandler* AsReloadHandler() const { return nullptr; }
	[[nodiscard]] virtual const IEquipmentTraceParamProvider* AsTraceParamProvider() const { return nullptr; }
	[[nodiscard]] virtual const IEquipmentSocketProvider* AsSocketProvider() const { return nullptr; }
	[[nodiscard]] virtual const IEquipmentShotReaction* AsShotReaction() const { return nullptr; }
};

#undef UE_API
