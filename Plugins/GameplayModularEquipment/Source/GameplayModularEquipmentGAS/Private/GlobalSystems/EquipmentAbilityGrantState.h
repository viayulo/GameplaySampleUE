#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "EquipmentComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentAbilityGrantState.generated.h"

class UAbilitySystemComponent;
class UAttributeSet;
class UEquipmentManagerComponent;

/** Per-instance GAS integration state. The instance traces spawned sets while a grant is live. */
USTRUCT()
struct FComponentLocalState_AbilitySet : public FEquipmentComponentState
{
	GENERATED_BODY()

	TArray<FGameplayAbilitySpecHandle> GrantedAbilityHandles;
	TArray<bool> GrantedAbilityCancelFlags;
	TArray<FActiveGameplayEffectHandle> GrantedEffectHandles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAttributeSet>> GrantedAttributeSets;

	TWeakObjectPtr<UAbilitySystemComponent> GrantedASC;
	bool bIsGranted{ false };

	/** The pawn may have lost its PlayerState by the time the old controller's inputs are canceled. */
	TWeakObjectPtr<UAbilitySystemComponent> LastInputASC;
	TWeakObjectPtr<UEquipmentManagerComponent> BoundManager;
	FDelegateHandle TriggerModeChangingHandle;
};
