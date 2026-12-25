#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "GameplayTagContainer.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

class UAbilitySystemComponent;
class UEquipmentInstance;
class UGameplayEffect;
struct FGameplayCueParameters;

/** Game-thread GAS integration for one authority action. Keep the scope until the action ends.
 *  Losing the last reference, ending the action or unslotting releases only its revocable grants.
 */
class UE_API FEquipmentGameplayEffects final : public TSharedFromThis<FEquipmentGameplayEffects>
{
public:
	/** Returns empty for a detached item, a predicting client or a pawn without an ASC. */
	[[nodiscard("Keep the scope alive for the action. Dropping the last reference releases revocable grants.")]]
	static TSharedPtr<FEquipmentGameplayEffects> Begin(UEquipmentInstance& Source);
	~FEquipmentGameplayEffects();
	FEquipmentGameplayEffects(const FEquipmentGameplayEffects&) = delete;
	FEquipmentGameplayEffects& operator=(const FEquipmentGameplayEffects&) = delete;

	[[nodiscard]] bool ExecuteCue(FGameplayTag Tag, float RawMagnitude = 0.f, float NormalizedMagnitude = 0.f);
	/** GAS removes standalone cues by tag. Reserve a distinct tag per concurrent loop on an ASC. */
	[[nodiscard]] bool StartLoop(FGameplayTag Tag, float RawMagnitude = 0.f, float NormalizedMagnitude = 0.f);
	/** Removable effects must have Stacking Type None. Leave other effects to their own lifetime. */
	[[nodiscard]] bool ApplyEffect(TSubclassOf<UGameplayEffect> Effect, float Level = 1.f,
		const FGameplayTagContainer& GrantedTags = {}, bool bRemoveOnEnd = true);
	void End();

private:
	FEquipmentGameplayEffects(UEquipmentInstance& Source, UAbilitySystemComponent& Target);
	[[nodiscard]] bool CanApply() const;
	[[nodiscard]] bool MakeCue(FGameplayTag Tag, float Raw, float Normalized, FGameplayCueParameters& Out) const;

	TWeakObjectPtr<UEquipmentInstance> Item;
	TWeakObjectPtr<UAbilitySystemComponent> ASC;
	FDelegateHandle UnslotHandle;
	TArray<FGameplayTag> Loops;
	TArray<FActiveGameplayEffectHandle> Effects;
};

#undef UE_API
