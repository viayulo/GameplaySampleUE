#pragma once

#include "EquipmentAttachmentTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Interface.h"
#include "UObject/NameTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/SoftObjectPath.h"

#include "EquipmentLoadoutTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class AActor;
class UEquipmentDefinition;

/** Controls when UEquipmentManagerComponent automatically initiates loadout resolution. */
UENUM(BlueprintType)
enum class EEquipmentLoadoutApplyTiming : uint8
{
	/** Resolve when the owning Pawn becomes possessed (or immediately in BeginPlay if already possessed). */
	OnPossessed,
	/** Resolve immediately in BeginPlay on authority. */
	BeginPlay,
	/** Only resolve when ApplyLoadout() is called explicitly. */
	Manual
};

/** Outcome reported by a UEquipmentLoadoutProvider. */
UENUM(BlueprintType)
enum class EEquipmentLoadoutResult : uint8
{
	/** Provider supplied an authoritative snapshot (empty snapshot means intentionally empty loadout). */
	Provided,
	/** Provider has no saved loadout; proceed to the next provider or DefaultLoadout. */
	NotAvailable,
	/** Provider encountered an error; fail loadout resolution (optionally falling back if configured). */
	Failed
};

/** Current status phase of loadout resolution on UEquipmentManagerComponent. */
UENUM(BlueprintType)
enum class EEquipmentLoadoutPhase : uint8
{
	Pending,
	Applied,
	Failed,
	/** Resolution finished with skipped entries, failed equips or unusable saved states. */
	Partial
};

/** Stored activation state inside a loadout snapshot entry. */
UENUM(BlueprintType)
enum class EEquipmentSnapshotActivation : uint8
{
	Slotted,
	Equipped
};

/** Replicated status of loadout resolution, exposed for UI and Gameplay Debugger. */
USTRUCT(BlueprintType)
struct FEquipmentLoadoutStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	EEquipmentLoadoutPhase Phase{ EEquipmentLoadoutPhase::Pending };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	FName Source{ NAME_None };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 RequestedEntries{ 0 };

	/** Items retained in their requested slots, including any that could not be equipped. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 AppliedEntries{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 FailedEquips{ 0 };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 SkippedStates{ 0 };
};

UENUM(BlueprintType)
enum class EEquipmentLoadoutIssue : uint8
{
	InvalidSlot,
	MissingDefinition,
	SlotNotAllowed,
	SlotUnavailable,
	Replaced,
	EquipRejected,
	EquipInterrupted,
	InvalidPersistenceId,
	MissingOrAmbiguousState,
	InvalidStateScope,
	StateTypeMismatch
};

/** Zero-based indices refer to the original snapshot or default list. */
USTRUCT(BlueprintType)
struct FEquipmentLoadoutDiagnostic
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	EEquipmentLoadoutIssue Reason{ EEquipmentLoadoutIssue::InvalidSlot };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 EntryIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	FGameplayTag SlotTag;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	FPrimaryAssetId DefinitionId;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	int32 StateIndex{ INDEX_NONE };

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	FGameplayTag EquipRejectReason;
};

/** Detailed authority-side result. Only the status summary replicates for resolution cycles. */
USTRUCT(BlueprintType)
struct FEquipmentLoadoutApplyReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	FEquipmentLoadoutStatus Status;

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Loadout")
	TArray<FEquipmentLoadoutDiagnostic> Diagnostics;
};

/** Designer-configured default item entry on UEquipmentManagerComponent. */
USTRUCT(BlueprintType)
struct FEquipmentDefaultLoadoutEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Loadout", meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Loadout")
	TSoftObjectPtr<UEquipmentDefinition> Definition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Loadout")
	bool bEquipOnSpawn{ false };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Loadout", meta = (EditCondition = "bEquipOnSpawn", Categories = "Equipment.WieldingPoint"))
	FGameplayTag PreferredWieldingPoint;
};

/** Snapshot of one equipment slot and its persistent component states (all fields SaveGame-serialized). */
USTRUCT(BlueprintType)
struct FEquipmentSnapshotEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout", meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	FPrimaryAssetId DefinitionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	EEquipmentSnapshotActivation Activation{ EEquipmentSnapshotActivation::Slotted };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag WieldingPoint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	TArray<FEquipmentPersistentStateRecord> States;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout", meta = (Categories = "AttachSlot"))
	TArray<FGameplayTag> ActiveModuleSlotPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	TArray<FEquipmentAttachedPartRecord> AttachedParts;
};

/** Full equipment loadout snapshot suitable for direct USaveGame serialization. */
USTRUCT(BlueprintType)
struct [[nodiscard]] FEquipmentLoadoutSnapshot
{
	GENERATED_BODY()

	static constexpr int32 CurrentSchemaVersion{ 1 };

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Loadout")
	int32 SchemaVersion{ CurrentSchemaVersion };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Equipment|Loadout")
	TArray<FEquipmentSnapshotEntry> Entries;
};

/** Parameters for adding an equipment item to a UEquipmentManagerComponent on authority. */
USTRUCT(BlueprintType)
struct FEquipmentAddParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer")
	TObjectPtr<const UEquipmentDefinition> Definition{ nullptr };

	/** Target slot tag. If invalid, selects the first empty configured slot allowed by Definition->AllowedSlotTags. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer", meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer")
	bool bEquipImmediately{ false };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer", meta = (EditCondition = "bEquipImmediately", Categories = "Equipment.WieldingPoint"))
	FGameplayTag PreferredWieldingPoint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer")
	bool bHasInitialState{ false };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer", meta = (EditCondition = "bHasInitialState"))
	FEquipmentSnapshotEntry InitialState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer")
	TObjectPtr<UObject> SourceObject{ nullptr };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment|Transfer")
	TObjectPtr<AActor> Instigator{ nullptr };
};

/** Interface implemented by a project's USaveGame class to store and retrieve FEquipmentLoadoutSnapshot by key. */
UINTERFACE(MinimalAPI, BlueprintType)
class UEquipmentLoadoutSaveGameInterface : public UInterface
{
	GENERATED_BODY()
};

class IEquipmentLoadoutSaveGameInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Loadout")
	[[nodiscard]] UE_API bool GetEquipmentLoadout(FName LoadoutKey, FEquipmentLoadoutSnapshot& OutSnapshot) const;
	[[nodiscard]] virtual bool GetEquipmentLoadout_Implementation(FName LoadoutKey, FEquipmentLoadoutSnapshot& OutSnapshot) const { return false; }

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Loadout")
	UE_API void SetEquipmentLoadout(FName LoadoutKey, const FEquipmentLoadoutSnapshot& Snapshot);
	virtual void SetEquipmentLoadout_Implementation(FName LoadoutKey, const FEquipmentLoadoutSnapshot& Snapshot) {}
};

#undef UE_API
