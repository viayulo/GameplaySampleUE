#pragma once

#include "Containers/Array.h"
#include "EquipmentComponent.h"
#include "EquipmentResourceTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"

#include "EquipmentComponent_Resource.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FEquipmentResourceReadModel : public FEquipmentLocalReadModel
{
	GENERATED_BODY()

	UPROPERTY()
	float Amount{};
	UPROPERTY()
	float Capacity{};
	UPROPERTY()
	bool bOverheated{};
	UPROPERTY()
	bool bReloading{};
	/** External balances must be supplied by the caller. No provider lookup during evaluation. */
	UPROPERTY()
	bool bHasItemBalance{};
};

/** Where the weapon or consumable stores its active resource pool. */
UENUM(BlueprintType)
enum class EEquipmentResourceStorageMode : uint8
{
	/** Stores an independent per-item pool on the equipment instance (magazines, chambers, batteries, consumable stacks). */
	PerItem,
	/** Reads and consumes directly from the owner's IEquipmentResourceProviderInterface (e.g., a bow drawing from a quiver). */
	DirectFromProvider
};

/** How an item's PerItem resource pool is replenished. */
UENUM(BlueprintType)
enum class EEquipmentResourceRefillMode : uint8
{
	/** Never refills automatically or manually (single-use consumables or unreloadable items). */
	None,
	/** Refilled via an explicit reload action drawing from ReserveResourceTag. */
	ManualReload,
	/** Regenerates passively using lazy timestamp math with zero per-frame ticking. */
	PassiveRegen,
	/** Supports both passive regeneration and manual reload/venting. */
	ManualAndPassive
};

/** What happens when an item's resource pool reaches zero. */
UENUM(BlueprintType)
enum class EEquipmentResourceDepletionPolicy : uint8
{
	/** Remains slotted/equipped in an empty state until reloaded, regenerated, or dropped. */
	KeepEmpty,
	/** Automatically removes and unslots the item with Equipment.RemoveReason.Consumed (grenades, potions, medkits). */
	RemoveItemWhenEmpty
};

UENUM(BlueprintType)
enum class EEquipmentChamberTracking : uint8
{
	/** Rounds are interchangeable. */
	Shared,
	/** Each barrel or cylinder position retains its own loaded state. */
	Independent
};

/** Loaded positions are a subset of AnchorAmount, never an additional grant. */
USTRUCT()
struct FEquipmentChamberState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	uint32 LoadedMask{};

	UPROPERTY(SaveGame)
	uint8 NextIndex{};
};

/** Consecutive decisions for one activation share a range. A zero first attempt closes the activation. */
USTRUCT()
struct FEquipmentResourceReceipt
{
	GENERATED_BODY()

	UPROPERTY()
	FEquipmentResourceOperation First;

	UPROPERTY()
	int32 LastAttempt{ 0 };

	[[nodiscard]] bool Resolves(const FEquipmentResourceOperation& Operation) const
	{
		return First.SameActivation(Operation)
			&& (First.Attempt == 0 || (First.Attempt <= Operation.Attempt && Operation.Attempt <= LastAttempt));
	}
};

/** Replicated runtime state for FEquipmentComponent_Resource (using timestamp-anchored lazy math for zero-tick regen). */
USTRUCT(BlueprintType)
struct FComponentState_Resource : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FEquipmentReloadState Reload;

	/** Total amount at AnchorServerTime, including any rounds already chambered. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Resource")
	float AnchorAmount{ 0.0f };

	UPROPERTY(SaveGame)
	FEquipmentChamberState Chambers;

	/** Server world time in live state. Snapshots store the elapsed regen delay as a nonpositive offset from zero. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Resource")
	double AnchorServerTime{ 0.0 };

	/** Set true once OnSlotted seeds InitialAmount so SaveGame or transfer restores are not overwritten. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Resource")
	bool bInitialized{ false };

	/** True when an overheat weapon emptied and is locked out until recovery or manual vent/reload. */
	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Resource")
	bool bOverheated{ false };

	/** Monotonic authority revision counter incremented on any authoritative resource state mutation. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	int32 Revision{ 0 };

	/** Number of paid debits. Free attempts and rejections leave both balance counters unchanged. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Resource")
	int32 ConsumeSequence{ 0 };

	/** Recent decisions travel with the balance so a coalesced update is self-contained. */
	UPROPERTY(Transient)
	TArray<FEquipmentResourceReceipt> ResolvedOperations;

	/** Tracks unkeyed debits separately from keyed shots. */
	UPROPERTY(Transient)
	int32 UnkeyedConsumeSequence{ 0 };

	[[nodiscard]] bool HasResolved(const FEquipmentResourceOperation& Operation) const
	{
		return Operation.ActivationId != 0 && ResolvedOperations.ContainsByPredicate(
			[&Operation](const FEquipmentResourceReceipt& Receipt) { return Receipt.Resolves(Operation); });
	}
};

/** Single unconfirmed client-predicted resource debit tracked until acknowledged, explicitly rejected, or expired. */
struct FPredictedResourceConsumption
{
	int32 PredictionId{ 0 };
	FEquipmentResourceOperation Operation;
	float Cost{ 0.0f };
	double PredictedServerTime{ 0.0 };
	/** Anonymous callers only. Keep the ID rejectable until every debit in the group is accounted for. */
	bool bCoveredByUnkeyedCommit{ false };
};

struct FPredictedReloadState
{
	FEquipmentReloadState State;
	int64 Baseline{};
	float Inserts{};
	bool bActive{};
	bool bReleased{};
	TArray<FEquipmentReloadTransitionRecord> Emitted;
};

struct FObservedReloadState
{
	int64 LastSequence{};
	int64 LastEntry{};
	int32 LastGateRevision{};
	FEquipmentReloadHandle LastRun;
	bool bInitial{};
	bool bSlotted{};
};

/** Local client-only state tracking unconfirmed predicted consumption operations until acknowledged, rejected, or expired. */
USTRUCT()
struct FComponentLocalState_Resource : public FEquipmentComponentState
{
	GENERATED_BODY()

	FPredictedReloadState PredictedReload;
	FObservedReloadState ObservedReload;
	bool bTransferring{};
	bool bInterruptPending{};
	bool bReloadPlaybackSuppressed{};
	FGameplayTag ReloadPlaybackPool;

	TArray<FPredictedResourceConsumption> PendingPredictions;
	int32 NextPredictionId{ 0 };
	int32 LastSeenRevision{ 0 };
	int32 LastSeenConsumeSequence{ 0 };
	int32 LastSeenUnkeyedSequence{ 0 };
	bool bNotifyingStateChange{ false };

	[[nodiscard]] bool HasPendingPredictions() const
	{
		return !PendingPredictions.IsEmpty();
	}

	[[nodiscard]] float GetTotalPendingPredictedCost() const
	{
		float Total{ 0.0f };
		for (const FPredictedResourceConsumption& Entry : PendingPredictions)
		{
			if (!Entry.bCoveredByUnkeyedCommit)
			{
				Total += Entry.Cost;
			}
		}
		return Total;
	}

	void ResetPredictions(const FComponentState_Resource* State = nullptr)
	{
		PendingPredictions.Reset();
		LastSeenRevision = State ? State->Revision : 0;
		LastSeenConsumeSequence = State ? State->ConsumeSequence : 0;
		LastSeenUnkeyedSequence = State ? State->UnkeyedConsumeSequence : 0;
	}

private:
	// Only the integration can compare provider identity. Never expose an object via local state.
	friend class UEquipmentGlobalSystem_Resource;
	FObjectKey ReloadProviderKey;
};

/**
 * Modular component covering per-item ammo magazines, bow/quiver direct consumption,
 * zero-tick energy regeneration/overheat, and auto-removing stackable consumables.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Resource"))
struct FEquipmentComponent_Resource : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_COMPONENT_STATES(FComponentState_Resource, FComponentLocalState_Resource)

	[[nodiscard]] virtual const UScriptStruct* GetLocalReadModelType() const override { return FEquipmentResourceReadModel::StaticStruct(); }

	/** The Global projection resolves predictions. Without it, never promise an available balance. */
	[[nodiscard]] virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(FConstStructView, FConstStructView, double) const override
	{
		TInstancedStruct<FEquipmentLocalReadModel> Result;
		Result.InitializeAs<FEquipmentResourceReadModel>();
		return Result;
	}

	[[nodiscard]] virtual EEquipmentStatePersistence GetStatePersistence() const override
	{
		return StorageMode == EEquipmentResourceStorageMode::PerItem
			? EEquipmentStatePersistence::Replicated : EEquipmentStatePersistence::None;
	}

	[[nodiscard]] virtual FName GetPersistenceId() const override
	{
		return ComponentId.IsNone() ? ResourceIdTag.GetTagName() : ComponentId;
	}

	/** Optional identifier distinguishing multiple resource pools on one weapon (e.g., primary mag vs. underbarrel). Leave empty to match default. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Identity", meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	/** Selects whether active resource state lives on this item or is consumed directly from an external reserve provider. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Storage")
	EEquipmentResourceStorageMode StorageMode{ EEquipmentResourceStorageMode::PerItem };

	/** External reserve tag queried via IEquipmentResourceProviderInterface (leave empty for self-contained reload or energy weapons). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Storage")
	FGameplayTag ReserveResourceTag;

	/** If true, consumption or reloading never deducts from an external reserve pool (useful for AI NPCs or infinite sidearms). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Storage")
	bool bInfiniteReserve{ false };

	/** Maximum per-item balance. With chambers, this is magazine capacity only. Set zero for direct chamber loading. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Storage", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "500.0", EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem"))
	float MaxCapacity{ 30.0f };

	/** Initial per-item total, including any rounds placed in chambers when first slotted. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Storage", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "500.0", EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem"))
	float InitialAmount{ 30.0f };

	/** Track whole rounds in chambers separately from the magazine. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem"))
	bool bEnableChamber{ false };

	/** Maximum rounds ready to fire before feeding. Use two for a double-barrel shotgun. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (ClampMin = "1", ClampMax = "32", EditCondition = "bEnableChamber"))
	int32 ChamberCapacity{ 1 };

	/** Independent tracking allows barrel selection and saves the loaded state of each position. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (EditCondition = "bEnableChamber"))
	EEquipmentChamberTracking ChamberTracking{ EEquipmentChamberTracking::Shared };

	/** Move rounds from the initial total into the chambers. Chamber-only weapons always load directly. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (EditCondition = "bEnableChamber && MaxCapacity > 0"))
	bool bStartChambered{ true };

	/** When disabled, use Cycle Equipment Chamber between shots. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (EditCondition = "bEnableChamber && MaxCapacity > 0"))
	bool bAutoChamberAfterShot{ true };

	/** Keep chambered rounds through a magazine replacement, even when discarding unused magazine rounds. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Chamber", meta = (EditCondition = "bEnableChamber && MaxCapacity > 0"))
	bool bRetainChamberedRoundsOnReload{ true };

	/** Determines whether this per-item pool refills via manual reload, passive regeneration, both, or neither. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill", meta = (EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem"))
	EEquipmentResourceRefillMode RefillMode{ EEquipmentResourceRefillMode::ManualReload };

	UE_API FEquipmentComponent_Resource();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill")
	TArray<FEquipmentReloadStageDefinition> ReloadStages;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill")
	EEquipmentReloadInterruptPolicy ReloadInterruptPolicy{ EEquipmentReloadInterruptPolicy::ResetCurrentStage };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill")
	bool bPersistReloadProgress{ true };

	/** Discard unused magazine rounds on replacement. Retained chambers and single-unit inserts are unaffected. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill", meta = (EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem && (RefillMode == EEquipmentResourceRefillMode::ManualReload || RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)"))
	bool bDiscardRemainingOnReload{ false };

	/** Request the matching GAS reload ability after the last round or a dry trigger on an empty magazine. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Refill", meta = (EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem && (RefillMode == EEquipmentResourceRefillMode::ManualReload || RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)"))
	bool bAutoReloadWhenEmpty{ true };

	/** Units regenerated per second when passive regeneration is enabled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Regen", meta = (ClampMin = "0.0", UIMin = "0.1", UIMax = "200.0", EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem && (RefillMode == EEquipmentResourceRefillMode::PassiveRegen || RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)"))
	float RegenRatePerSecond{ 20.0f };

	/** Delay in seconds after the last consumption before passive regeneration begins. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Regen", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0", Units = "s", EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem && (RefillMode == EEquipmentResourceRefillMode::PassiveRegen || RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)"))
	float RegenDelaySeconds{ 1.5f };

	/** If true, draining the pool to zero triggers overheat lockout until OverheatRecoveryRatio is reached (or vented). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Regen", meta = (EditCondition = "StorageMode == EEquipmentResourceStorageMode::PerItem"))
	bool bOverheatWhenDepleted{ false };

	/** Fraction of MaxCapacity [0..1] that must regenerate before an overheated weapon clears its lockout. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Regen", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0", EditCondition = "bOverheatWhenDepleted"))
	float OverheatRecoveryRatio{ 0.35f };

	/** Controls whether reaching zero keeps the item slotted or automatically consumes/removes it from the manager. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Depletion")
	EEquipmentResourceDepletionPolicy DepletionPolicy{ EEquipmentResourceDepletionPolicy::KeepEmpty };

	/** Optional event bus tag emitted with FEquipmentResourceChangedPayload whenever the resource amount changes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Events", meta = (Categories = "Equipment.Event"))
	FGameplayTag ChangedEventTag;

	/** Optional event bus tag emitted with FEquipmentResourceChangedPayload when the resource reaches zero. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Events", meta = (Categories = "Equipment.Event"))
	FGameplayTag EmptyEventTag;

	/** Optional event bus tag emitted with FEquipmentResourceChangedPayload when overheat lockout turns on or off. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource|Events", meta = (Categories = "Equipment.Event"))
	FGameplayTag OverheatChangedEventTag;

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

};

#undef UE_API
