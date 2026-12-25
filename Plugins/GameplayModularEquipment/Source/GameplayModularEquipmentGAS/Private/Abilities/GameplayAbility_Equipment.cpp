#include "Abilities/GameplayAbility_Equipment.h"

#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "EquipmentInputTypes.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Templates/Casts.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayAbility_Equipment)

UGameplayAbility_Equipment::UGameplayAbility_Equipment()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
}

void UGameplayAbility_Equipment::PreActivate(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, FOnGameplayAbilityEnded::FDelegate* Ended, const FGameplayEventData* Event)
{
	if (auto* ASC{ ActorInfo->AbilitySystemComponent.Get() })
	{
		ActiveGrantSource = UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Handle);
	}
	Super::PreActivate(Handle, ActorInfo, ActivationInfo, Ended, Event);
}

void UGameplayAbility_Equipment::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
	if (!IsActive()) { ActiveGrantSource = nullptr; }
}

void UGameplayAbility_Equipment::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnRemoveAbility(ActorInfo, Spec);
	if (auto* ASC{ ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr })
	{
		UEquipmentAbilityGrantRegistry::Remove(*ASC, Spec.Handle);
	}
	ActiveGrantSource = nullptr;
}

void UGameplayAbility_Equipment::CancelAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility)
{
	// Control loss still needs local task cleanup. Authority cancels its own activation during handoff.
	if (bReplicateCancelAbility && ActorInfo)
	{
		const auto* ASC{ ActorInfo->AbilitySystemComponent.Get() };
		const AActor* Owner{ ASC ? ASC->GetOwner() : nullptr };
		const APawn* Pawn{ Cast<APawn>(ActorInfo->AvatarActor.Get()) };
		bReplicateCancelAbility = Owner && (Owner->HasAuthority()
			|| (Owner->GetNetConnection() && (!Pawn || Pawn->IsLocallyControlled())));
	}
	Super::CancelAbility(Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility);
}

UEquipmentInstance* UGameplayAbility_Equipment::GetExecutionHostInstance(
	FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	auto* Source{ GetEquipmentInstance(Handle, ActorInfo) };
	return Source ? Source->ResolveReloadHost(HostPolicy == EEquipmentAbilityHostPolicy::RootWeapon) : nullptr;
}

UEquipmentInstance* UGameplayAbility_Equipment::GetExecutionHostInstance() const
{
	return CurrentActorInfo ? GetExecutionHostInstance(CurrentSpecHandle, CurrentActorInfo) : nullptr;
}

bool UGameplayAbility_Equipment::IsModuleEligible(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	const auto* ASC{ ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr };
	int32 ComponentIndex{ INDEX_NONE };
	auto* Source{ ASC ? UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Handle, &ComponentIndex) : nullptr };
	if (!Source || !Source->GetDefinition())
	{
		return false;
	}
	auto* Root{ Source->GetRootInstance() };
	const auto* Active{ Root->GetEffectiveActiveModuleInstance() };
	auto Filter{ EEquipmentModuleInputFilter::OnlyWhenActiveModule };
	if (ComponentIndex != INDEX_NONE)
	{
		const auto* Set{ Source->GetDefinition()->GetComponentAt(ComponentIndex).GetPtr<FEquipmentComponent_AbilitySet>() };
		if (!Set) { return false; }
		Filter = Set->ModuleInputFilter;
	}
	return Filter == EEquipmentModuleInputFilter::AlwaysEligible
		|| (Filter == EEquipmentModuleInputFilter::OnlyWhenRootModuleActive ? Root == Active : Source->GetExecutionHostInstance() == Active);
}

bool UGameplayAbility_Equipment::HasConflictingAction(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	auto* ASC{ ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr };
	auto* Host{ ASC ? GetExecutionHostInstance(Handle, ActorInfo) : nullptr };
	if (!Host)
	{
		return false;
	}
	for (const auto& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.Handle == Handle || !Spec.IsActive() || !Spec.Ability)
		{
			continue;
		}
		if (Spec.Ability->IsA<UGameplayAbility_EquipmentTrigger>() || Spec.Ability->IsA<UGameplayAbility_EquipmentReload>())
		{
			const auto* Other{ Cast<UGameplayAbility_Equipment>(Spec.Ability.Get()) };
			if (Other && Other->GetExecutionHostInstance(Spec.Handle, ActorInfo) == Host)
			{
				const auto* Fire{ Cast<UGameplayAbility_EquipmentTrigger>(this) };
				const auto* Reload{ Cast<UGameplayAbility_EquipmentReload>(Other) };
				FEquipmentResourceQuery FirePool;
				FEquipmentResourceQuery ReloadPool;
				if (Fire && Reload && Reload->CanBeInterruptedByTrigger() && Host->QueryResourceInfo(Fire->GetTriggerLockResourceIdTag(), FirePool)
					&& Host->QueryResourceInfo(Reload->GetReloadResourceIdTag(), ReloadPool)
					&& FirePool.ResourceComponentIndex == ReloadPool.ResourceComponentIndex && !FirePool.bReloadBlocksTrigger)
				{
					continue;
				}
				return true;
			}
		}
	}
	return false;
}

UEquipmentInstance* UGameplayAbility_Equipment::GetEquipmentInstance() const
{
	if (!IsInstantiated() || !CurrentActorInfo)
	{
		return nullptr;
	}
	return GetEquipmentInstance(CurrentSpecHandle, CurrentActorInfo);
}

UEquipmentInstance* UGameplayAbility_Equipment::GetEquipmentInstance(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	const auto* ASC{ ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr };
	if (!ASC) { return nullptr; }
	if (auto* Live{ UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Handle) }) { return Live; }
	return IsInstantiated() && CurrentSpecHandle == Handle && ActorInfo == CurrentActorInfo ? ActiveGrantSource.Get() : nullptr;
}

const UEquipmentDefinition* UGameplayAbility_Equipment::GetEquipmentDefinition() const
{
	const UEquipmentInstance* Instance = GetEquipmentInstance();
	return Instance ? Instance->GetDefinition() : nullptr;
}

UEquipmentManagerComponent* UGameplayAbility_Equipment::GetEquipmentManager() const
{
	const UEquipmentInstance* Instance = GetEquipmentInstance();
	return Instance ? Instance->GetOwningManager() : nullptr;
}

FGameplayTag UGameplayAbility_Equipment::GetActiveWieldingPoint() const
{
	if (!IsInstantiated() || !CurrentActorInfo)
	{
		return FGameplayTag();
	}
	return GetActiveWieldingPoint(CurrentSpecHandle, CurrentActorInfo);
}

FGameplayTag UGameplayAbility_Equipment::GetActiveWieldingPoint(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	const UEquipmentInstance* Instance = GetEquipmentInstance(Handle, ActorInfo);
	if (!Instance)
	{
		return FGameplayTag();
	}

	const UEquipmentManagerComponent* Manager = Instance->GetOwningManager();
	if (!Manager)
	{
		return FGameplayTag();
	}

	FEquipmentSlotStateSnapshot SlotState;
	if (Manager->IsInstanceAttachedToLiveSlot(Instance) && Manager->GetEffectiveSlotState(Instance->GetRootInstance()->GetSlotTag(), SlotState)
		&& SlotState.Instance.Get() == Instance->GetRootInstance())
	{
		return SlotState.ActiveWieldingPoint;
	}

	return FGameplayTag();
}

float UGameplayAbility_Equipment::GetEquipReadyTolerance(
	const FGameplayAbilityActorInfo* ActorInfo,
	const UEquipmentInstance* Instance) const
{
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || !Instance)
	{
		return 0.0f;
	}

	const UEquipmentManagerComponent* Manager = Instance->GetOwningManager();
	return Manager ? Manager->GetServerEquipReadyTolerance() : 0.0f;
}

FGameplayTagContainer UGameplayAbility_Equipment::ResolveEffectiveCooldownTags(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	FGameplayTagContainer ResultTags;

	if (const UGameplayEffect* CooldownGE = GetCooldownGameplayEffect())
	{
		ResultTags.AppendTags(CooldownGE->GetGrantedTags());
	}

	bool bAddedPerPointTag = false;
	if (bUsePerWieldingPointCooldown)
	{
		const FGameplayTag ActivePoint = GetActiveWieldingPoint(Handle, ActorInfo);
		if (ActivePoint.IsValid())
		{
			if (const FGameplayTag* MappedTag = PointToCooldownTag.Find(ActivePoint))
			{
				if (MappedTag->IsValid())
				{
					ResultTags.AddTag(*MappedTag);
					bAddedPerPointTag = true;
				}
			}
		}
	}

	if (!bAddedPerPointTag)
	{
		ResultTags.AppendTags(BaseCooldownTags);
	}

	return ResultTags;
}

bool UGameplayAbility_Equipment::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!IsModuleEligible(Handle, ActorInfo) || !Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const UEquipmentInstance* Instance = GetEquipmentInstance(Handle, ActorInfo);
	if (!Instance)
	{
		return false;
	}

	if (bRequireEquipmentReady)
	{
		const float Tolerance = GetEquipReadyTolerance(ActorInfo, Instance);
		if (!Instance->IsReadyForUse(Tolerance))
		{
			return false;
		}
	}

	return true;
}

bool UGameplayAbility_Equipment::CheckCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!ensure(ActorInfo))
	{
		return true;
	}

	const FGameplayTagContainer EffectiveTags = ResolveEffectiveCooldownTags(Handle, ActorInfo);
	if (EffectiveTags.IsEmpty())
	{
		return true;
	}

	if (const UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get())
	{
		if (ASC->HasAnyMatchingGameplayTags(EffectiveTags))
		{
			if (OptionalRelevantTags)
			{
				const FGameplayTag& FailCooldownTag = UAbilitySystemGlobals::Get().ActivateFailCooldownTag;
				if (FailCooldownTag.IsValid())
				{
					OptionalRelevantTags->AddTag(FailCooldownTag);
				}

				OptionalRelevantTags->AppendMatchingTags(ASC->GetOwnedGameplayTags(), EffectiveTags);
			}
			return false;
		}
	}

	return true;
}

void UGameplayAbility_Equipment::ApplyCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const UGameplayEffect* CooldownGE = GetCooldownGameplayEffect();
	if (!ASC || !CooldownGE)
	{
		return;
	}

	const float Level = static_cast<float>(GetAbilityLevel(Handle, ActorInfo));
	FGameplayEffectSpecHandle SpecHandle;

	if (CooldownGE == CooldownGE->GetClass()->GetDefaultObject<UGameplayEffect>())
	{
		SpecHandle = MakeOutgoingGameplayEffectSpec(Handle, ActorInfo, ActivationInfo, CooldownGE->GetClass(), Level);
	}
	else
	{
		SpecHandle = FGameplayEffectSpecHandle(new FGameplayEffectSpec(CooldownGE, MakeEffectContext(Handle, ActorInfo), Level));
		if (SpecHandle.IsValid() && SpecHandle.Data.IsValid())
		{
			if (FGameplayAbilitySpec* AbilitySpec = ASC->FindAbilitySpecFromHandle(Handle))
			{
				ApplyAbilityTagsToGameplayEffectSpec(*SpecHandle.Data.Get(), AbilitySpec);
				SpecHandle.Data->SetByCallerTagMagnitudes = AbilitySpec->SetByCallerTagMagnitudes;
			}
		}
	}

	if (!SpecHandle.IsValid() || !SpecHandle.Data.IsValid())
	{
		return;
	}

	bool bAddedPerPointTag = false;
	if (bUsePerWieldingPointCooldown)
	{
		const FGameplayTag ActivePoint = GetActiveWieldingPoint(Handle, ActorInfo);
		if (ActivePoint.IsValid())
		{
			if (const FGameplayTag* MappedTag = PointToCooldownTag.Find(ActivePoint))
			{
				if (MappedTag->IsValid())
				{
					SpecHandle.Data->DynamicGrantedTags.AddTag(*MappedTag);
					bAddedPerPointTag = true;
				}
			}
		}
	}

	if (!bAddedPerPointTag && !BaseCooldownTags.IsEmpty())
	{
		SpecHandle.Data->DynamicGrantedTags.AppendTags(BaseCooldownTags);
	}

	ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, SpecHandle);
}

float UGameplayAbility_Equipment::GetCooldownTimeRemaining(const FGameplayAbilityActorInfo* ActorInfo) const
{
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!ASC)
	{
		return 0.0f;
	}

	const FGameplayTagContainer EffectiveTags = IsInstantiated()
		? ResolveEffectiveCooldownTags(CurrentSpecHandle, ActorInfo)
		: BaseCooldownTags;
	if (EffectiveTags.IsEmpty())
	{
		return 0.0f;
	}

	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(EffectiveTags);
	TArray<float> Durations = ASC->GetActiveEffectsTimeRemaining(Query);
	if (Durations.IsEmpty())
	{
		return 0.0f;
	}

	Durations.Sort();
	return Durations.Last();
}

void UGameplayAbility_Equipment::GetCooldownTimeRemainingAndDuration(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	float& TimeRemaining,
	float& CooldownDuration) const
{
	TimeRemaining = 0.0f;
	CooldownDuration = 0.0f;

	const FGameplayTagContainer EffectiveTags = ResolveEffectiveCooldownTags(Handle, ActorInfo);
	if (EffectiveTags.IsEmpty())
	{
		return;
	}

	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!ASC)
	{
		return;
	}

	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(EffectiveTags);
	const TArray<TPair<float, float>> DurationAndTimeRemaining = ASC->GetActiveEffectsTimeRemainingAndDuration(Query);
	if (DurationAndTimeRemaining.IsEmpty())
	{
		return;
	}

	int32 BestIdx = 0;
	float LongestTime = DurationAndTimeRemaining[0].Key;
	for (int32 Idx = 1; Idx < DurationAndTimeRemaining.Num(); ++Idx)
	{
		if (DurationAndTimeRemaining[Idx].Key > LongestTime)
		{
			LongestTime = DurationAndTimeRemaining[Idx].Key;
			BestIdx = Idx;
		}
	}

	TimeRemaining = DurationAndTimeRemaining[BestIdx].Key;
	CooldownDuration = DurationAndTimeRemaining[BestIdx].Value;
}
