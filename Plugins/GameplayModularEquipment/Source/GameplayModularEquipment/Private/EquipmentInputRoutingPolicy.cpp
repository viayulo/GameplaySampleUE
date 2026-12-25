#include "EquipmentInputRoutingPolicy.h"

#if WITH_EDITOR
#include "UObject/UnrealType.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentInputRoutingPolicy)

void UEquipmentInputRoutingPolicy::PostLoad()
{
	Super::PostLoad();
	CompileRules();
}

#if WITH_EDITOR
void UEquipmentInputRoutingPolicy::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	CompileRules();
}
#endif

void UEquipmentInputRoutingPolicy::CompileRules() const
{
	CompiledRulesByInputTag.Reset();
	for (int32 Index = 0; Index < Rules.Num(); ++Index)
	{
		const FEquipmentInputRouteRule& Rule = Rules[Index];
		if (!Rule.InputTag.IsValid())
		{
			continue;
		}
		CompiledRulesByInputTag.FindOrAdd(Rule.InputTag).Add(Index);
	}
	bCompiled = true;
}

const FEquipmentInputRouteRule* UEquipmentInputRoutingPolicy::ResolveRule(
	const FGameplayTag InputTag,
	const FGameplayTagContainer& OccupiedPoints) const
{
	if (!InputTag.IsValid())
	{
		return nullptr;
	}

	if (!bCompiled)
	{
		CompileRules();
	}

	const TArray<int32>* CandidateIndices = CompiledRulesByInputTag.Find(InputTag);
	if (!CandidateIndices)
	{
		return nullptr;
	}

	for (const int32 RuleIdx : *CandidateIndices)
	{
		if (!Rules.IsValidIndex(RuleIdx))
		{
			continue;
		}

		const FEquipmentInputRouteRule& Rule = Rules[RuleIdx];
		if (Rule.OccupiedPointsQuery.IsEmpty() || Rule.OccupiedPointsQuery.Matches(OccupiedPoints))
		{
			return &Rule;
		}
	}

	return nullptr;
}
