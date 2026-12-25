#include "GlobalSystems/EquipmentGlobalSystem_AbilitySet.h"

#include "EquipmentComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AttributeSet.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/Set.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "GlobalSystems/EquipmentAbilityGrantState.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Pawn.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GameplayModularEquipmentGASModule.h"
#include "GameplayPrediction.h"
#include "Logging/StructuredLog.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Templates/Casts.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/EquipmentDebugTypes.h"
#endif
#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_AbilitySet)

const UScriptStruct* FEquipmentComponent_AbilitySet::GetLocalStateType() const
{
	return FComponentLocalState_AbilitySet::StaticStruct();
}

namespace UE::Equipment::GAS::Private
{
	static void ForwardSpecInput(
		UAbilitySystemComponent& ASC,
		FGameplayAbilitySpec& Spec,
		const UEquipmentInstance& Source,
		const EAbilityGenericReplicatedEvent::Type EventType)
	{
		// GAS itself reads Spec while iterating ability callbacks. Defer structural edits
		// until that iteration ends, then only notify the original, still-live activations.
		const FGameplayAbilitySpecHandle Handle{ Spec.Handle };
		struct FRecipient
		{
			TWeakObjectPtr<UGameplayAbility> Ability;
			FPredictionKey Key;
		};
		TArray<FRecipient, TInlineAllocator<1>> Recipients;
		{
			FScopedAbilityListLock Lock{ ASC };
			const auto RememberActivation{ [&Recipients](UGameplayAbility* Ability)
			{
				if (Ability && Ability->IsActive())
				{
					Recipients.Add({ Ability, Ability->GetCurrentActivationInfo().GetActivationPredictionKey() });
				}
			} };
			if (auto* Primary{ Spec.GetPrimaryInstance() })
			{
				RememberActivation(Primary);
			}
			else
			{
				for (auto* Ability : Spec.GetAbilityInstances())
				{
					RememberActivation(Ability);
				}
			}
			if (EventType == EAbilityGenericReplicatedEvent::InputPressed)
			{
				ASC.AbilitySpecInputPressed(Spec);
			}
			else
			{
				ASC.AbilitySpecInputReleased(Spec);
			}
		}
		for (const FRecipient& Recipient : Recipients)
		{
			const auto* Current{ ASC.FindAbilitySpecFromHandle(Handle, EConsiderPending::None) };
			if (!Current || !Current->IsActive() || !UEquipmentAbilityGrantRegistry::Owns(ASC, Handle, Source))
			{
				break;
			}
			const auto* Ability{ Recipient.Ability.Get() };
			if (Ability && Ability->IsActive() && Ability->GetCurrentAbilitySpecHandle() == Handle
				&& Ability->GetCurrentActivationInfo().GetActivationPredictionKey() == Recipient.Key)
			{
				ASC.InvokeReplicatedEvent(EventType, Handle, Recipient.Key);
			}
		}
	}

	[[nodiscard]] static bool TryResolveAbilityEntryPolicy(
		const FEquipmentComponent_AbilitySet& Comp,
		const FGameplayAbilitySpec& Spec,
		const FGameplayTag ActionTag,
		EEquipmentAbilityActivationPolicy& OutPolicy)
	{
		const UClass* SpecAbilityClass = Spec.Ability ? Spec.Ability->GetClass() : nullptr;
		for (const FEquipmentAbilityEntry& Entry : Comp.Abilities)
		{
			if (Entry.ActionTag == ActionTag && Entry.AbilityClass && SpecAbilityClass == Entry.AbilityClass.Get())
			{
				OutPolicy = Entry.ActivationPolicy;
				return true;
			}
		}

		return false;
	}
} // namespace UE::Equipment::GAS::Private

const UScriptStruct* UEquipmentGlobalSystem_AbilitySet::GetTargetComponentType() const
{
	return FEquipmentComponent_AbilitySet::StaticStruct();
}

EEquipmentActionInputRole UEquipmentGlobalSystem_AbilitySet::GetActionInputRole(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const FGameplayTag ActionTag, int32& OutInputPriority) const
{
	const auto* Data{ ComponentData.GetPtr<FEquipmentComponent>() };
	OutInputPriority = Data ? Data->InputPriority : 0;
	const FEquipmentComponent_AbilitySet* Comp{ ComponentData.GetPtr<FEquipmentComponent_AbilitySet>() };
	if (!Comp || !ActionTag.IsValid())
	{
		return EEquipmentActionInputRole::None;
	}

	// PlayerState and ability grants can arrive later on the owner. Only execution needs the ASC.
	for (const FEquipmentAbilityEntry& Entry : Comp->Abilities)
	{
		if (Entry.ActionTag == ActionTag && Entry.AbilityClass != nullptr)
		{
			return EEquipmentActionInputRole::Consumer;
		}
	}

	return EEquipmentActionInputRole::None;
}

EEquipmentInputNetPolicy UEquipmentGlobalSystem_AbilitySet::GetInputNetPolicy(
	FConstStructView ComponentData,
	FGameplayTag ActionTag) const
{
	return EEquipmentInputNetPolicy::LocalOnly;
}

void UEquipmentGlobalSystem_AbilitySet::OnSlotted(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!Comp || !LocalState)
	{
		return;
	}

	if (UEquipmentManagerComponent* Manager = Context.Manager)
	{
		if (LocalState->TriggerModeChangingHandle.IsValid())
		{
			if (UEquipmentManagerComponent* PrevMgr = LocalState->BoundManager.Get())
			{
				PrevMgr->OnTriggerModeChanging.Remove(LocalState->TriggerModeChangingHandle);
			}
			LocalState->TriggerModeChangingHandle.Reset();
		}

		const TWeakObjectPtr<UEquipmentInstance> WeakInst(&Context.Instance);
		const EEquipmentTriggerModeChangePolicy SwitchPolicy = Comp->TriggerModeChangePolicy;

		LocalState->BoundManager = Manager;
		LocalState->TriggerModeChangingHandle = Manager->OnTriggerModeChanging.AddLambda(
			[WeakInst, SwitchPolicy](
				UEquipmentInstance& TargetInstance,
				int32 ChangedIndex,
				int32 /*OldModeIndex*/,
				int32 /*NewModeIndex*/,
				bool& bOutBlock)
			{
				UEquipmentInstance* Inst = WeakInst.Get();
				if (!Inst || &TargetInstance != Inst || SwitchPolicy == EEquipmentTriggerModeChangePolicy::AllowSwitchWhileTriggered)
				{
					return;
				}

				UAbilitySystemComponent* ASC = ResolveASC(Inst->GetOwnerPawn());
				if (!ASC)
				{
					return;
				}

				TArray<FGameplayAbilitySpecHandle> ActiveFireHandles;
				for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
				{
					if (!UEquipmentAbilityGrantRegistry::Owns(*ASC, Spec.Handle, *Inst) || !Spec.IsActive()) { continue; }
					const auto* Primary{ Spec.GetPrimaryInstance() };
					const auto* Fire{ Cast<UGameplayAbility_EquipmentTrigger>(Primary ? Primary : Spec.Ability.Get()) };
					if (Fire && Inst->ResolveTriggerIndex(Fire->GetTriggerSelector()) == ChangedIndex)
					{
						ActiveFireHandles.Add(Spec.Handle);
					}
				}

				if (ActiveFireHandles.IsEmpty())
				{
					return;
				}

				if (SwitchPolicy == EEquipmentTriggerModeChangePolicy::BlockSwitchWhileTriggered)
				{
					bOutBlock = true;
				}
				else if (SwitchPolicy == EEquipmentTriggerModeChangePolicy::CancelTriggerAbilityOnSwitch)
				{
					for (const FGameplayAbilitySpecHandle& Handle : ActiveFireHandles)
					{
						ASC->CancelAbilityHandle(Handle);
					}
				}
			});
	}

	if (Context.HasAuthority() && Comp->GrantPolicy == EEquipmentGrantPolicy::WhileSlotted)
	{
		GrantAbilitySet(Context, *Comp, *LocalState);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnModuleDeactivated(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	if (auto* ASC{ ResolveASC(Context.GetOwnerPawn()) })
	{
		CancelItemActions(*ASC, Context.Instance, false);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!LocalState)
	{
		return;
	}

	UAbilitySystemComponent* PreviousASC{ LocalState->bIsGranted ? LocalState->GrantedASC.Get() : LocalState->LastInputASC.Get() };
	if (auto* ASC{ PreviousASC ? PreviousASC : ResolveASC(Context.GetOwnerPawn()) })
	{
		CancelItemActions(*ASC, Context.Instance, /*bStowing=*/false);
	}
	LocalState->LastInputASC.Reset();
	if (LocalState->TriggerModeChangingHandle.IsValid())
	{
		if (UEquipmentManagerComponent* BoundMgr = LocalState->BoundManager.Get())
		{
			BoundMgr->OnTriggerModeChanging.Remove(LocalState->TriggerModeChangingHandle);
		}
		LocalState->TriggerModeChangingHandle.Reset();
		LocalState->BoundManager.Reset();
	}

	if (Context.HasAuthority() && LocalState->bIsGranted)
	{
		RevokeAbilitySet(Context, *LocalState);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnEquipped(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!Comp || !LocalState)
	{
		return;
	}

	if (Context.HasAuthority() && Comp->GrantPolicy == EEquipmentGrantPolicy::WhileEquipped)
	{
		GrantAbilitySet(Context, *Comp, *LocalState);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnUnequipBegin(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!Comp || !LocalState)
	{
		return;
	}

	if (Context.HasAuthority() || Context.IsLocallyControlled())
	{
		if (UAbilitySystemComponent* ASC = ResolveASC(Context.GetOwnerPawn()))
		{
			CancelItemActions(*ASC, Context.Instance, /*bStowing=*/true);
		}
	}

	if (Context.HasAuthority() && Comp->GrantPolicy == EEquipmentGrantPolicy::WhileEquipped && LocalState->bIsGranted)
	{
		RevokeAbilitySet(Context, *LocalState);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnUnequipped(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!Comp || !LocalState)
	{
		return;
	}

	if (Context.HasAuthority() && Comp->GrantPolicy == EEquipmentGrantPolicy::WhileEquipped && LocalState->bIsGranted)
	{
		RevokeAbilitySet(Context, *LocalState);
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnOwnerControllerChanged(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	if (!Comp || !LocalState)
	{
		return;
	}

	// Delayed shots and reloads can outlive input release, even with an unchanged pawn ASC.
	UAbilitySystemComponent* CurrentASC{ ResolveASC(Context.GetOwnerPawn()) };
	UAbilitySystemComponent* PreviousASC{ LocalState->bIsGranted ? LocalState->GrantedASC.Get() : LocalState->LastInputASC.Get() };
	LocalState->LastInputASC.Reset();
	if (UAbilitySystemComponent* ActionASC{ PreviousASC ? PreviousASC : CurrentASC })
	{
		CancelItemActions(*ActionASC, Context.Instance, /*bStowing=*/false);
	}
	if (!Context.HasAuthority())
	{
		return;
	}

	if (LocalState->bIsGranted && LocalState->GrantedASC.Get() != CurrentASC)
	{
		RevokeAbilitySet(Context, *LocalState);
	}

	if (!LocalState->bIsGranted && CurrentASC)
	{
		bool bShouldGrant = (Comp->GrantPolicy == EEquipmentGrantPolicy::WhileSlotted);
		if (!bShouldGrant && Comp->GrantPolicy == EEquipmentGrantPolicy::WhileEquipped && Context.Manager)
		{
			FEquipmentSlotStateSnapshot SlotState;
			if (Context.Manager->GetEffectiveSlotState(Context.SlotTag, SlotState))
			{
				bShouldGrant = (SlotState.ActivationState == EEquipmentSlotActivation::Equipped);
			}
		}

		if (bShouldGrant)
		{
			GrantAbilitySet(Context, *Comp, *LocalState);
		}
	}
}

void UEquipmentGlobalSystem_AbilitySet::OnActionInput(
	const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData,
	const FGameplayTag ActionTag,
	const EEquipmentInputEvent InputEvent) const
{
	const FEquipmentComponent_AbilitySet* Comp = ComponentData.GetPtr<FEquipmentComponent_AbilitySet>();
	if (!Comp || !ActionTag.IsValid())
	{
		return;
	}

	FComponentLocalState_AbilitySet* LocalState{ Context.GetLocalState<FComponentLocalState_AbilitySet>() };
	const bool bCancelPrevious{ InputEvent == EEquipmentInputEvent::Canceled && LocalState && LocalState->LastInputASC.IsValid() };
	UAbilitySystemComponent* ASC{ bCancelPrevious ? LocalState->LastInputASC.Get() : ResolveASC(Context.GetOwnerPawn()) };
	if (!ASC)
	{
		return;
	}

	struct FMatchedSpecEntry
	{
		FGameplayAbilitySpecHandle Handle;
		EEquipmentAbilityActivationPolicy Policy = EEquipmentAbilityActivationPolicy::OnInputPressed;
	};

	TArray<FMatchedSpecEntry> MatchedSpecs;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (!UEquipmentAbilityGrantRegistry::Owns(*ASC, Spec.Handle, Context.Instance, Context.ComponentIndex) || !Spec.GetDynamicSpecSourceTags().HasTagExact(ActionTag))
		{
			continue;
		}

		EEquipmentAbilityActivationPolicy Policy = EEquipmentAbilityActivationPolicy::OnInputPressed;
		if (!UE::Equipment::GAS::Private::TryResolveAbilityEntryPolicy(*Comp, Spec, ActionTag, Policy))
		{
			continue;
		}

		MatchedSpecs.Add({ Spec.Handle, Policy });
	}

	if (MatchedSpecs.IsEmpty())
	{
		return;
	}
	if (LocalState && (InputEvent == EEquipmentInputEvent::Pressed || InputEvent == EEquipmentInputEvent::Held))
	{
		LocalState->LastInputASC = ASC;
	}

	for (const FMatchedSpecEntry& Matched : MatchedSpecs)
	{
		FGameplayAbilitySpec* Spec{ ASC->FindAbilitySpecFromHandle(Matched.Handle, EConsiderPending::None) };
		if (!Spec || !UEquipmentAbilityGrantRegistry::Owns(*ASC, Spec->Handle, Context.Instance, Context.ComponentIndex))
		{
			continue;
		}

		switch (InputEvent)
		{
		case EEquipmentInputEvent::Pressed:
			if (Spec->IsActive())
			{
				UE::Equipment::GAS::Private::ForwardSpecInput(*ASC, *Spec, Context.Instance, EAbilityGenericReplicatedEvent::InputPressed);
			}
			else if (Matched.Policy == EEquipmentAbilityActivationPolicy::OnInputPressed
				|| Matched.Policy == EEquipmentAbilityActivationPolicy::WhileInputHeld)
			{
				Spec->InputPressed = true;
				const bool bActivated = ASC->TryActivateAbility(Spec->Handle);
				if (!bActivated)
				{
					if (FGameplayAbilitySpec* Refetched = ASC->FindAbilitySpecFromHandle(Matched.Handle))
					{
						if (!Refetched->IsActive())
						{
							Refetched->InputPressed = false;
						}
					}
				}
			}
			break;

		case EEquipmentInputEvent::Held:
			if (Matched.Policy == EEquipmentAbilityActivationPolicy::WhileInputHeld && !Spec->IsActive())
			{
				Spec->InputPressed = true;
				const bool bActivated = ASC->TryActivateAbility(Spec->Handle);
				if (!bActivated)
				{
					if (FGameplayAbilitySpec* Refetched = ASC->FindAbilitySpecFromHandle(Matched.Handle))
					{
						if (!Refetched->IsActive())
						{
							Refetched->InputPressed = false;
						}
					}
				}
			}
			break;

		case EEquipmentInputEvent::Released:
		case EEquipmentInputEvent::Canceled:
			if (InputEvent == EEquipmentInputEvent::Canceled && Spec->Ability && Spec->Ability->IsA<UGameplayAbility_EquipmentTrigger>())
			{
				// A synthetic cancellation must not fire a charged or binary trigger on release.
				Spec->InputPressed = false;
				if (Spec->IsActive())
				{
					ASC->CancelAbilityHandle(Matched.Handle);
				}
				break;
			}
			UE::Equipment::GAS::Private::ForwardSpecInput(*ASC, *Spec, Context.Instance, EAbilityGenericReplicatedEvent::InputReleased);
			break;

		default:
			break;
		}
	}
}

UAbilitySystemComponent* UEquipmentGlobalSystem_AbilitySet::ResolveASC(const AActor* OwnerActor)
{
	return OwnerActor ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OwnerActor) : nullptr;
}

FGameplayAbilitySpecHandle UEquipmentGlobalSystem_AbilitySet::GiveEquipmentAbility(UAbilitySystemComponent& ASC,
	UEquipmentInstance& Source, FGameplayAbilitySpec Spec, int32 ComponentIndex)
{
	Spec.SourceObject = Source.GetRootInstance();
	Spec.InputID = INDEX_NONE;
	if (!Spec.Ability || !UEquipmentAbilityGrantRegistry::Install(ASC, Source, Spec.Handle, ComponentIndex)) { return {}; }
	const auto Given{ ASC.GiveAbility(Spec) };
	if (!Given.IsValid()) { UEquipmentAbilityGrantRegistry::Remove(ASC, Spec.Handle, Source.GetOwningManager()); }
	return Given;
}

void UEquipmentGlobalSystem_AbilitySet::GrantAbilitySet(
	const FEquipmentGlobalContext& Context,
	const FEquipmentComponent_AbilitySet& Comp,
	FComponentLocalState_AbilitySet& LocalState)
{
	if (LocalState.bIsGranted)
	{
		return;
	}

	UAbilitySystemComponent* ASC = ResolveASC(Context.GetOwnerPawn());
	if (!ASC)
	{
		return;
	}

	LocalState.GrantedASC = ASC;
	LocalState.bIsGranted = true;

	// Grant AttributeSets first so attributes exist before GEs and abilities apply.
	for (const TSubclassOf<UAttributeSet>& SetClass : Comp.AttributeSets)
	{
		if (!SetClass)
		{
			continue;
		}

		bool bAlreadyPresent = false;
		for (const UAttributeSet* ExistingSet : ASC->GetSpawnedAttributes())
		{
			if (ExistingSet && ExistingSet->GetClass() == SetClass.Get())
			{
				bAlreadyPresent = true;
				break;
			}
		}

		if (bAlreadyPresent)
		{
			UE_LOG(LogEquipmentGAS, Error,
				TEXT("UEquipmentGlobalSystem_AbilitySet: Refusing to grant duplicate AttributeSet '%s' onto ASC '%s' from instance '%s'."),
				*SetClass->GetName(),
				*ASC->GetName(),
				*Context.Instance.GetName());
			continue;
		}

		UObject* SetOuter = ASC->GetOwner() ? static_cast<UObject*>(ASC->GetOwner()) : static_cast<UObject*>(ASC);
		UAttributeSet* NewSet = NewObject<UAttributeSet>(SetOuter, SetClass);
		if (NewSet)
		{
			ASC->AddSpawnedAttribute(NewSet);
			LocalState.GrantedAttributeSets.Add(NewSet);
		}
	}

	// Apply GameplayEffects.
	for (const FEquipmentGameplayEffectEntry& Entry : Comp.GameplayEffects)
	{
		if (!Entry.EffectClass)
		{
			continue;
		}
		// GAS can reuse a handle and replace its context even when a capped stack gains nothing.
		if (Entry.EffectClass.GetDefaultObject()->GetStackingType() != EGameplayEffectStackingType::None)
		{
			UE_LOGFMT(LogEquipmentGAS, Warning, "Skipping stacking AbilitySet effect {Effect}. Revocable grants require Stacking Type None.",
				Entry.EffectClass->GetName());
			continue;
		}

		FGameplayEffectContextHandle EffectContext = ASC->MakeEffectContext();
		EffectContext.AddSourceObject(Context.Instance.GetRootInstance());
		const FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(Entry.EffectClass, Entry.EffectLevel, EffectContext);
		if (SpecHandle.IsValid() && SpecHandle.Data.IsValid())
		{
			const FActiveGameplayEffectHandle ActiveHandle = ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
			if (ActiveHandle.IsValid())
			{
				LocalState.GrantedEffectHandles.Add(ActiveHandle);
			}
		}
	}

	// Grant GameplayAbilities with SourceObject + DynamicSpecSourceTags (never InputID).
	TArray<FGameplayAbilitySpecHandle> OnGrantHandles;
	for (const FEquipmentAbilityEntry& Entry : Comp.Abilities)
	{
		if (!Entry.AbilityClass)
		{
			continue;
		}

		FGameplayAbilitySpec AbilitySpec(Entry.AbilityClass, FMath::Max(1, Entry.AbilityLevel), INDEX_NONE, Context.Instance.GetRootInstance());
		if (Entry.ActionTag.IsValid())
		{
			AbilitySpec.GetDynamicSpecSourceTags().AddTag(Entry.ActionTag);
		}

		const FGameplayAbilitySpecHandle GrantedHandle = GiveEquipmentAbility(*ASC, Context.Instance, MoveTemp(AbilitySpec), Context.ComponentIndex);
		if (GrantedHandle.IsValid())
		{
			LocalState.GrantedAbilityHandles.Add(GrantedHandle);
			LocalState.GrantedAbilityCancelFlags.Add(Entry.bCancelOnRemove);
			if (Entry.ActivationPolicy == EEquipmentAbilityActivationPolicy::OnGrant)
			{
				OnGrantHandles.Add(GrantedHandle);
			}
		}
	}

	for (const FGameplayAbilitySpecHandle& Handle : OnGrantHandles)
	{
		ASC->TryActivateAbility(Handle);
	}
}

void UEquipmentGlobalSystem_AbilitySet::RevokeAbilitySet(
	const FEquipmentGlobalContext& Context,
	FComponentLocalState_AbilitySet& LocalState)
{
	if (!LocalState.bIsGranted)
	{
		return;
	}

	UAbilitySystemComponent* ASC = LocalState.GrantedASC.Get();
	if (!ASC)
	{
		ASC = ResolveASC(Context.GetOwnerPawn());
	}

	if (ASC)
	{
		for (int32 Idx = LocalState.GrantedAbilityHandles.Num() - 1; Idx >= 0; --Idx)
		{
			const FGameplayAbilitySpecHandle Handle = LocalState.GrantedAbilityHandles[Idx];
			const bool bCancel = LocalState.GrantedAbilityCancelFlags.IsValidIndex(Idx)
				? LocalState.GrantedAbilityCancelFlags[Idx]
				: true;

			if (Handle.IsValid())
			{
				if (bCancel)
				{
					ASC->CancelAbilityHandle(Handle);
					ASC->ClearAbility(Handle);
				}
				else
				{
					ASC->SetRemoveAbilityOnEnd(Handle);
				}
				UEquipmentAbilityGrantRegistry::Remove(*ASC, Handle, Context.Instance.GetOwningManager());
			}
		}

		for (int32 Idx = LocalState.GrantedEffectHandles.Num() - 1; Idx >= 0; --Idx)
		{
			const FActiveGameplayEffectHandle EffectHandle = LocalState.GrantedEffectHandles[Idx];
			if (EffectHandle.IsValid())
			{
				ASC->RemoveActiveGameplayEffect(EffectHandle);
			}
		}

		for (int32 Idx = LocalState.GrantedAttributeSets.Num() - 1; Idx >= 0; --Idx)
		{
			if (UAttributeSet* Set = LocalState.GrantedAttributeSets[Idx].Get())
			{
				ASC->RemoveSpawnedAttribute(Set);
			}
		}
	}

	LocalState.GrantedAbilityHandles.Reset();
	LocalState.GrantedAbilityCancelFlags.Reset();
	LocalState.GrantedEffectHandles.Reset();
	LocalState.GrantedAttributeSets.Reset();
	LocalState.GrantedASC.Reset();
	LocalState.bIsGranted = false;
}

void UEquipmentGlobalSystem_AbilitySet::CancelItemActions(
	UAbilitySystemComponent& ASC,
	const UEquipmentInstance& Instance,
	const bool bStowing)
{
	TArray<FGameplayAbilitySpecHandle> HandlesToCancel;
	for (FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
	{
		if (!UEquipmentAbilityGrantRegistry::Owns(ASC, Spec.Handle, Instance) || !Spec.Ability)
		{
			continue;
		}
		const auto* Reload{ Cast<UGameplayAbility_EquipmentReload>(Spec.Ability.Get()) };
		if (Spec.Ability->IsA<UGameplayAbility_EquipmentTrigger>() || (Reload && (!bStowing || !Reload->CanReloadWhileStowed())))
		{
			Spec.InputPressed = false;
			if (Spec.IsActive())
			{
				HandlesToCancel.Add(Spec.Handle);
			}
		}
	}

	for (const FGameplayAbilitySpecHandle& Handle : HandlesToCancel)
	{
		ASC.CancelAbilityHandle(Handle);
	}
}

#if WITH_EDITOR
void UEquipmentGlobalSystem_AbilitySet::ValidateBinding(const UEquipmentDefinition& Owner, int32 ComponentIndex, FDataValidationContext& Context) const
{
	const auto& Settings{ Owner.GetComponentAt(ComponentIndex).Get<FEquipmentComponent_AbilitySet>() };
	for (int32 Idx{}; Idx < Settings.Abilities.Num(); ++Idx)
	{
		const auto& AbilityClass{ Settings.Abilities[Idx].AbilityClass };
		if (const auto* Fire{ Cast<UGameplayAbility_EquipmentTrigger>(AbilityClass.GetDefaultObject()) })
		{
			Owner.ValidateComponentSelector(Context,
				FString::Printf(TEXT("Components[%d].Abilities[%d].TriggerSelector"), ComponentIndex, Idx),
				FEquipmentComponent_TriggerMode::StaticStruct(), Fire->GetTriggerSelector());
		}
	}
	for (int32 Idx{}; Idx < Settings.GameplayEffects.Num(); ++Idx)
	{
		const auto& Effect{ Settings.GameplayEffects[Idx].EffectClass };
		if (Effect && Effect.GetDefaultObject()->GetStackingType() != EGameplayEffectStackingType::None)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentGAS", "SharedEffectHandle", "Component[{0}] (AbilitySet): GameplayEffects[{1}] requires Stacking Type None so each grant can be revoked independently."),
				FText::AsNumber(ComponentIndex), FText::AsNumber(Idx)));
		}
	}

	TSet<const UClass*> SeenSets;
	for (const auto& Set : Settings.AttributeSets) { if (Set) { SeenSets.Add(Set.Get()); } }

	// Detect AttributeSet collisions across multiple AbilitySet components on the same Definition.
	for (int32 OtherIdx = 0; OtherIdx < ComponentIndex; ++OtherIdx)
	{
		const FEquipmentComponent_AbilitySet* OtherComp = Owner.Components.IsValidIndex(OtherIdx)
			? Owner.Components[OtherIdx].GetPtr<FEquipmentComponent_AbilitySet>()
			: nullptr;
		if (!OtherComp)
		{
			continue;
		}

		for (const TSubclassOf<UAttributeSet>& OtherSet : OtherComp->AttributeSets)
		{
			if (OtherSet && SeenSets.Contains(OtherSet.Get()))
			{
				Context.AddError(FText::Format(
					NSLOCTEXT("EquipmentGAS", "DuplicateAttributeSetAcrossComponents", "Component[{0}] (AbilitySet): AttributeSet '{1}' duplicates Component[{2}] on the same Definition."),
					FText::AsNumber(ComponentIndex),
					FText::FromString(OtherSet->GetName()),
					FText::AsNumber(OtherIdx)));
			}
		}
	}
}
#endif // WITH_EDITOR

#if WITH_GAMEPLAY_DEBUGGER
namespace UE::Equipment::GAS::Private
{
	[[nodiscard]] static const TCHAR* GrantPolicyToString(const EEquipmentGrantPolicy Policy)
	{
		switch (Policy)
		{
		case EEquipmentGrantPolicy::WhileSlotted:  return TEXT("WhileSlotted");
		case EEquipmentGrantPolicy::WhileEquipped: return TEXT("WhileEquipped");
		default:                                   return TEXT("Unknown");
		}
	}

	[[nodiscard]] static const TCHAR* ModeChangePolicyToString(const EEquipmentTriggerModeChangePolicy Policy)
	{
		switch (Policy)
		{
		case EEquipmentTriggerModeChangePolicy::BlockSwitchWhileTriggered:    return TEXT("BlockWhileFiring");
		case EEquipmentTriggerModeChangePolicy::CancelTriggerAbilityOnSwitch: return TEXT("CancelFireOnSwitch");
		case EEquipmentTriggerModeChangePolicy::AllowSwitchWhileTriggered:    return TEXT("AllowWhileFiring");
		default:                                                           return TEXT("Unknown");
		}
	}

	[[nodiscard]] static FString FormatSpecLine(const FGameplayAbilitySpec& Spec)
	{
		const FString ClassName = Spec.Ability ? Spec.Ability->GetClass()->GetName() : TEXT("<null>");
		const FString TagsStr = Spec.GetDynamicSpecSourceTags().IsEmpty()
			? TEXT("none")
			: Spec.GetDynamicSpecSourceTags().ToStringSimple();
		const TCHAR* ActiveColor = Spec.IsActive() ? TEXT("{green}ACTIVE") : TEXT("{grey}idle");
		const TCHAR* PressedText = Spec.InputPressed ? TEXT(" {cyan}[Pressed]") : TEXT("");

		return FString::Printf(
			TEXT("    {white}%s {grey}Lv:%d Tag:%s %s%s"),
			*ClassName,
			Spec.Level,
			*TagsStr,
			ActiveColor,
			PressedText);
	}
} // namespace UE::Equipment::GAS::Private

FString UEquipmentGlobalSystem_AbilitySet::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const auto& Settings{ Config.Get<FEquipmentComponent_AbilitySet>() };
	using namespace UE::Equipment::GAS::Private;

	const FComponentLocalState_AbilitySet* LocalState = Context.GetLocalState<FComponentLocalState_AbilitySet>();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Context.Instance.GetOwnerPawn());

	TArray<FString> Lines;
	Lines.Add(FString::Printf(
		TEXT("{grey}GrantPolicy: {white}%s  {grey}ModeSwitch: {white}%s  {grey}ASC: %s"),
		GrantPolicyToString(Settings.GrantPolicy),
		ModeChangePolicyToString(Settings.TriggerModeChangePolicy),
		ASC ? TEXT("{green}Valid") : TEXT("{red}None")));

	if (Context.bIsServerView)
	{
		const bool bGranted = LocalState && LocalState->bIsGranted;
		Lines.Add(FString::Printf(
			TEXT("{grey}Granted: %s  {grey}Abilities:%d Effects:%d AttrSets:%d"),
			bGranted ? TEXT("{green}Yes") : TEXT("{grey}No"),
			LocalState ? LocalState->GrantedAbilityHandles.Num() : 0,
			LocalState ? LocalState->GrantedEffectHandles.Num() : 0,
			LocalState ? LocalState->GrantedAttributeSets.Num() : 0));

		if (LocalState && ASC)
		{
			for (const FGameplayAbilitySpecHandle& Handle : LocalState->GrantedAbilityHandles)
			{
				if (const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle))
				{
					Lines.Add(FormatSpecLine(*Spec));
				}
				else
				{
					Lines.Add(TEXT("    {yellow}<missing spec handle>"));
				}
			}

			for (const FActiveGameplayEffectHandle& EffectHandle : LocalState->GrantedEffectHandles)
			{
				const UGameplayEffect* GE = ASC->GetGameplayEffectCDO(EffectHandle);
				Lines.Add(FString::Printf(
					TEXT("    {grey}GE: {white}%s %s"),
					*GetNameSafe(GE),
					GE ? TEXT("{green}[Active]") : TEXT("{yellow}[Inactive]")));
			}

			for (const TObjectPtr<UAttributeSet>& AttrSet : LocalState->GrantedAttributeSets)
			{
				Lines.Add(FString::Printf(
					TEXT("    {grey}AttrSet: {white}%s"),
					*GetNameSafe(AttrSet ? AttrSet->GetClass() : nullptr)));
			}
		}
	}
	else
	{
		if (!ASC)
		{
			Lines.Add(TEXT("{grey}Local specs: {red}<no ASC>"));
		}
		else
		{
			int32 MatchedSpecs = 0;
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (UEquipmentAbilityGrantRegistry::Owns(*ASC, Spec.Handle, Context.Instance))
				{
					Lines.Add(FormatSpecLine(Spec));
					++MatchedSpecs;
				}
			}
			if (MatchedSpecs == 0)
			{
				Lines.Add(TEXT("{grey}Local specs: {white}0"));
			}

			if (!Settings.AttributeSets.IsEmpty())
			{
				TArray<FString> SetNames;
				for (const TSubclassOf<UAttributeSet>& SetClass : Settings.AttributeSets)
				{
					if (SetClass)
					{
						const bool bPresent = ASC->GetAttributeSet(SetClass) != nullptr;
						SetNames.Add(FString::Printf(
							TEXT("%s(%s)"),
							*SetClass->GetName(),
							bPresent ? TEXT("ok") : TEXT("absent")));
					}
				}
				if (!SetNames.IsEmpty())
				{
					Lines.Add(FString::Printf(TEXT("{grey}AttrSets: {white}%s"), *FString::Join(SetNames, TEXT(", "))));
				}
			}
		}
	}

	return FString::Join(Lines, TEXT("\n"));
}
#endif // WITH_GAMEPLAY_DEBUGGER
