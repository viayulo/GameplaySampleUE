#include "Components/EquipmentComponent_AbilitySet.h"

#if WITH_EDITOR
#include "Abilities/GameplayAbility.h"
#include "AttributeSet.h"
#include "Containers/Set.h"
#include "GameplayEffect.h"
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_AbilitySet)

#if WITH_EDITOR
void FEquipmentComponent_AbilitySet::ValidateComponent(
	const int32 ComponentIndex,
	FDataValidationContext& Context) const
{
	for (int32 Idx = 0; Idx < Abilities.Num(); ++Idx)
	{
		const FEquipmentAbilityEntry& Entry = Abilities[Idx];
		if (!Entry.AbilityClass)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentGAS", "NullAbilityClass", "Component[{0}] (AbilitySet): Abilities[{1}].AbilityClass is null."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(Idx)));
		}

		if ((Entry.ActivationPolicy == EEquipmentAbilityActivationPolicy::OnInputPressed
			|| Entry.ActivationPolicy == EEquipmentAbilityActivationPolicy::WhileInputHeld)
			&& !Entry.ActionTag.IsValid())
		{
			Context.AddWarning(FText::Format(
				NSLOCTEXT("EquipmentGAS", "MissingAbilityActionTag", "Component[{0}] (AbilitySet): Abilities[{1}] uses input activation without an ActionTag."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(Idx)));
		}
	}

	for (int32 Idx = 0; Idx < GameplayEffects.Num(); ++Idx)
	{
		if (!GameplayEffects[Idx].EffectClass)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentGAS", "NullEffectClass", "Component[{0}] (AbilitySet): GameplayEffects[{1}].EffectClass is null."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(Idx)));
		}
	}

	TSet<const UClass*> SeenSets;
	for (int32 Idx = 0; Idx < AttributeSets.Num(); ++Idx)
	{
		const UClass* SetClass = AttributeSets[Idx].Get();
		if (!SetClass)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentGAS", "NullAttributeSet", "Component[{0}] (AbilitySet): AttributeSets[{1}] is null."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(Idx)));
			continue;
		}

		if (SeenSets.Contains(SetClass))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentGAS", "DuplicateAttributeSetInComponent", "Component[{0}] (AbilitySet): Duplicate AttributeSet class '{1}' at index {2}."),
				FText::AsNumber(ComponentIndex),
				FText::FromString(SetClass->GetName()),
				FText::AsNumber(Idx)));
		}
		else
		{
			SeenSets.Add(SetClass);
		}
	}
}
#endif // WITH_EDITOR
