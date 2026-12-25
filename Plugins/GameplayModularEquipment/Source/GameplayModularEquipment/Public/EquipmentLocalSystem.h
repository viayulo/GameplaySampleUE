#pragma once

#include "Containers/Array.h"
#include "Engine/DataAsset.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentGameplayTags.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"
#include "Math/Vector.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"

#include "EquipmentLocalSystem.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class FDataValidationContext;
class UEquipmentDefinition;

/** Only value fields may cross the Local boundary. Native handles are prohibited too. */
USTRUCT(BlueprintType)
struct FEquipmentLocalReadModel
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FEquipmentStagePayload
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FEquipmentSignalPayload
{
	GENERATED_BODY()
};

enum class EEquipmentStageDeliveryPolicy : uint8
{
	SynchronousEvaluation,
	DeferredNotification,
	TerminalNotification
};

enum class EEquipmentLocalStageScope : uint8 { NodeLocal, ExecutionPartition };

struct FEquipmentLocalStageTraits
{
	EEquipmentStageDeliveryPolicy DeliveryPolicy{ EEquipmentStageDeliveryPolicy::DeferredNotification };
	bool bReverseOrder{};
	const UScriptStruct* ExpectedPayloadType{};
	EEquipmentLocalStageScope Scope{ EEquipmentLocalStageScope::ExecutionPartition };

	[[nodiscard]] static UE_API bool IsStage(FGameplayTag Tag);
	[[nodiscard]] static UE_API FEquipmentLocalStageTraits Resolve(FGameplayTag Tag);
	/** Register custom traits after native gameplay tag registration. Unregister before unloading the provider. */
	[[nodiscard]] static UE_API bool Register(FGameplayTag Tag, FEquipmentLocalStageTraits Traits);
	static UE_API void Unregister(FGameplayTag Tag);
};

/** Per-step scratch belongs to one item and never enters the event queue. */
struct FEquipmentLocalScratch
{
	FName Name;
	double Number{};
	bool bActive{};
};

/** Scoped to the authority instance. Operation identity also survives prediction and retries. */
USTRUCT()
struct FEquipmentPresentationEventId
{
	GENERATED_BODY()

	UPROPERTY()
	int32 SourceSerial{};
	UPROPERTY()
	uint32 EventSequence{};
	UPROPERTY()
	FEquipmentResourceOperation CorrelatedOperation;

	[[nodiscard]] bool Matches(const FEquipmentPresentationEventId& Other) const
	{
		return SourceSerial == Other.SourceSerial && ((EventSequence && EventSequence == Other.EventSequence)
			|| (CorrelatedOperation.IsAttempt() && CorrelatedOperation.Resolves(Other.CorrelatedOperation)));
	}
};

struct FEquipmentLocalEvent
{
	FGameplayTag StageTag;
	FVector Origin{};
	bool bHasOrigin{};
	FEquipmentResourceOperation Operation;
	bool bFromAuthority{};
	TInstancedStruct<FEquipmentStagePayload> Payload;
	FEquipmentPresentationEventId EventId;
	/** Variant reconstructed from a confirmed presentation request. */
	FName VariantId;
};

struct FEquipmentLocalSignal
{
	FGameplayTag SignalTag;
	FEquipmentComponentAddress Target;
	TInstancedStruct<FEquipmentSignalPayload> Payload;
};

/** A Local system declares which component values it needs, in argument order. */
struct FEquipmentLocalRequirement
{
	const UScriptStruct* Type{};
	FEquipmentComponentSelector Selector;
	bool bOptional{};
};

struct FEquipmentLocalArgument
{
	FEquipmentComponentAddress Address;
	FConstStructView ReadModel;
	[[nodiscard]] bool IsBound() const { return Address.ComponentIndex != INDEX_NONE; }
};

/** Mutable copy of the action's resolved rates for a single trigger operation. */
USTRUCT()
struct FEquipmentLocalTriggerRates : public FEquipmentStagePayload
{
	GENERATED_BODY()

	UPROPERTY()
	FEquipmentComponentAddress Target;
	UPROPERTY()
	float TriggerRate{ 1.f };
	UPROPERTY()
	float ChargeRate{ 1.f };
};

struct FEquipmentLocalCall
{
	const FEquipmentLocalEvent& Event;
	TConstArrayView<FEquipmentLocalArgument> Inputs;
	/** Earlier outputs are visible to later entries in the same stage. */
	TArray<FEquipmentLocalSignal>& Signals;
	FEquipmentLocalScratch& Scratch;
	/** Borrowed for synchronous evaluations only. The dispatcher discards all signals during evaluation. */
	FStructView MutablePayload;
};

/** Implement as a value type. All per-instance memory belongs in the call's scratch record. */
USTRUCT(BlueprintType, meta = (Hidden))
struct FEquipmentLocalSystem
{
	GENERATED_BODY()

	virtual ~FEquipmentLocalSystem() = default;
	[[nodiscard]] virtual bool SupportsStage(FGameplayTag Stage) const { return true; }
	virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const {}
	virtual void Evaluate(FEquipmentLocalCall& Call) const {}
};

USTRUCT(BlueprintType)
struct FEquipmentLocalStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Equipment", meta = (Categories = "Equipment.Stage"))
	FGameplayTag StageTag{ EquipmentTags::Stage_TriggerPressed };

	UPROPERTY(EditAnywhere, Category = "Equipment", meta = (ExcludeBaseStruct))
	TInstancedStruct<FEquipmentLocalSystem> System;

	/** Returns false when an essential input is absent. Optional inputs retain their position. */
	[[nodiscard]] UE_API bool Bind(const UEquipmentDefinition& Definition, TArray<int32>& Indices) const;
};

UCLASS(MinimalAPI, BlueprintType, Const)
class UEquipmentLocalSystemPreset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Equipment")
	TArray<FEquipmentLocalStep> Steps;

#if WITH_EDITOR
	[[nodiscard]] UE_API virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	UE_API void ValidateSchedule(FDataValidationContext& Context, const UEquipmentDefinition* Definition = nullptr) const;
#endif
};

USTRUCT()
struct FEquipmentBoundStep
{
	GENERATED_BODY()

	UPROPERTY()
	FEquipmentLocalStep Step;

	TArray<FEquipmentComponentAddress> Inputs;
	int32 DeclaringNodeSerialId{};
	int32 StepIndex{};
	TWeakObjectPtr<const UEquipmentLocalSystemPreset> Preset;
	FEquipmentLocalScratch Scratch;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentLocalSignal, const FEquipmentLocalEvent&, const FEquipmentLocalSignal&);

#undef UE_API
