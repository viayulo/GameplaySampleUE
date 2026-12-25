#pragma once

#include "EquipmentReloadTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"

#include "EquipmentResourceTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Shared identity for an item's fire attempts and associated resource debits. Both simulations use the same source,
 * activation and one-based attempt, including failed attempts. Attempt zero closes the activation.
 * ActivationId zero is reserved for calls without a shared identity.
 */
USTRUCT()
struct FEquipmentResourceOperation
{
	GENERATED_BODY()

	UPROPERTY()
	int32 ActivationId{ 0 };

	UPROPERTY()
	int32 Attempt{ 0 };

	UPROPERTY()
	uint32 SourceId{ 0 };

	[[nodiscard]] bool IsAttempt() const { return ActivationId != 0 && Attempt > 0; }

	[[nodiscard]] bool SameActivation(const FEquipmentResourceOperation& Other) const
	{
		return ActivationId != 0 && ActivationId == Other.ActivationId && SourceId == Other.SourceId;
	}

	[[nodiscard]] bool Resolves(const FEquipmentResourceOperation& Other) const
	{
		return SameActivation(Other) && (Attempt == 0 || Attempt == Other.Attempt);
	}
};

/** Event bus payload (wrapped in FEquipmentEvent::Payload) broadcast when an item resource changes. */
USTRUCT(BlueprintType)
struct FEquipmentResourceChangedPayload
{
	GENERATED_BODY()

	/** Optional resource identifier distinguishing multiple resources on the same definition. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	FGameplayTag ResourceIdTag;

	/** External reserve pool tag queried on IEquipmentResourceProviderInterface, if any. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	FGameplayTag ReserveResourceTag;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float OldAmount{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float NewAmount{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float MaxCapacity{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bIsOverheated{ false };
};

/** Read-only runtime resource snapshot returned by QueryResourceInfo for UI, GAS reload abilities, and AI. */
USTRUCT(BlueprintType)
struct FEquipmentResourceQuery
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadEntryKey ReloadEntry;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadStageCompletionMode CompletionMode{ EEquipmentReloadStageCompletionMode::Timed };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag InteractionTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag FinishLoopTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bTimeSatisfied{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bInteractionSatisfied{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bHasReloadTimer{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bWaitingForReloadInteraction{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bCanSubmitReloadInteraction{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bCanFinishReloadLoop{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bReloadInteractionPending{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bReloadDurationIsIndeterminate{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 GateRevision{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bEntryConfirmed{};

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	FGameplayTag ResourceIdTag;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	FGameplayTag ReserveResourceTag;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float CurrentAmount{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float MaxCapacity{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bCanReload{ false };

	/** A paid trigger may request this pool's reload ability when empty. Eligibility still requires bCanReload. */
	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bAutoReloadWhenEmpty{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 ResourceComponentIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float TotalReloadDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float RemainingReloadDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bIsReloading{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bHasSavedReloadProgress{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bReloadBlocksTrigger{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 CompletedReloadStageCount{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 CompletedLoopIterations{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 ActiveReloadStageIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 TotalReloadStages{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag ActiveReloadStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag LastCompletedReloadStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag MandatoryReloadStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float SavedReloadStageProgress{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	double ActiveStageStartServerTime{ 0.0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float ActiveStageDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float ReloadStageProgress{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bIsOverheated{ false };

	/** True on non-authority clients while unconfirmed predicted resource debits are awaiting server acknowledgement or expiration. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bHasPendingPrediction{ false };

	/** Finite reserve balance. Unlimited supplies use the flag below and a zero balance. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	float ReserveAmount{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bHasInfiniteReserve{ false };

	/** True only when a debit draws directly on an unlimited source. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bInfiniteBalance{ false };

	/** Time alone can change this snapshot, e.g. regeneration or prediction expiry. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	bool bRequiresContinuousRefresh{ false };
};

/**
 * Decoupling interface implemented by an inventory, pawn, controller/player state, or test object
 * to supply shared reserve resources (spare magazines, arrow quivers, batteries) to equipment items.
 */
UINTERFACE(MinimalAPI, BlueprintType)
class UEquipmentResourceProviderInterface : public UInterface
{
	GENERATED_BODY()
};

class IEquipmentResourceProviderInterface
{
	GENERATED_BODY()

public:
	/** Returns available reserve amount for ResourceTag (>= 0). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API float GetResourceAmount(FGameplayTag ResourceTag) const;
	[[nodiscard]] virtual float GetResourceAmount_Implementation(FGameplayTag ResourceTag) const { return 0.0f; }

	/** Returns true if the owner has an unlimited reserve for ResourceTag (e.g., AI NPCs or sidearms). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool HasInfiniteResource(FGameplayTag ResourceTag) const;
	[[nodiscard]] virtual bool HasInfiniteResource_Implementation(FGameplayTag ResourceTag) const { return false; }

	/** Authority-only shot debit. Return true only after consuming the full amount. On failure leave the balance unchanged. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool TryConsumeResourceExact(FGameplayTag ResourceTag, float Amount);
	[[nodiscard]] virtual bool TryConsumeResourceExact_Implementation(FGameplayTag ResourceTag, float Amount) { return false; }

	/** Authority-only: consumes up to Amount from reserve and returns the actual amount consumed (supports partial refills). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API float TryConsumeResource(FGameplayTag ResourceTag, float Amount);
	[[nodiscard]] virtual float TryConsumeResource_Implementation(FGameplayTag ResourceTag, float Amount) { return 0.0f; }

	/** Authority-only: adds up to Amount to reserve (e.g., arrow recovery or ammo pickup) and returns actual amount added. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API float AddResource(FGameplayTag ResourceTag, float Amount);
	[[nodiscard]] virtual float AddResource_Implementation(FGameplayTag ResourceTag, float Amount) { return 0.0f; }
};

#undef UE_API
