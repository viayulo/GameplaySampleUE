#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"

#include "EquipmentStatTypes.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

UENUM(BlueprintType)
enum class EEquipmentStatModOp : uint8
{
	Add,
	Multiply,
	Override
};

UENUM(BlueprintType)
enum class EEquipmentStatTargetScope : uint8
{
	ExecutionHost,
	RootEquipment
};

USTRUCT(BlueprintType)
struct FEquipmentStatModifier
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stats", meta = (Categories = "Equipment.Stat"))
	FGameplayTag StatTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stats")
	EEquipmentStatTargetScope Scope{ EEquipmentStatTargetScope::ExecutionHost };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stats")
	EEquipmentStatModOp Operation{ EEquipmentStatModOp::Add };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stats")
	float Value{ 0.0f };
};

// CONTRACT: Apply operations in authored pre-order, stopping at independent execution hosts.
USTRUCT(BlueprintType, meta = (DisplayName = "Stat Modifiers"))
struct FEquipmentComponent_StatModifiers : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stats")
	TArray<FEquipmentStatModifier> Modifiers;

	[[nodiscard]] virtual bool RequiresGlobalSystem() const override { return false; }
};

struct FEquipmentCompiledStats
{
	struct FTransformValue
	{
		float Scale{ 1.0f };
		float Bias{ 0.0f };
	};

	TMap<FGameplayTag, FTransformValue> Values;

	void Add(const FEquipmentStatModifier& Mod)
	{
		auto& Entry{ Values.FindOrAdd(Mod.StatTag) };
		switch (Mod.Operation)
		{
		case EEquipmentStatModOp::Add: Entry.Bias += Mod.Value; break;
		case EEquipmentStatModOp::Multiply: Entry.Scale *= Mod.Value; Entry.Bias *= Mod.Value; break;
		case EEquipmentStatModOp::Override: Entry.Scale = 0.0f; Entry.Bias = Mod.Value; break;
		}
	}

	[[nodiscard]] float Evaluate(FGameplayTag Tag, float Base) const
	{
		const auto* Entry{ Values.Find(Tag) };
		return Entry ? Base * Entry->Scale + Entry->Bias : Base;
	}
};

#undef UE_API
