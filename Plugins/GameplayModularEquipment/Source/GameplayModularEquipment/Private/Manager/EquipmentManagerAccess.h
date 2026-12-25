#pragma once

#include "Containers/Array.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameplayTagContainer.h"
#include "Templates/UnrealTemplate.h"
#include "TimerManager.h"
#include "UObject/PrimaryAssetId.h"

/** Private, synchronous views of manager-owned storage. Only the manager is retained by callbacks. */
struct FEquipmentManagerAccess final
{
	[[nodiscard]] static int32 AllocateSerial(UEquipmentManagerComponent& Manager) { return Manager.AllocateInstanceSerialId(); }
	static void WatchReadiness(UEquipmentManagerComponent& Manager, UEquipmentInstance& Item)
	{
		Manager.BindInstanceReadinessCallback(&Item);
	}
	[[nodiscard]] static const auto* RegistryOverride(const UEquipmentManagerComponent& Manager)
	{
		return Manager.GlobalSystemRegistryOverrideForTest.Get();
	}
	static void ModuleChanged(UEquipmentManagerComponent& Manager, UEquipmentInstance& Root)
	{
		Manager.NotifyModuleChanged(Root);
	}
	[[nodiscard]] static const auto* PredictedModule(const UEquipmentManagerComponent& Manager, UEquipmentInstance& Root)
	{
		return Manager.PredictedActiveModules.Find(&Root);
	}
	static void ForgetPredictedModule(UEquipmentManagerComponent& Manager, UEquipmentInstance& Root)
	{
		Manager.PredictedActiveModules.Remove(&Root);
	}

	struct FInput
	{
		UEquipmentManagerComponent& Owner;

		[[nodiscard]] auto& Routes() const { return Owner.ActiveInputRoutes; }
		[[nodiscard]] auto& ServerLatches() const { return Owner.ServerLatchedInputs; }
		[[nodiscard]] auto& Outgoing() const { return Owner.PendingServerInputEvents; }
		[[nodiscard]] uint64 NextPressId() const { return ++Owner.LastInputPressId; }
		[[nodiscard]] uint64 NextTargetId() const { return ++Owner.LastInputTargetId; }
		[[nodiscard]] bool AcceptAt(double Now) const { return Owner.CheckServerRateLimit(Now); }
		void SendBatch(const TArray<FEquipmentNetInputEvent>& Batch) const { Owner.Server_HandleActionInputs(Batch); }

		[[nodiscard]] auto& RouteCache() const
		{
			if (Owner.CachedRoutePolicyGeneration != Owner.OccupancyGeneration)
			{
				Owner.CachedRouteRules.Reset();
				Owner.CachedRoutePolicyGeneration = Owner.OccupancyGeneration;
			}
			return Owner.CachedRouteRules;
		}
	};

	struct FLifecycle
	{
		UEquipmentManagerComponent& Owner;

		[[nodiscard]] int32& Depth() const { return Owner.ApplyStateDepth; }
		[[nodiscard]] auto& Deferred() const { return Owner.DeferredApplySlots; }
		[[nodiscard]] bool& LimitReached() const { return Owner.bLifecycleLimitReached; }
		[[nodiscard]] auto& Applied() const { return Owner.LastAppliedStates; }
		[[nodiscard]] auto& Retained() const { return Owner.LifecycleInstances; }
		[[nodiscard]] bool HasSlot(FGameplayTag Slot) const { return Owner.HasSlotConfig(Slot); }
		void StopWatching(UEquipmentInstance& Item) const { Owner.UnbindInstanceReadinessCallback(Item); }
		[[nodiscard]] FGameplayTag TakeRemoveReason(FGameplayTag Slot) const
		{
			const auto Reason{ Owner.PendingRemoveReasons.FindRef(Slot) };
			Owner.PendingRemoveReasons.Remove(Slot);
			return Reason;
		}
		void OccupancyChanged() const
		{
			++Owner.OccupancyGeneration;
			Owner.UpdateComponentTickEnabled();
		}
	};

	struct FLoadout
	{
		UEquipmentManagerComponent& Owner;

		[[nodiscard]] uint64 Generation() const { return Owner.LoadoutResolutionGeneration; }
		uint64 AdvanceGeneration() const { return ++Owner.LoadoutResolutionGeneration; }
		[[nodiscard]] bool HasStarted() const { return Owner.bHasInitiatedLoadout; }
		void Start() const { Owner.bHasInitiatedLoadout = true; }
		[[nodiscard]] bool HasSlot(FGameplayTag Slot) const { return Owner.HasSlotConfig(Slot); }
		void EnsureSlots() const { Owner.EnsureAllConfiguredSlotsExist(); }
		void Publish(FEquipmentLoadoutApplyReport Report, bool bUpdateStatus = true) const
		{
			Owner.PublishLoadoutReport(MoveTemp(Report), bUpdateStatus);
		}
		[[nodiscard]] FGameplayTag Equip(FGameplayTag Slot, FGameplayTag Point, uint64 ExpectedGeneration) const
		{
			return Owner.EquipInstanceDirectlyForLoadout(Slot, Point, ExpectedGeneration);
		}
		[[nodiscard]] const auto& Defaults() const { return Owner.DefaultLoadout; }
		[[nodiscard]] const auto& Providers() const { return Owner.LoadoutProviders; }
		[[nodiscard]] bool ShouldFallback() const { return Owner.bFallbackToDefaultOnProviderFailure; }
		[[nodiscard]] int32 ProviderIndex() const { return Owner.ActiveLoadoutProviderIndex; }
		void SelectProvider(int32 Index, FName Source) const
		{
			Owner.ActiveLoadoutProviderIndex = Index;
			Owner.ActiveLoadoutProviderSource = Source;
		}
		void ClearProvider() const { Owner.ClearActiveLoadoutProvider(); }
		[[nodiscard]] auto& TimeoutTimer() const { return Owner.LoadoutProviderTimeoutTimer; }
		[[nodiscard]] float TimeoutSeconds() const { return Owner.ProviderTimeoutSeconds; }
		[[nodiscard]] auto& PendingHandles() const { return Owner.PendingLoadoutAssetHandles; }
		[[nodiscard]] auto& RetainedDefinitions() const { return Owner.PendingLoadoutDefinitions; }
		[[nodiscard]] const auto* FindTestDefinition(const FPrimaryAssetId& Id) const { return Owner.TestRegisteredDefinitions.Find(Id); }
	};

	struct FPrediction
	{
		using FModeKey = UEquipmentManagerComponent::FPredictedTriggerModeKey;
		UEquipmentManagerComponent& Owner;

		[[nodiscard]] uint16& LastRequestId() const { return Owner.LocalNextRequestId; }
		[[nodiscard]] int32 Limit() const { return Owner.MaxPendingEquipRequests; }
		[[nodiscard]] auto& Overlays() const { return Owner.PredictedOverlay; }
		[[nodiscard]] auto& Modules() const { return Owner.PredictedActiveModules; }
		[[nodiscard]] auto& Modes() const { return Owner.PredictedTriggerModes; }
		[[nodiscard]] auto& Timers() const { return Owner.PredictedTransitionTimers; }
		[[nodiscard]] auto& Phases() const { return Owner.QueuedPredictedPhases; }
		auto EffectiveSlots() const { return Owner.BuildCurrentStateMap(/*bIncludePredictedOverlay=*/true); }
		void ApplyMode(UEquipmentInstance& Item, int32 ComponentIndex, int32 ModeIndex) const
		{
			Owner.ApplyTriggerModeChange(Item, ComponentIndex, ModeIndex);
		}
		void Send(uint16 Id, const FEquipmentEquipRequest& Request, UEquipmentInstance* Expected) const
		{
			if (Owner.IsSimulatingPredictingClientForTest()) { return; }
			switch (Request.Kind)
			{
			case EEquipmentRequestKind::Equip:
				Owner.Server_RequestEquip(Id, Request.SlotTag, Expected, Request.PreferredPoint);
				break;
			case EEquipmentRequestKind::Unequip:
				Owner.Server_RequestUnequip(Id, Request.SlotTag, Expected);
				break;
			case EEquipmentRequestKind::Swap:
				Owner.Server_RequestSwapToSlot(Id, Request.SlotTag, Expected, Request.PreferredPoint);
				break;
			}
		}
	};

	struct FTransitions
	{
		UEquipmentManagerComponent& Owner;

		[[nodiscard]] auto& Phases(bool bPredicted) const { return bPredicted ? Owner.QueuedPredictedPhases : Owner.QueuedAuthorityPhases; }
		[[nodiscard]] auto& AuthorityTimers() const { return Owner.AuthorityTransitionTimers; }
		[[nodiscard]] auto& PredictedTimers() const { return Owner.PredictedTransitionTimers; }
		[[nodiscard]] auto& Overlays() const { return Owner.PredictedOverlay; }
		[[nodiscard]] uint64 LoadoutGeneration() const { return Owner.LoadoutResolutionGeneration; }
		[[nodiscard]] uint64 NextPlanId() const { return Owner.NextTransitionPlanId++; }
		[[nodiscard]] uint64 NextSequence() const { return Owner.NextEquipSequenceNumber++; }
		[[nodiscard]] FEquipmentSlotEntry* EditSlot(FGameplayTag Slot) const { return Owner.SlotList.FindEntryMutable(Slot); }
		void MarkDirty(FEquipmentSlotEntry& Entry) const { Owner.SlotList.MarkEntryDirty(Entry); }
		[[nodiscard]] FTimerDelegate AuthorityTimer(const FEquipmentTransitionStep& Step) const
		{
			return FTimerDelegate::CreateUObject(&Owner, &UEquipmentManagerComponent::OnAuthorityTransitionTimerExpired,
				Step.SlotTag, Step.ExpectedInstance);
		}
		[[nodiscard]] FTimerDelegate PredictedTimer(const FEquipmentTransitionStep& Step, uint16 RequestId) const
		{
			return FTimerDelegate::CreateUObject(&Owner, &UEquipmentManagerComponent::OnPredictedTransitionTimerExpired,
				Step.SlotTag, Step.ExpectedInstance, RequestId);
		}
	};
};
