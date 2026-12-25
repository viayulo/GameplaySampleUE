#pragma once

#include "Engine/DataAsset.h"
#include "EquipmentInputTypes.h"
#include "GameplayTagContainer.h"

#include "EquipmentInputRoutingPolicy.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

struct FPropertyChangedEvent;

/**
 * Immutable data asset defining ordered pure-tag input routing rules (first match wins).
 * Supports single-wield, dual-wield, and multi-target actions without swapping input contexts.
 */
UCLASS(MinimalAPI, BlueprintType, Const)
class UEquipmentInputRoutingPolicy : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Ordered routing rules evaluated per InputTag; first matching OccupiedPointsQuery wins. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	TArray<FEquipmentInputRouteRule> Rules;

	//~ Begin UObject Interface
	UE_API virtual void PostLoad() override;
#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	//~ End UObject Interface

	/** Rebuilds the InputTag -> ordered rule index lookup. */
	UE_API void CompileRules() const;

	/** Returns the first matching rule for InputTag given OccupiedPoints, or nullptr if none matches. */
	[[nodiscard]] UE_API const FEquipmentInputRouteRule* ResolveRule(FGameplayTag InputTag, const FGameplayTagContainer& OccupiedPoints) const;

private:
	mutable TMap<FGameplayTag, TArray<int32>> CompiledRulesByInputTag;
	mutable bool bCompiled{ false };
};

#undef UE_API
