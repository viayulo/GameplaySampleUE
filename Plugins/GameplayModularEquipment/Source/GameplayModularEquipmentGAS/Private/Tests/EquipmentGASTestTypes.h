#pragma once

#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbility_Equipment.h"
#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "AttributeSet.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadEvents.h"
#include "StructUtils/InstancedStruct.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "Templates/Function.h"
#include "Trigger/EquipmentTriggerMode.h"

#include "EquipmentGASTestTypes.generated.h"

namespace UE::Equipment::GAS::Tests
{
	struct FRecordedFireCall
	{
		UEquipmentInstance* Instance{ nullptr };
		FGameplayTag WieldingPoint;
		float NormalizedPower{ 0.0f };
		int32 ShotIndex{ 0 };
		int32 ShotCount{ 0 };
		int32 ResolvedSequence{ INDEX_NONE };
	};

	inline TArray<FRecordedFireCall> GRecordedFireCalls;

	inline int32 GBasicAbilityActivateCount{ 0 };
	inline int32 GBasicAbilityInputPressedCount{ 0 };
	inline int32 GBasicAbilityInputReleasedCount{ 0 };
	inline int32 GBasicAbilityEndCount{ 0 };
	inline bool GBasicAbilityLastWasCancelled{ false };
	inline bool GBasicAbilityHoldUntilCancel{ true };

	inline bool GSimulateFireCostAvailable{ true };
	inline int32 GFireCostCommittedCount{ 0 };

	inline int32 GReloadStartedCount{ 0 };
	inline int32 GReloadInterruptedCount{};
	inline int32 GReloadStepCommittedCount{ 0 };
	inline bool GLastReloadStepSucceeded{ false };

	inline FGameplayTagContainer GTriggerBlockingTagsConfig;
	inline TMap<FGameplayTag, FGameplayTag> GPointToCooldownTagConfig;
} // namespace UE::Equipment::GAS::Tests

/** Primary test AttributeSet for AbilitySet duplicate validation & runtime granting tests. */
UCLASS()
class UTestGASAttributeSet_Primary : public UAttributeSet
{
	GENERATED_BODY()
};

/** Secondary test AttributeSet for multi-set tests. */
UCLASS()
class UTestGASAttributeSet_Secondary : public UAttributeSet
{
	GENERATED_BODY()
};

/** Test UGameplayEffect granting an infinite tag (used to test AbilitySet GE grant/revoke). */
UCLASS()
class UTestGASGameplayEffect_GrantTag : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UTestGASGameplayEffect_GrantTag()
	{
		DurationPolicy = EGameplayEffectDurationType::Infinite;
	}

	static void ConfigureForTest(const FGameplayTag GrantedTag)
	{
		UTestGASGameplayEffect_GrantTag* DefaultGE = GetMutableDefault<UTestGASGameplayEffect_GrantTag>();
		UTargetTagsGameplayEffectComponent& TargetTagsComp = DefaultGE->FindOrAddComponent<UTargetTagsGameplayEffectComponent>();
		FInheritedTagContainer TagChanges;
		TagChanges.Added.AddTag(GrantedTag);
		TargetTagsComp.SetAndApplyTargetTagChanges(TagChanges);
	}
};

/** Test duration-based cooldown UGameplayEffect without baked tags (tests per-wielding-point DynamicGrantedTags). */
UCLASS()
class UTestGASGameplayEffect_Cooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UTestGASGameplayEffect_Cooldown()
	{
		DurationPolicy = EGameplayEffectDurationType::HasDuration;
		DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(5.0f));
	}
};

UCLASS()
class UTestGASAbility_FinishAfterDetach : public UGameplayAbility_Equipment
{
	GENERATED_BODY()

public:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle, const FGameplayAbilityActorInfo*,
		FGameplayAbilityActivationInfo, const FGameplayEventData*) override {}

	void Finish()
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false);
	}
};

/** Basic test ability recording activation, input press/release, and cancellation. */
UCLASS()
class UTestGASAbility_Basic : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UTestGASAbility_Basic()
	{
		InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	}

	TFunction<void()> OnTestPress;
	TFunction<void()> OnTestRelease;

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override
	{
		++UE::Equipment::GAS::Tests::GBasicAbilityActivateCount;
		if (!UE::Equipment::GAS::Tests::GBasicAbilityHoldUntilCancel)
		{
			EndAbility(Handle, ActorInfo, ActivationInfo, false, false);
		}
	}

	virtual void InputPressed(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override
	{
		++UE::Equipment::GAS::Tests::GBasicAbilityInputPressedCount;
		if (OnTestPress)
		{
			OnTestPress();
		}
	}

	virtual void InputReleased(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override
	{
		++UE::Equipment::GAS::Tests::GBasicAbilityInputReleasedCount;
		if (OnTestRelease)
		{
			OnTestRelease();
		}
	}

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override
	{
		++UE::Equipment::GAS::Tests::GBasicAbilityEndCount;
		UE::Equipment::GAS::Tests::GBasicAbilityLastWasCancelled = bWasCancelled;
		Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
	}
};

/** Persistent mode state for FTestTriggerMode_WaitOnce. */
USTRUCT()
struct FTestTriggerModeState_WaitOnce : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	bool bWaiting{ false };
};

/**
 * Core-only test trigger mode emitting WaitUntil on press and Fire(EventTag) on wait elapsed,
 * keeping GameplayModularEquipmentGAS tests free of CommonEquipmentComponents dependencies.
 */
USTRUCT()
struct FTestTriggerMode_WaitOnce : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	UPROPERTY()
	double WaitDuration{ 0.15 };

	UPROPERTY()
	int32 ShotCount{ 1 };

	UPROPERTY()
	FGameplayTag TriggerEventTag;

	virtual const UScriptStruct* GetModeStateType() const override
	{
		return FTestTriggerModeState_WaitOnce::StaticStruct();
	}

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
	{
		if (FTestTriggerModeState_WaitOnce* ModeState = Context.GetModeState<FTestTriggerModeState_WaitOnce>())
		{
			ModeState->bWaiting = true;
		}
		Context.State.bTriggerHeld = true;
		return FEquipmentTriggerEvent::MakeWaitUntil(Context.Now + WaitDuration);
	}

	virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const override
	{
		Context.State.bTriggerHeld = false;
		const FTestTriggerModeState_WaitOnce* ModeState = Context.GetModeState<FTestTriggerModeState_WaitOnce>();
		if (ModeState && ModeState->bWaiting)
		{
			return FEquipmentTriggerEvent::MakeNone();
		}
		return FEquipmentTriggerEvent::MakeComplete();
	}

	virtual FEquipmentTriggerEvent OnWaitElapsed(const FEquipmentTriggerContext& Context) const override
	{
		if (FTestTriggerModeState_WaitOnce* ModeState = Context.GetModeState<FTestTriggerModeState_WaitOnce>())
		{
			ModeState->bWaiting = false;
		}
		return FEquipmentTriggerEvent::MakeTrigger(ShotCount, 0.75f, false, TriggerEventTag);
	}

	virtual FEquipmentTriggerEvent OnTriggerResult(const FEquipmentTriggerContext& Context, const bool bPrerequisitesPassed) const override
	{
		if (bPrerequisitesPassed)
		{
			++Context.State.ShotsThisActivation;
			return FEquipmentTriggerEvent::MakeComplete();
		}
		return FEquipmentTriggerEvent::MakeFailed();
	}
};

/** The recorder belongs to the test. No tag history is kept on the weapon. */
USTRUCT(meta = (Hidden))
struct FTestTriggerMode_OwnerTags : public FTestTriggerMode_WaitOnce
{
	GENERATED_BODY()

	TFunction<void(FName, const FGameplayTagContainer&)> Observe;

	void Record(FName Callback, const FEquipmentTriggerContext& Context) const
	{
		if (Observe) { Observe(Callback, Context.GetOwnerTags()); }
	}

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
	{
		Record(TEXT("Press"), Context);
		return Super::OnPress(Context);
	}

	virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const override
	{
		Record(TEXT("Release"), Context);
		return Super::OnRelease(Context);
	}

	virtual FEquipmentTriggerEvent OnWaitElapsed(const FEquipmentTriggerContext& Context) const override
	{
		Record(TEXT("Elapsed"), Context);
		return Super::OnWaitElapsed(Context);
	}

	virtual FEquipmentTriggerEvent OnTriggerResult(const FEquipmentTriggerContext& Context, bool bPassed) const override
	{
		Record(TEXT("Result"), Context);
		return bPassed ? FEquipmentTriggerEvent::MakeWaitForRelease() : FEquipmentTriggerEvent::MakeFailed();
	}

	virtual FEquipmentTriggerEvent OnCancel(const FEquipmentTriggerContext& Context) const override
	{
		Record(TEXT("Cancel"), Context);
		Context.State.bTriggerHeld = false;
		return FEquipmentTriggerEvent::MakeComplete();
	}
};

/**
 * Concrete UGameplayAbility_EquipmentTrigger subclass for M6 automation tests,
 * recording ExecuteTrigger calls and configuring per-wielding-point cooldowns & blocking tags.
 */
UCLASS()
class UTestEquipmentFireAbility : public UGameplayAbility_EquipmentTrigger
{
	GENERATED_BODY()

public:
	using UGameplayAbility::CallActivateAbility;

	UTestEquipmentFireAbility()
	{
		CooldownGameplayEffectClass = UTestGASGameplayEffect_Cooldown::StaticClass();
		TriggerBlockingTags = UE::Equipment::GAS::Tests::GTriggerBlockingTagsConfig;
		PointToCooldownTag = UE::Equipment::GAS::Tests::GPointToCooldownTagConfig;
	}

	static void ConfigureTagsForTest()
	{
		UE::Equipment::GAS::Tests::GTriggerBlockingTagsConfig.Reset();
		UE::Equipment::GAS::Tests::GTriggerBlockingTagsConfig.AddTag(EquipmentTags::RemoveReason_OwnerDestroyed.GetTag());

		UE::Equipment::GAS::Tests::GPointToCooldownTagConfig.Reset();
		UE::Equipment::GAS::Tests::GPointToCooldownTagConfig.Add(
			EquipmentTags::RejectReason_InvalidSlot.GetTag(),
			EquipmentTags::RemoveReason_ReturnedToInventory.GetTag());
		UE::Equipment::GAS::Tests::GPointToCooldownTagConfig.Add(
			EquipmentTags::RejectReason_EmptySlot.GetTag(),
			EquipmentTags::RemoveReason_LoadoutReset.GetTag());

		UTestEquipmentFireAbility* DefaultAbility = GetMutableDefault<UTestEquipmentFireAbility>();
		DefaultAbility->TriggerBlockingTags = UE::Equipment::GAS::Tests::GTriggerBlockingTagsConfig;
		DefaultAbility->PointToCooldownTag = UE::Equipment::GAS::Tests::GPointToCooldownTagConfig;
	}

protected:
	virtual void ExecuteTrigger_Implementation(const FEquipmentTriggerParams& Params) override
	{
		UE::Equipment::GAS::Tests::GRecordedFireCalls.Add({
			Params.Instance.Get(),
			Params.WieldingPoint,
			Params.NormalizedPower,
			Params.ShotIndex,
			Params.ShotCount,
			Params.Shot.bValid ? Params.Shot.ShotSequence : INDEX_NONE
		});
	}

	virtual bool CheckTriggerCostPrerequisites_Implementation() const override
	{
		return UE::Equipment::GAS::Tests::GSimulateFireCostAvailable;
	}

	virtual bool CommitTriggerCost_Implementation() override
	{
		if (!UE::Equipment::GAS::Tests::GSimulateFireCostAvailable)
		{
			return false;
		}
		++UE::Equipment::GAS::Tests::GFireCostCommittedCount;
		return true;
	}
};

/** Test Pawn implementing IAbilitySystemInterface and hosting both ASC and UEquipmentManagerComponent. */
UCLASS()
class ATestGASCharacterPawn : public APawn, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ATestGASCharacterPawn()
	{
		AbilitySystemComponent = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
		EquipmentManager = CreateDefaultSubobject<UEquipmentManagerComponent>(TEXT("EquipmentManager"));
		CreateDefaultSubobject<UEquipmentReloadCoordinatorComponent>(TEXT("ReloadCoordinator"));
	}

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override
	{
		return AbilitySystemComponent;
	}

	void SetRoleForTest(const ENetRole InNewRole)
	{
		SetRole(InNewRole);
	}

	UPROPERTY()
	TObjectPtr<UAbilitySystemComponent> AbilitySystemComponent{ nullptr };

	UPROPERTY()
	TObjectPtr<UEquipmentManagerComponent> EquipmentManager{ nullptr };
};

/** Minimal replicated state for Core-plus-GAS resource/reload integration tests (keeps GAS tests independent of CommonEquipmentComponents). */
USTRUCT()
struct FTestGASResourceRepState : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY()
	float Current{ 0.0f };

	UPROPERTY()
	float Max{ 4.0f };

	UPROPERTY()
	float StageSeconds{ 0.0f };

	UPROPERTY()
	bool bSingleUnit{ false };

	UPROPERTY()
	float Reserve{ 10.0f };
};

USTRUCT()
struct FTestGASResourceLocalState : public FEquipmentComponentState
{
	GENERATED_BODY()

	FEquipmentReloadHandle Reload;
	bool bReloadActive{};
	FEquipmentReloadStepResult CurrentStep;
	bool bRefuseDebit{};
	bool bMechanicalLock{};
	TFunction<void()> AfterDebit;

	TMap<int32, float> PendingPredictedCosts;
	TMap<int32, FEquipmentResourceOperation> Operations;
	TArray<FEquipmentResourceOperation> AuthorityDecisions;
	int32 NextPredictionId{ 0 };

	float GetPendingTotal() const
	{
		float Total{ 0.0f };
		for (const TPair<int32, float>& Pair : PendingPredictedCosts)
		{
			Total += Pair.Value;
		}
		return Total;
	}
};

USTRUCT()
struct FTestGASResourceComponent : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_COMPONENT_STATES(FTestGASResourceRepState, FTestGASResourceLocalState)

	UPROPERTY()
	FGameplayTag ResourceIdTag;

	UPROPERTY()
	float InitialCurrent{ 2.0f };

	UPROPERTY()
	float InitialMax{ 4.0f };

	UPROPERTY()
	float StageSeconds{ 0.0f };

	UPROPERTY()
	bool bSingleUnitReload{ false };

	UPROPERTY()
	bool bAutoReloadWhenEmpty{};

	UPROPERTY()
	float InitialReserve{ 10.0f };
};

UCLASS()
class UTestGASResourceGlobalSystem : public UEquipmentGlobalSystem, public IEquipmentResourceHandler, public IEquipmentReloadHandler
{
	GENERATED_BODY()

public:
	virtual const IEquipmentResourceHandler* AsResourceHandler() const override { return this; }
	virtual const IEquipmentReloadHandler* AsReloadHandler() const override { return this; }

	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestGASResourceComponent::StaticStruct();
	}

	virtual void OnSlotted(const FEquipmentGlobalContext& Context, const FConstStructView ComponentData) const override
	{
		const FTestGASResourceComponent* Comp = ComponentData.GetPtr<FTestGASResourceComponent>();
		auto* RepState{ Context.EditReplicatedState<FTestGASResourceRepState>() };
		if (Comp && RepState)
		{
			RepState->Current = Comp->InitialCurrent;
			RepState->Max = Comp->InitialMax;
			RepState->StageSeconds = Comp->StageSeconds;
			RepState->bSingleUnit = Comp->bSingleUnitReload;
			RepState->Reserve = Comp->InitialReserve;
			Context.MarkReplicatedStateDirty();
		}
	}

	virtual bool MatchesResourceComponent(const FConstStructView ComponentData, const FGameplayTag ResourceIdTag) const override
	{
		const auto* Comp{ ComponentData.GetPtr<FTestGASResourceComponent>() };
		return Comp && (!ResourceIdTag.IsValid() || Comp->ResourceIdTag == ResourceIdTag);
	}

	virtual bool QueryResourceInfo(
		const FEquipmentGlobalContext& Context,
		const FConstStructView ComponentData,
		FEquipmentResourceQuery& OutInfo) const override
	{
		const FTestGASResourceComponent* Comp = ComponentData.GetPtr<FTestGASResourceComponent>();
		const FTestGASResourceRepState* RepState = Context.GetReplicatedState<FTestGASResourceRepState>();
		if (!Comp || !RepState)
		{
			return false;
		}

		const FTestGASResourceLocalState* LocalState{ Context.GetLocalState<FTestGASResourceLocalState>() };
		const float Pending{ (!Context.HasAuthority() && LocalState) ? LocalState->GetPendingTotal() : 0.0f };
		const float Effective{ FMath::Max(0.0f, RepState->Current - Pending) };

		OutInfo = FEquipmentResourceQuery();
		OutInfo.CurrentAmount = Effective;
		OutInfo.MaxCapacity = RepState->Max;
		OutInfo.ResourceComponentIndex = Context.ComponentIndex;
		OutInfo.ResourceIdTag = Comp->ResourceIdTag;
		OutInfo.TotalReloadDuration = RepState->StageSeconds;
		OutInfo.bAutoReloadWhenEmpty = Comp->bAutoReloadWhenEmpty;
		OutInfo.bCanReload = (Effective + KINDA_SMALL_NUMBER < RepState->Max)
			&& (RepState->Reserve > KINDA_SMALL_NUMBER);
		OutInfo.bHasPendingPrediction = (!Context.HasAuthority() && LocalState && !LocalState->PendingPredictedCosts.IsEmpty());
		return true;
	}

	virtual bool IsTriggerBlockedByReload(const FEquipmentGlobalContext& Context, FConstStructView Data) const override
	{
		const auto* Local{ Context.GetLocalState<FTestGASResourceLocalState>() };
		return Local && Local->bMechanicalLock;
	}

	virtual bool CanConsumeResource(
		const FEquipmentGlobalContext& Context,
		const FConstStructView ComponentData,
		const float Cost) const override
	{
		const FTestGASResourceComponent* Comp = ComponentData.GetPtr<FTestGASResourceComponent>();
		const FTestGASResourceRepState* RepState = Context.GetReplicatedState<FTestGASResourceRepState>();
		if (!Comp || !RepState)
		{
			return false;
		}
		const FTestGASResourceLocalState* LocalState{ Context.GetLocalState<FTestGASResourceLocalState>() };
		const float Pending{ (!Context.HasAuthority() && LocalState) ? LocalState->GetPendingTotal() : 0.0f };
		return (FMath::Max(0.0f, RepState->Current - Pending) + KINDA_SMALL_NUMBER) >= Cost;
	}

	virtual bool CommitConsumeResource(
		const FEquipmentGlobalContext& Context,
		const FConstStructView ComponentData,
		const float Cost,
		int32* OutPredictionId = nullptr) const override
	{
		if (OutPredictionId)
		{
			*OutPredictionId = 0;
		}

		const FTestGASResourceComponent* Comp = ComponentData.GetPtr<FTestGASResourceComponent>();
		if (!Comp || !Context.GetReplicatedState<FTestGASResourceRepState>())
		{
			return false;
		}
		if (!CanConsumeResource(Context, ComponentData, Cost))
		{
			return false;
		}

		if (!Context.HasAuthority())
		{
			if (FTestGASResourceLocalState* LocalState{ Context.GetLocalState<FTestGASResourceLocalState>() })
			{
				const int32 PredId{ ++LocalState->NextPredictionId };
				LocalState->PendingPredictedCosts.Add(PredId, Cost);
				LocalState->Operations.Add(PredId, Context.ResourceOperation);
				if (OutPredictionId)
				{
					*OutPredictionId = PredId;
				}
				Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
			}
			return true;
		}

		const auto* Local{ Context.GetLocalState<FTestGASResourceLocalState>() };
		auto* RepState{ Context.EditReplicatedState<FTestGASResourceRepState>() };
		if (!RepState || (Local && Local->bRefuseDebit))
		{
			return false;
		}
		RepState->Current = FMath::Max(0.0f, RepState->Current - Cost);
		Context.MarkReplicatedStateDirty();
		Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
		if (Local && Local->AfterDebit)
		{
			Context.Instance.DispatchResourceNotification(Local->AfterDebit);
		}
		return true;
	}

	virtual void ResolveResourceOperation(
		const FEquipmentGlobalContext& Context,
		const FConstStructView ComponentData,
		const FEquipmentResourceOperation Operation) const override
	{
		FTestGASResourceLocalState* Local{ Context.GetLocalState<FTestGASResourceLocalState>() };
		if (Context.HasAuthority())
		{
			Local->AuthorityDecisions.Add(Operation);
			return;
		}
		for (auto It{ Local->Operations.CreateIterator() }; It; ++It)
		{
			if (Operation.Resolves(It.Value()))
			{
				Local->PendingPredictedCosts.Remove(It.Key());
				It.RemoveCurrent();
			}
		}
		Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
	}

	virtual bool RejectPredictedConsumeResource(
		const FEquipmentGlobalContext& Context,
		const FConstStructView ComponentData,
		const int32 PredictionId) const override
	{
		if (Context.HasAuthority() || PredictionId <= 0)
		{
			return false;
		}
		FTestGASResourceLocalState* LocalState{ Context.GetLocalState<FTestGASResourceLocalState>() };
		if (!LocalState || LocalState->PendingPredictedCosts.Remove(PredictionId) == 0)
		{
			return false;
		}
		Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
		return true;
	}

	static void Send(const FEquipmentGlobalContext& Context, FGameplayTag Tag, EEquipmentReloadEventType Type)
	{
		FEquipmentReloadEventPayload Payload;
		Payload.Run = Context.GetLocalState<FTestGASResourceLocalState>()->Reload;
		Payload.ResourceComponentIndex = Context.ComponentIndex;
		Payload.EventType = Type;
		Payload.bCommittedResource = Type == EEquipmentReloadEventType::StageCompleted;
		Payload.bPredicted = !Context.HasAuthority();
		verify(Context.Instance.QueryResourceInfo({}, Payload.ResourceSnapshot));
		FEquipmentEvent Event;
		Event.EventTag = Tag;
		Event.Payload = FInstancedStruct::Make(Payload);
		Context.Instance.BroadcastEquipmentEvent(Event);
	}

	virtual bool BeginReload(const FEquipmentGlobalContext& Context, FConstStructView Data,
		FEquipmentReloadRequest Request, FEquipmentReloadStepResult& Out) const override
	{
		auto& Local{ *Context.GetLocalState<FTestGASResourceLocalState>() };
		Local.bReloadActive = true;
		Local.Reload.Request = Request;
		Out.Handle = Local.Reload;
		Out.Key = { Context.Instance.GetInstanceSerialId(), Context.ComponentIndex, Data.Get<FTestGASResourceComponent>().ResourceIdTag, Local.Reload, 1 };
		Out.bNeedsTimer = true;
		Out.EntrySequence = 1;
		Out.Status = EEquipmentReloadStatus::Active;
		Out.Deadline = Context.Manager->GetServerWorldTimeSeconds() + Context.GetReplicatedState<FTestGASResourceRepState>()->StageSeconds;
		Local.CurrentStep = Out;
		Send(Context, EquipmentTags::Event_Reload_Started, EEquipmentReloadEventType::Started);
		return true;
	}

	virtual bool InterruptReload(const FEquipmentGlobalContext& Context, FConstStructView Data,
		const FEquipmentReloadHandle& Handle) const override
	{
		auto& Local{ *Context.GetLocalState<FTestGASResourceLocalState>() };
		if (!Local.bReloadActive || Local.Reload != Handle) { return false; }
		Local.bReloadActive = false;
		Send(Context, EquipmentTags::Event_Reload_Interrupted, EEquipmentReloadEventType::Interrupted);
		return true;
	}

	virtual bool QueryReloadStep(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadStepResult& Out) const override
	{
		auto& Local{ *Context.GetLocalState<FTestGASResourceLocalState>() };
		Out = Local.CurrentStep;
		return Local.bReloadActive;
	}

	virtual bool ProcessReloadSignal(const FEquipmentGlobalContext& Context, FConstStructView Data,
		const FEquipmentReloadEntryKey& Expected, const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& Out) const override
	{
		if (!QueryReloadStep(Context, Data, Out) || Out.Key != Expected) { return false; }
		if (Signal.Type != EEquipmentReloadSignalType::Timer) { Out.Disposition = EEquipmentReloadDisposition::Waiting; return true; }
		Out.Disposition = EEquipmentReloadDisposition::Advanced;
		if (!Context.HasAuthority())
		{
			Out.Status = EEquipmentReloadStatus::AwaitingAuthority;
			return true;
		}
		auto* State{ Context.EditReplicatedState<FTestGASResourceRepState>() };
		if (!State) { return false; }
		auto& Rep{ *State };
		const float Need{ Rep.Max - Rep.Current };
		const float Gain{ FMath::Min(Rep.Reserve, Rep.bSingleUnit ? FMath::Min(1.0f, Need) : Need) };
		Rep.Current += Gain;
		Rep.Reserve -= Gain;
		Context.MarkReplicatedStateDirty();
		Send(Context, EquipmentTags::Event_Reload_StageCompleted, EEquipmentReloadEventType::StageCompleted);
		if (Rep.Current >= Rep.Max || Rep.Reserve <= 0)
		{
			Context.GetLocalState<FTestGASResourceLocalState>()->bReloadActive = false;
			Out.Disposition = EEquipmentReloadDisposition::Ended;
			Out.Status = EEquipmentReloadStatus::Completed;
			Send(Context, EquipmentTags::Event_Reload_Completed, EEquipmentReloadEventType::Completed);
		}
		else
		{
			Out.Deadline = Context.Manager->GetServerWorldTimeSeconds() + Rep.StageSeconds;
			Out.Key.EntrySequence = ++Out.EntrySequence;
			Context.GetLocalState<FTestGASResourceLocalState>()->CurrentStep = Out;
		}
		return true;
	}
};

/** Fire ability subclass exercising base UGameplayAbility_EquipmentTrigger resource prerequisite & commit logic. */
UCLASS()
class UTestGASResourceFireAbility : public UGameplayAbility_EquipmentTrigger
{
	GENERATED_BODY()

public:
	// The standalone world has an authority PlayerController. Supply each peer's activation explicitly.
	using UGameplayAbility::CallActivateAbility;

	UTestGASResourceFireAbility() { bChargeEquipment = true; }

	void SetPaymentForTest(bool bEquipment, bool bGAS, float Amount)
	{
		bChargeEquipment = bEquipment;
		bChargeAbilityCost = bGAS;
		TriggerAmount = Amount;
	}

	bool bFailLaunch{};
	int32 CompensationCount{};
	float LastCompensatedAmount{};
	bool bRefuseGASCost{};
	mutable int32 AppliedCosts{};

	virtual bool TryExecuteCommittedShot(const FEquipmentTriggerParams& Params) override
	{
		return !bFailLaunch && Super::TryExecuteCommittedShot(Params);
	}

	virtual void CompensateFailedLaunch_Implementation(const FEquipmentTriggerParams& Params, float DebitedEquipmentAmount) override
	{
		++CompensationCount;
		LastCompensatedAmount = DebitedEquipmentAmount;
	}

	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override
	{
		return !bRefuseGASCost && Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags);
	}

	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override
	{
		++AppliedCosts;
		Super::ApplyCost(Handle, ActorInfo, ActivationInfo);
	}

protected:
	virtual void ExecuteTrigger_Implementation(const FEquipmentTriggerParams& Params) override
	{
		UE::Equipment::GAS::Tests::GRecordedFireCalls.Add({
			Params.Instance.Get(),
			Params.WieldingPoint,
			Params.NormalizedPower,
			Params.ShotIndex,
			Params.ShotCount,
			Params.Shot.bValid ? Params.Shot.ShotSequence : INDEX_NONE
		});
	}
};

UCLASS()
class UTestGASAlternateTriggerAbility : public UTestGASResourceFireAbility
{
	GENERATED_BODY()

public:
	UTestGASAlternateTriggerAbility()
	{
		TriggerSelector.ComponentId = TEXT("Alternate");
		bChargeEquipment = false;
		bChargeAbilityCost = false;
	}
};

/** Reload ability subclass recording reload start/commit hooks for automation tests. */
UCLASS()
class UTestGASEquipmentReloadAbility : public UGameplayAbility_EquipmentReload
{
	GENERATED_BODY()

public:
	using UGameplayAbility::CallActivateAbility;

protected:
	virtual void OnReloadStarted_Implementation(const FEquipmentReloadEventPayload& Payload) override
	{
		++UE::Equipment::GAS::Tests::GReloadStartedCount;
	}

	virtual void OnReloadInterrupted_Implementation(const FEquipmentReloadEventPayload& Payload) override
	{
		++UE::Equipment::GAS::Tests::GReloadInterruptedCount;
	}

	virtual void OnReloadStageCompleted_Implementation(const FEquipmentReloadEventPayload& Payload) override
	{
		++UE::Equipment::GAS::Tests::GReloadStepCommittedCount;
		UE::Equipment::GAS::Tests::GLastReloadStepSucceeded = Payload.bCommittedResource;
	}
};

UCLASS()
class UTestGASStowedReloadAbility : public UTestGASEquipmentReloadAbility
{
	GENERATED_BODY()

public:
	UTestGASStowedReloadAbility() { bRequireEquipmentReady = false; }
};

UCLASS()
class UTestGASNamedFireAbility : public UTestGASResourceFireAbility
{
	GENERATED_BODY()

public:
	UTestGASNamedFireAbility()
	{
		TriggerResourceIdTag = EquipmentTags::Action_Reload;
		TriggerLockResourceIdTag = TriggerResourceIdTag;
	}
};

UCLASS()
class UTestGASNamedReloadAbility : public UGameplayAbility_EquipmentReload
{
	GENERATED_BODY()

public:
	UTestGASNamedReloadAbility() { ReloadResourceIdTag = EquipmentTags::Action_Reload; }
};
