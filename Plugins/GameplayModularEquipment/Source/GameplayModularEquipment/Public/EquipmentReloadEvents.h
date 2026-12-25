#pragma once

#include "EquipmentResourceTypes.h"

#include "EquipmentReloadEvents.generated.h"

USTRUCT(BlueprintType)
struct FEquipmentReloadEventPayload
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadEntryKey Entry;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadCause Cause{ EEquipmentReloadCause::None };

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

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag ResourceIdTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 ResourceComponentIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadHandle Run;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 Sequence{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadEventType EventType{ EEquipmentReloadEventType::StateSync };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag StageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 StageIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 StageIteration{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 TotalStages{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 CompletedStageCount{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 CompletedLoopIterations{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag LastCompletedStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag MandatoryStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float BaseStageDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float EffectiveStageDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float ComputedPlayRate{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float StageStartProgress{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bIsReloading{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bIsResume{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bStartedEmpty{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bBlocksTrigger{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bIsInstantSnap{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bCommittedResource{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bPredicted{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bHistorical{ false };

	/** A predicted shot is awaiting its receipt. Mechanics and stage timing remain live. */
	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bSuppressPlayback{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentResourceQuery ResourceSnapshot;
};
