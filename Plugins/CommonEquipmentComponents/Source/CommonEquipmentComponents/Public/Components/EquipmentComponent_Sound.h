#pragma once

#include "Containers/Map.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentComponent.h"
#include "EquipmentLocalSystem.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentComponent_Sound.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class USoundBase;

USTRUCT(BlueprintType)
struct FEquipmentSoundEntry
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TMap<FName, TObjectPtr<USoundBase>> Variants;

	/** Owner-only by default. Spatial sounds wait for a confirmed live multicast. */
	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	bool bSpatial{};
};

USTRUCT()
struct FEquipmentSoundSignalPayload : public FEquipmentSignalPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FName VariantId;
};

USTRUCT(BlueprintType, meta = (DisplayName = "Equipment sound"))
struct FEquipmentComponent_Sound : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Sound", meta = (Categories = "Equipment.Stage"))
	TMap<FGameplayTag, FEquipmentSoundEntry> Entries;
};

/** Edit the selected default request in place. Later steps cannot resurrect a suppressed sound by accident. */
USTRUCT(BlueprintType, meta = (DisplayName = "Adjust equipment sound"))
struct FEquipmentLocalSystem_Sound : public FEquipmentLocalSystem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Sound")
	FEquipmentComponentSelector SoundSelector;

	UPROPERTY(EditAnywhere, Category = "Sound")
	bool bSuppress{};

	/** None preserves the current selection. Missing variants use the configured base sound. */
	UPROPERTY(EditAnywhere, Category = "Sound", meta = (EditCondition = "!bSuppress"))
	FName VariantId;

	UPROPERTY(EditAnywhere, Category = "Sound")
	bool bRequireItemBalance{};

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (EditCondition = "bRequireItemBalance"))
	FEquipmentComponentSelector ResourceSelector;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (EditCondition = "bRequireItemBalance", ClampMin = "0"))
	float MinimumAmount{ 1.f };

	[[nodiscard]] virtual bool SupportsStage(FGameplayTag Stage) const override
	{
		return FEquipmentLocalStageTraits::Resolve(Stage).DeliveryPolicy != EEquipmentStageDeliveryPolicy::SynchronousEvaluation;
	}

	UE_API virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const override;
	UE_API virtual void Evaluate(FEquipmentLocalCall& Call) const override;
};

#undef UE_API
