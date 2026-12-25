#pragma once

#include "Abilities/GameplayAbility_Equipment.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "Trigger/EquipmentTriggerTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "GameplayAbility_EquipmentTrigger.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

class UAbilityTask_EquipmentTriggerWait;
class UAbilityTask_WaitInputPress;
class UAbilityTask_WaitInputRelease;
class UEquipmentInstance;

/** Payload passed to UGameplayAbility_EquipmentTrigger::ExecuteTrigger for each resolved shot. */
USTRUCT(BlueprintType)
struct FEquipmentTriggerParams
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	TObjectPtr<UEquipmentInstance> Instance{ nullptr };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	FGameplayTag WieldingPoint;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	float NormalizedPower{ 1.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	int32 ShotIndex{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	int32 ShotCount{ 1 };

	/** Resolved before ExecuteTrigger. Use this trace or launch direction when valid. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Trigger")
	FEquipmentShotSolution Shot;

	FEquipmentResourceOperation ShotOperation;
};

/**
 * Equipment ability driving the active Core FEquipmentTriggerMode on the owning item.
 * Works with any FEquipmentTriggerMode without depending on CommonEquipmentComponents.
 */
UCLASS(MinimalAPI, Blueprintable)
class UGameplayAbility_EquipmentTrigger : public UGameplayAbility_Equipment
{
	GENERATED_BODY()

public:
	UE_API UGameplayAbility_EquipmentTrigger();

	//~ Begin UGameplayAbility Interface
	[[nodiscard]] UE_API virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr,
		const FGameplayTagContainer* TargetTags = nullptr,
		OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	UE_API virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	UE_API virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;
	//~ End UGameplayAbility Interface

	UFUNCTION(BlueprintPure, Category = "Equipment|Shot")
	[[nodiscard]] FEquipmentShotSettings GetShotSettings() const { return ShotSettings; }

	[[nodiscard]] FGameplayTag GetTriggerLockResourceIdTag() const { return TriggerLockResourceIdTag; }
	/** Called once on the immutable shot before equipment and GAS costs. */
	[[nodiscard]] virtual bool CanExecuteResolvedShot(const FEquipmentTriggerParams& Params) const { return true; }

	[[nodiscard]] const FEquipmentComponentSelector& GetTriggerSelector() const { return TriggerSelector; }

protected:
	/** Trigger on the source item, independently of the selected payment host. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Trigger")
	FEquipmentComponentSelector TriggerSelector;

	/** Server cadence tolerance (seconds) applied uniformly across trigger modes for remote client latency. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Trigger", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "0.25", Units = "s"))
	float ServerTriggerTolerance{ 0.05f };

	/** Safety guard limiting synchronous Fire -> OnTriggerResult step iterations per event pump. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Trigger", meta = (ClampMin = "1", UIMin = "1", UIMax = "32"))
	int32 MaxStepIterationsPerCall{ 16 };

	/** Blocking tags checked against the owning ASC before firing; never bypassable by trigger modes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Trigger")
	FGameplayTagContainer TriggerBlockingTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Shot")
	FEquipmentShotSettings ShotSettings;

	/** Mechanical reload interlock. Free shots still respect this chamber. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Trigger", meta = (Categories = "Equipment.Resource"))
	FGameplayTag TriggerLockResourceIdTag;

	/** The default action can charge either source, both, or neither. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Payment")
	bool bChargeAbilityCost{ true };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Payment")
	bool bChargeEquipment{ false };

	/** An empty selector requires exactly one pool. A missing or ambiguous payment source refuses this action. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Payment", meta = (EditCondition = "bChargeEquipment", Categories = "Equipment.Resource"))
	FGameplayTag TriggerResourceIdTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Payment", meta = (EditCondition = "bChargeEquipment", ClampMin = "0.0"))
	float TriggerAmount{ 1.0f };

	/** Called once per shot. Games can price charge power or use another game-specific rule. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Payment")
	[[nodiscard]] UE_API float ComputeTriggerAmount(float NormalizedPower) const;
	[[nodiscard]] UE_API virtual float ComputeTriggerAmount_Implementation(float NormalizedPower) const;

	/** Extension point invoked for each resolved shot when trigger evaluation emits Fire. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Trigger")
	UE_API void ExecuteTrigger(const FEquipmentTriggerParams& Params);
	UE_API virtual void ExecuteTrigger_Implementation(const FEquipmentTriggerParams& Params);

	/** Non-bypassable blocking prerequisite check (readiness, blocking tags, dead/stunned states). */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Trigger")
	[[nodiscard]] UE_API bool CheckTriggerBlockingPrerequisites() const;
	[[nodiscard]] UE_API virtual bool CheckTriggerBlockingPrerequisites_Implementation() const;

	/** The selected action decides affordability for every trigger mode. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Trigger")
	[[nodiscard]] UE_API bool CheckTriggerCostPrerequisites() const;
	[[nodiscard]] UE_API virtual bool CheckTriggerCostPrerequisites_Implementation() const;

	/** Check GAS cost, debit equipment, then ApplyCost. Return false without spending either cost on refusal. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Trigger")
	[[nodiscard]] UE_API bool CommitTriggerCost();
	[[nodiscard]] UE_API virtual bool CommitTriggerCost_Implementation();

	/** Override only for launches that may fail synchronously after payment. */
	[[nodiscard]] virtual bool TryExecuteCommittedShot(const FEquipmentTriggerParams& Params) { ExecuteTrigger(Params); return true; }

	/** Called once for a synchronous launch failure. The game owns refunds for its chosen sources. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Payment")
	UE_API void CompensateFailedLaunch(const FEquipmentTriggerParams& Params, float DebitedEquipmentAmount);
	UE_API virtual void CompensateFailedLaunch_Implementation(const FEquipmentTriggerParams& Params, float DebitedEquipmentAmount);

	/** Cadence and ability-cooldown check (bypassable if FEquipmentTriggerEvent::bBypassCadence is true). */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Trigger")
	[[nodiscard]] UE_API bool CheckTriggerCadencePrerequisites() const;
	[[nodiscard]] UE_API virtual bool CheckTriggerCadencePrerequisites_Implementation() const;

private:
	UFUNCTION()
	UE_API void HandleTriggerWaitElapsed();

	UFUNCTION()
	UE_API void HandleInputReleased(float TimeHeld);

	UFUNCTION()
	UE_API void HandleInputPressed(float TimeWaited);

	bool StepTrigger(const FGameplayAbilityActorInfo* ActorInfo, UEquipmentInstance* Source,
		EEquipmentTriggerStep Step, double Now, FEquipmentTriggerOutput& Out, bool bSucceeded = false) const;

	[[nodiscard]] double GetCurrentTriggerTime() const;
	[[nodiscard]] double GetActiveCadenceTolerance() const;
	void ProcessTriggerEvent(FEquipmentTriggerEvent Event, double PreStepNextTriggerTime, double Now);
	[[nodiscard]] bool TryExecuteShot(FEquipmentTriggerParams& Params, const FEquipmentTriggerEvent& Event, FGameplayAbilitySpecHandle& OutAutoReload);
	[[nodiscard]] FGameplayAbilitySpecHandle FindAutoReload() const;
	void EndForAutoReload(FGameplayAbilitySpecHandle ReloadHandle, const FEquipmentTriggerEvent& Next);
	void ForwardTriggerEventTag(FGameplayTag EventTag, float NormalizedPower);
	void EnsureInputReleaseTaskActive();
	void EnsureInputPressTaskActive();
	void ClearWaitTimerTask();

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_EquipmentTriggerWait> ActiveWaitTask{ nullptr };

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitInputRelease> ActiveWaitReleaseTask{ nullptr };

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitInputPress> ActiveWaitPressTask{ nullptr };

	/** Only for OnCancel cleanup when the ASC can no longer resolve the granting spec. */
	TWeakObjectPtr<UEquipmentInstance> CancelSource;
	bool bModeCancelDispatched{ false };
	/** Stable across waits and GAS input prediction windows. Attempt counts individual shots, not timer callbacks. */
	FEquipmentResourceOperation ResourceOperation;
	mutable double CachedPreStepNextTriggerTime{ 0.0 };
	mutable double CachedStepNow{ 0.0 };
	float CachedTriggerAmount{};
	TWeakObjectPtr<UEquipmentInstance> PaymentHost;
};

#undef UE_API
