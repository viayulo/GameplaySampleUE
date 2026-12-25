#pragma once

#include "Abilities/GameplayAbility_Equipment.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentReloadTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "GameplayAbility_EquipmentReload.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

struct FAbilityEndedData;
struct FEquipmentEvent;
class AController;
class UAbilityTask_EquipmentTriggerWait;
class UEquipmentInstance;

/** Timer driver for the execution host's resource global system. */
UCLASS(MinimalAPI, Blueprintable)
class UGameplayAbility_EquipmentReload : public UGameplayAbility_Equipment
{
	GENERATED_BODY()

public:
	UE_API UGameplayAbility_EquipmentReload();

	[[nodiscard]] bool CanBeInterruptedByTrigger() const { return bAllowTriggerToInterruptReload; }
	[[nodiscard]] bool CanReloadWhileStowed() const { return !bRequireEquipmentReady; }
	[[nodiscard]] FGameplayTag GetReloadResourceIdTag() const { return ReloadResourceIdTag; }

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

protected:
	/** Optional resource ID tag to reload; empty targets the item's primary resource component. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Reload", meta = (Categories = "Equipment.Resource"))
	FGameplayTag ReloadResourceIdTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Reload")
	bool bAllowTriggerToInterruptReload{ false };

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadStarted(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadStarted_Implementation(const FEquipmentReloadEventPayload& Payload) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadStageEntered(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadStageEntered_Implementation(const FEquipmentReloadEventPayload& Payload) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadStageCompleted(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadStageCompleted_Implementation(const FEquipmentReloadEventPayload& Payload) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadStageSkipped(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadStageSkipped_Implementation(const FEquipmentReloadEventPayload& Payload) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadCompleted(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadCompleted_Implementation(const FEquipmentReloadEventPayload& Payload) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|Reload")
	UE_API void OnReloadInterrupted(const FEquipmentReloadEventPayload& Payload);
	virtual void OnReloadInterrupted_Implementation(const FEquipmentReloadEventPayload& Payload) {}

private:
	void ScheduleStep(const FEquipmentReloadStepResult& Next, double Deadline);
	void FinishRun(const FEquipmentReloadStepResult& Result);
	void StopWait();
	void HandleEnded(const FAbilityEndedData& Ended);
	void HandleEvent(UEquipmentInstance& Source, const FEquipmentEvent& Event);
	void HandleCorrection(int32 ComponentIndex, const FEquipmentReloadStepResult& Correction);
	[[nodiscard]] bool IsReloadContextCurrent(const UEquipmentInstance* Instance) const;

	TWeakObjectPtr<UEquipmentInstance> ReloadSource;
	TWeakObjectPtr<UEquipmentInstance> GrantSource;
	TWeakObjectPtr<AController> ReloadController;
	TWeakObjectPtr<UObject> ReloadProvider;
	FGameplayTag OriginalSlot;
	bool bCheckReloadProvider{};
	bool bBegan{};
	uint64 Generation{};
	uint64 DriverId{};
	uint64 TaskGeneration{};
	int32 PoolIndex{ INDEX_NONE };
	FEquipmentReloadRequest Request;
	FEquipmentReloadStepResult Step;
	FDelegateHandle EventHandle;
	FDelegateHandle CorrectionHandle;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_EquipmentTriggerWait> ActiveWaitTask{ nullptr };
};

#undef UE_API
