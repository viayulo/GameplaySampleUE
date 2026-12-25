#pragma once

#include "GameplayTagContainer.h"

#include "EquipmentReloadTypes.generated.h"

UENUM(BlueprintType)
enum class EEquipmentReloadStageCompletionMode : uint8 { Timed, Interaction, TimedAndInteraction, TimedOrInteraction };

UENUM(BlueprintType)
enum class EEquipmentReloadCause : uint8
{
	None, Deadline, Interaction, Both, FinishRequested, Full, SupplyExhausted, NoGrant
};

UENUM(BlueprintType)
enum class EEquipmentReloadControl : uint8 { Logical, PhysicalOnly, Mixed, AuthorityAI };

UENUM(BlueprintType)
enum class EEquipmentReloadStageCondition : uint8
{
	Always, OnlyWhenEmpty, OnlyWhenNotEmpty,
	/** Check chamber occupancy when selecting the next stage, including after magazine insertion. */
	OnlyWhenChamberEmpty
};

UENUM(BlueprintType)
enum class EEquipmentReloadStageCommitMode : uint8
{
	None, FullMagazine, SingleUnit,
	/** Drop the magazine and its remaining rounds at this step. Chambered rounds stay in the weapon. */
	RemoveMagazine
};

UENUM(BlueprintType)
enum class EEquipmentReloadInterruptPolicy : uint8 { ResetCurrentStage, PreservePartialStageTime, ResetAllStages };

UENUM(BlueprintType)
enum class EEquipmentReloadEventType : uint8
{
	Started, StageEntered, StageCompleted, Completed, Interrupted, StateSync,
	Rejected UMETA(Hidden), Reset UMETA(Hidden), StageSkipped
};

USTRUCT(BlueprintType)
struct FEquipmentReloadStageDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.ReloadStage"))
	FGameplayTag StageTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	float Duration{ 0.5f };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadStageCondition Condition{ EEquipmentReloadStageCondition::Always };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadStageCommitMode CommitMode{ EEquipmentReloadStageCommitMode::None };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bLoopUntilFull{ false };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bBlocksTriggerAfterCompletion{ false };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	float ReferenceAnimLength{ 0.0f };

	/** Time and/or one validated action can complete this entry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadStageCompletionMode CompletionMode{ EEquipmentReloadStageCompletionMode::Timed };

	/** Exact action to bind on the granting source. Leave empty for timed stages. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Interaction.Reload"))
	FGameplayTag InteractionTag;

	/** Optional alternate action to close a partial SingleUnit loop without spending. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Interaction.Reload"))
	FGameplayTag FinishLoopTag;

	/** Fraction of scaled time before a hybrid accepts input. OR requires less than one. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (ClampMin = "0", ClampMax = "1"))
	float EarliestInteractionFraction{};
};

/** Client keys are positive. Authority-only requests use a separate negative range. */
USTRUCT(BlueprintType)
struct [[nodiscard]] FEquipmentReloadRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 ActivationId{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 SourceSerial{ 0 };

	[[nodiscard]] bool operator==(const FEquipmentReloadRequest&) const = default;
};

USTRUCT(BlueprintType)
struct [[nodiscard]] FEquipmentReloadHandle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadRequest Request;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 OwnerEpoch{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 StartSequence{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 ReloadCycleId{ 0 };

	[[nodiscard]] bool operator==(const FEquipmentReloadHandle&) const = default;
};

USTRUCT(BlueprintType)
struct FEquipmentReloadEntryKey
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 HostSerial{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 ComponentIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag ResourceIdTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadHandle Run;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 EntrySequence{};

	[[nodiscard]] bool IsValid() const { return HostSerial > 0 && ComponentIndex >= 0 && Run.Request.ActivationId && EntrySequence > 0; }
	[[nodiscard]] bool operator==(const FEquipmentReloadEntryKey&) const = default;
};

// Only native drivers can supply these signals. A client request is never a signal.
enum class EEquipmentReloadSignalType : uint8 { Timer, Interaction, Finish, ContextChanged, Revoke };
enum class EEquipmentReloadDisposition : uint8 { IgnoredStale, Rejected, Waiting, Advanced, Ended };

struct FEquipmentReloadSignal
{
	EEquipmentReloadSignalType Type{ EEquipmentReloadSignalType::Timer };
	FGameplayTag Action{};
};

USTRUCT(BlueprintType)
struct FEquipmentReloadTransitionRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 Sequence{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 EntrySequence{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadCause Cause{ EEquipmentReloadCause::None };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadHandle Run;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadEventType EventType{ EEquipmentReloadEventType::StateSync };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FGameplayTag StageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 StageIteration{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 CompletedLoopIterations{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float EffectiveDuration{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	float StartProgress{ 0.0f };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bIsResume{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bStartedEmpty{ false };

	/** Branch taken at stage completion, before the final feed changes the chamber. */
	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bChamberEmpty{ false };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	bool bCommittedResource{ false };
};

/** Only the mechanical and optional progress fields are portable between instances. */
USTRUCT()
struct FEquipmentReloadState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	bool bTriggerBlockedByReload{ false };

	UPROPERTY(SaveGame)
	FGameplayTag MandatoryStageTag;

	UPROPERTY(SaveGame)
	FGameplayTag LastCompletedStageTag;

	UPROPERTY(SaveGame)
	bool bReloadStartedEmpty{ false };

	UPROPERTY(SaveGame)
	uint32 PathSignature{ 0 };

	UPROPERTY(SaveGame, NotReplicated)
	uint8 MandatoryRole{};

	UPROPERTY(SaveGame, NotReplicated)
	uint8 ResumeRole{};

	UPROPERTY(SaveGame)
	bool bHasSavedProgress{ false };

	UPROPERTY(SaveGame)
	FGameplayTag ResumeStageTag;

	UPROPERTY(SaveGame)
	int32 CompletedLoopIterations{ 0 };

	UPROPERTY(SaveGame)
	float SavedStageProgress{ 0.0f };

	UPROPERTY(SaveGame)
	bool bSavedTimeSatisfied{};

	UPROPERTY(SaveGame, NotReplicated)
	uint32 ResumeSemantics{};

	UPROPERTY(Transient)
	bool bTimeSatisfied{};

	UPROPERTY(Transient)
	bool bInteractionSatisfied{};

	UPROPERTY(Transient)
	int32 GateRevision{};

	UPROPERTY(Transient)
	bool bIsReloading{ false };

	UPROPERTY(Transient)
	FEquipmentReloadHandle Run;

	UPROPERTY(Transient)
	FGameplayTag ActiveStageTag;

	UPROPERTY(Transient)
	int32 StageIteration{ 0 };

	UPROPERTY(Transient)
	int64 EntrySequence{ 0 };

	UPROPERTY(Transient)
	double ActiveStageStartServerTime{ 0.0 };

	UPROPERTY(Transient)
	float ActiveStageDuration{ 0.0f };

	UPROPERTY(Transient)
	float DurationScale{ 1.0f };

	UPROPERTY(Transient)
	int64 ReloadSequence{ 0 };

	UPROPERTY(Transient)
	FEquipmentReloadTransitionRecord LastTerminal;
};

enum class EEquipmentReloadStatus : uint8 { Active, AwaitingAuthority, Completed, Interrupted, Rejected, Stale };

struct FEquipmentReloadStepResult
{
	EEquipmentReloadDisposition Disposition{ EEquipmentReloadDisposition::IgnoredStale };
	FEquipmentReloadEntryKey Key;
	EEquipmentReloadStageCompletionMode CompletionMode{ EEquipmentReloadStageCompletionMode::Timed };
	FGameplayTag InteractionTag;
	FGameplayTag FinishLoopTag;
	bool bTimeSatisfied{};
	bool bInteractionSatisfied{};
	bool bNeedsTimer{};
	bool bWaitingForInteraction{};
	bool bWindowOpen{};
	bool bConfirmed{};
	int32 GateRevision{};
	int64 Sequence{};
	double CapacityDeadline{};
	EEquipmentReloadStatus Status{ EEquipmentReloadStatus::Rejected };
	FEquipmentReloadHandle Handle;
	int64 EntrySequence{};
	FGameplayTag StageTag;
	int32 StageIndex{ INDEX_NONE };
	int32 StageIteration{};
	float EffectiveStageDuration{};
	float StageStartProgress{};
	double Deadline{};
	float WaitDuration{};
	bool bIsResume{};
	float AmountTransferred{};
};
