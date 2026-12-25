#pragma once

#include "Containers/Array.h"
#include "EquipmentComponent.h"
#include "EquipmentLocalSystem.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentLocalProjectionTestTypes.generated.h"

// Deliberately hostile third-party schemas. No plugin code knows these types.
USTRUCT()
struct FSampleUnsafeLocalLeaf
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Objects;
};

USTRUCT()
struct FSampleUnsafeLocalStage : public FEquipmentStagePayload
{
	GENERATED_BODY()

	UPROPERTY()
	FSampleUnsafeLocalLeaf Nested;
};

USTRUCT()
struct FSampleUnsafeLocalSignal : public FEquipmentSignalPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FSampleUnsafeLocalLeaf Nested;
};

USTRUCT()
struct FSampleUnsafeReadModel : public FEquipmentLocalReadModel
{
	GENERATED_BODY()

	UPROPERTY()
	FSampleUnsafeLocalLeaf Nested;
};

USTRUCT(meta = (Hidden))
struct FSampleUnsafeLocalComponent : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }
	virtual const UScriptStruct* GetLocalReadModelType() const override { return FSampleUnsafeReadModel::StaticStruct(); }

	virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(
		FConstStructView, FConstStructView, double) const override
	{
		TInstancedStruct<FEquipmentLocalReadModel> Result;
		Result.InitializeAs<FSampleUnsafeReadModel>();
		return Result;
	}
};

USTRUCT()
struct FSampleMeleeSwing : public FEquipmentStagePayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Strength{};

	UPROPERTY()
	TArray<FInstancedStruct> Details;
};

USTRUCT()
struct FSampleMeleeHit : public FEquipmentSignalPayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Value{};

	UPROPERTY()
	int32 EarlierHits{};
};

USTRUCT(meta = (Hidden))
struct FSampleMeleeStep : public FEquipmentLocalSystem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Ordinal{};

	UPROPERTY()
	FInstancedStruct AuthoredValue;

	UPROPERTY()
	bool bReadUnsafeModel{};

	UPROPERTY()
	bool bEmitUnsafeSignal{};

	virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const override;
	virtual void Evaluate(FEquipmentLocalCall& Call) const override;
};

USTRUCT(meta = (Hidden))
struct FSampleProjectedRateStep : public FEquipmentLocalSystem
{
	GENERATED_BODY()

	virtual void DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const override;
	virtual void Evaluate(FEquipmentLocalCall& Call) const override;
};
