#pragma once

#include "EquipmentComponentSelector.h"
#include "EquipmentComponent.h"
#include "StructUtils/InstancedStruct.h"
#include "Trigger/EquipmentTriggerMode.h"
#include "Trigger/EquipmentTriggerTypes.h"

#include "EquipmentComponent_TriggerMode.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/** Replicated owner-predicted state tracking the selected trigger mode index. */
USTRUCT()
struct FEquipmentTriggerReadModel : public FEquipmentLocalReadModel
{
	GENERATED_BODY()

	UPROPERTY()
	double NextTriggerTime{};
	UPROPERTY()
	bool bTriggerHeld{};
};

USTRUCT(BlueprintType)
struct FComponentState_TriggerMode : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, SaveGame, Category = "Equipment|Trigger")
	int32 ActiveModeIndex{ INDEX_NONE };
};

/** Local-only trigger runtime state (timestamps, hold state, buffers, mode-specific sub-state). */
USTRUCT(BlueprintType)
struct FComponentLocalState_TriggerMode : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|Trigger")
	FEquipmentTriggerRuntimeState Runtime;
};

/**
 * Equipment component configuring available trigger modes on an item and hosting Core trigger runtime state.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Trigger Mode"))
struct FEquipmentComponent_TriggerMode : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_COMPONENT_STATES(FComponentState_TriggerMode, FComponentLocalState_TriggerMode)

	[[nodiscard]] virtual EEquipmentStatePersistence GetStatePersistence() const override
	{
		return EEquipmentStatePersistence::Replicated;
	}

	/** Ordered trigger modes supported by this equipment item. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger", meta = (ExcludeBaseStruct))
	TArray<TInstancedStruct<FEquipmentTriggerMode>> SupportedModes;

	/** Initial trigger mode index selected on authority when first slotted. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger", meta = (ClampMin = "0", UIMin = "0", UIMax = "8"))
	int32 DefaultModeIndex{ 0 };

	[[nodiscard]] UE_API const FEquipmentTriggerMode* GetModeAt(int32 Index) const;

	UE_API static FEquipmentTriggerOutput Evaluate(const FEquipmentTriggerMode& Mode,
		FEquipmentTriggerRuntimeState& State, const FEquipmentTriggerInput& Input);

	[[nodiscard]] virtual const UScriptStruct* GetLocalReadModelType() const override { return FEquipmentTriggerReadModel::StaticStruct(); }
	[[nodiscard]] virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(
		FConstStructView Replicated, FConstStructView Local, double ServerTime) const override
	{
		TInstancedStruct<FEquipmentLocalReadModel> Result;
		if (const auto* State{ Local.GetPtr<FComponentLocalState_TriggerMode>() })
		{
			auto& Model{ Result.InitializeAs<FEquipmentTriggerReadModel>() };
			Model.NextTriggerTime = State->Runtime.NextTriggerTime;
			Model.bTriggerHeld = State->Runtime.bTriggerHeld;
		}
		return Result;
	}

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

};

/** A preset can tune the resolved rates for one trigger without changing the shared mode. */
USTRUCT(BlueprintType, meta = (DisplayName = "Scale trigger rates"))
struct FEquipmentLocalSystem_TriggerRates : public FEquipmentLocalSystem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Trigger")
	FEquipmentComponentSelector TriggerSelector;

	UPROPERTY(EditAnywhere, Category = "Trigger", meta = (ClampMin = "0.001"))
	float TriggerRateMultiplier{ 1.f };

	UPROPERTY(EditAnywhere, Category = "Trigger", meta = (ClampMin = "0.001"))
	float ChargeRateMultiplier{ 1.f };

	[[nodiscard]] virtual bool SupportsStage(FGameplayTag Stage) const override { return Stage == EquipmentTags::Stage_PrepareTrigger; }

	virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const override
	{
		Out.Add({ FEquipmentComponent_TriggerMode::StaticStruct(), TriggerSelector });
	}

	virtual void Evaluate(FEquipmentLocalCall& Call) const override
	{
		if (auto* Rates{ Call.MutablePayload.GetPtr<FEquipmentLocalTriggerRates>() }; Rates && !Call.Inputs.IsEmpty() && Call.Inputs[0].IsBound()
			&& Call.Inputs[0].Address == Rates->Target)
		{
			Rates->TriggerRate *= TriggerRateMultiplier;
			Rates->ChargeRate *= ChargeRateMultiplier;
		}
	}
};

#undef UE_API
