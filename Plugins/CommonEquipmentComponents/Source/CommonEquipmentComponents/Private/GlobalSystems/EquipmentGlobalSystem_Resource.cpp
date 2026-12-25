#include "GlobalSystems/EquipmentGlobalSystem_Resource.h"
#include "GlobalSystems/EquipmentResourceReload.h"

#include "Components/EquipmentChambers.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Containers/AllowShrinking.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/Pawn.h"
#include "Math/UnrealMathUtility.h"
#include "Math/NumericLimits.h"
#include "StructUtils/StructView.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_EDITOR
#include "EquipmentReloadInteraction.h"
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif
#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/EquipmentDebugTypes.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Resource)

namespace UE::CommonEquipment::Resource::Private
{
	// Without a shared key we can account for a count, but cannot know which ID was accepted.
	// Keep all candidate IDs through a partial update so a later rejection can still name any of them.
	static void ReconcileUnkeyed(FComponentLocalState_Resource& Local, int32 NewCommits)
	{
		for (FPredictedResourceConsumption& Entry : Local.PendingPredictions)
		{
			if (Entry.Operation.IsAttempt() || Entry.bCoveredByUnkeyedCommit)
			{
				continue;
			}
			if (NewCommits <= 0)
			{
				return;
			}
			Entry.bCoveredByUnkeyedCommit = true;
			--NewCommits;
		}
		Local.PendingPredictions.RemoveAll([](const FPredictedResourceConsumption& Entry)
		{
			return Entry.bCoveredByUnkeyedCommit;
		});
	}

	static bool RecordDecision(FComponentState_Resource& State, const FEquipmentResourceOperation Operation)
	{
		if (Operation.ActivationId == 0 || State.HasResolved(Operation))
		{
			return false;
		}

		// A closed activation supersedes every individual attempt, including any extra client shots.
		if (Operation.Attempt == 0)
		{
			State.ResolvedOperations.RemoveAll([Operation](const FEquipmentResourceReceipt& Previous)
			{
				return Operation.SameActivation(Previous.First);
			});
		}
		else if (!State.ResolvedOperations.IsEmpty())
		{
			FEquipmentResourceReceipt& Last{ State.ResolvedOperations.Last() };
			if (Last.First.SameActivation(Operation) && Last.LastAttempt == Operation.Attempt - 1)
			{
				Last.LastAttempt = Operation.Attempt;
				return true;
			}
		}
		constexpr int32 MaxReceipts{ 32 };
		if (State.ResolvedOperations.Num() >= MaxReceipts)
		{
			State.ResolvedOperations.RemoveAt(0, 1, EAllowShrinking::No);
		}
		State.ResolvedOperations.Add({ Operation, Operation.Attempt });
		return true;
	}

	[[nodiscard]] static bool SupportsPassiveRegen(const FEquipmentComponent_Resource& Comp)
	{
		return Comp.RefillMode == EEquipmentResourceRefillMode::PassiveRegen
			|| Comp.RefillMode == EEquipmentResourceRefillMode::ManualAndPassive;
	}

	[[nodiscard]] static bool SupportsManualReload(const FEquipmentComponent_Resource& Comp)
	{
		return Comp.RefillMode == EEquipmentResourceRefillMode::ManualReload
			|| Comp.RefillMode == EEquipmentResourceRefillMode::ManualAndPassive;
	}

	[[nodiscard]] static bool IsReserveInfinite(const FEquipmentComponent_Resource& Comp, UObject* Provider)
	{
		if (Comp.bInfiniteReserve)
		{
			return true;
		}
		if (!Comp.ReserveResourceTag.IsValid())
		{
			// Only manually reloadable pools draw on implicit internal spares.
			return Comp.StorageMode == EEquipmentResourceStorageMode::PerItem && SupportsManualReload(Comp);
		}
		return Provider && IEquipmentResourceProviderInterface::Execute_HasInfiniteResource(Provider, Comp.ReserveResourceTag);
	}

	[[nodiscard]] static float GetReserveBalance(const FEquipmentComponent_Resource& Comp, UObject* Provider)
	{
		if (!Provider || !Comp.ReserveResourceTag.IsValid())
		{
			return 0.0f;
		}
		return FMath::Max(0.0f, IEquipmentResourceProviderInterface::Execute_GetResourceAmount(Provider, Comp.ReserveResourceTag));
	}

}

namespace UE::CommonEquipment::Reload
{
	void EmitLifecycleTags(
		UEquipmentInstance& Instance,
		UObject* Instigator,
		const FEquipmentComponent_Resource& Comp,
		const float OldAmount,
		const float NewAmount,
		const float MaxCapacity,
		const bool bWasOverheated,
		const bool bNewOverheated)
	{
		FEquipmentResourceChangedPayload Payload;
		Payload.ResourceIdTag = Comp.ResourceIdTag;
		Payload.ReserveResourceTag = Comp.ReserveResourceTag;
		Payload.OldAmount = OldAmount;
		Payload.NewAmount = NewAmount;
		Payload.MaxCapacity = MaxCapacity;
		Payload.bIsOverheated = bNewOverheated;

		if (Comp.ChangedEventTag.IsValid())
		{
			FEquipmentEvent ChangedEv;
			ChangedEv.EventTag = Comp.ChangedEventTag;
			ChangedEv.Payload = FInstancedStruct::Make(Payload);
			ChangedEv.Instigator = Instigator;
			Instance.BroadcastEquipmentEvent(ChangedEv);
		}

		if (bNewOverheated != bWasOverheated && Comp.OverheatChangedEventTag.IsValid())
		{
			FEquipmentEvent OverheatEv;
			OverheatEv.EventTag = Comp.OverheatChangedEventTag;
			OverheatEv.Payload = FInstancedStruct::Make(Payload);
			OverheatEv.Instigator = Instigator;
			Instance.BroadcastEquipmentEvent(OverheatEv);
		}

		if (NewAmount <= KINDA_SMALL_NUMBER && OldAmount > KINDA_SMALL_NUMBER && Comp.EmptyEventTag.IsValid())
		{
			FEquipmentEvent EmptyEv;
			EmptyEv.EventTag = Comp.EmptyEventTag;
			EmptyEv.Payload = FInstancedStruct::Make(Payload);
			EmptyEv.Instigator = Instigator;
			Instance.BroadcastEquipmentEvent(EmptyEv);
		}
	}
} // namespace UE::CommonEquipment::Reload

const UScriptStruct* UEquipmentGlobalSystem_Resource::GetTargetComponentType() const
{
	return FEquipmentComponent_Resource::StaticStruct();
}

namespace UE::CommonEquipment::Chamber
{
	// Resolve a unique pool without invoking reserve provider callbacks for a chamber-only operation.
	[[nodiscard]] static const FEquipmentComponent_Resource* FindPool(UEquipmentInstance* Item, FGameplayTag Id, int32& OutIndex)
	{
		const auto* Def{ IsValid(Item) ? Item->GetDefinition() : nullptr };
		if (!Def)
		{
			return nullptr;
		}
		OutIndex = INDEX_NONE;
		for (int32 Index{}; Index < Def->GetNumComponents(); ++Index)
		{
			const auto* System{ Item->GetResolvedGlobalSystem(Index) };
			const auto* Handler{ System ? System->AsResourceHandler() : nullptr };
			if (Handler && Handler->MatchesResourceComponent(Def->GetComponentAt(Index), Id))
			{
				if (OutIndex != INDEX_NONE)
				{
					return nullptr;
				}
				OutIndex = Index;
			}
		}
		const auto* Comp{ OutIndex != INDEX_NONE ? Def->GetComponentAt(OutIndex).GetPtr<FEquipmentComponent_Resource>() : nullptr };
		return Comp && Enabled(*Comp) ? Comp : nullptr;
	}
}

bool UEquipmentGlobalSystem_Resource::QueryEquipmentChambers(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag,
	FEquipmentChamberInfo& OutInfo)
{
	OutInfo = {};
	int32 Index{};
	const auto* Comp{ UE::CommonEquipment::Chamber::FindPool(Instance, ResourceIdTag, Index) };
	if (!Comp)
	{
		return false;
	}
	const auto Context{ BindForUpdate(*Instance, Index, FEquipmentComponent_Resource::StaticStruct()) };
	const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() };
	if (!State || !State->bInitialized)
	{
		return false;
	}
	float Total{};
	bool bOverheated{};
	FEquipmentChamberState Chambers;
	EvaluateEffectiveResource(*Comp, *State, Context.HasAuthority() ? nullptr : Context.GetLocalState<FComponentLocalState_Resource>(),
		GetServerNow(Context), Total, bOverheated, nullptr, &Chambers);
	OutInfo.ChamberCapacity = Comp->ChamberCapacity;
	OutInfo.ChamberedRounds = UE::CommonEquipment::Chamber::Count(Chambers);
	OutInfo.MagazineCapacity = static_cast<int32>(Comp->MaxCapacity);
	OutInfo.MagazineRounds = static_cast<int32>(Total) - OutInfo.ChamberedRounds;
	if (Comp->ChamberTracking == EEquipmentChamberTracking::Independent)
	{
		OutInfo.NextChamberIndex = Chambers.LoadedMask ? Chambers.NextIndex : INDEX_NONE;
		OutInfo.LoadedChambers.Reserve(Comp->ChamberCapacity);
		for (int32 I{}; I < Comp->ChamberCapacity; ++I)
		{
			OutInfo.LoadedChambers.Add((Chambers.LoadedMask & (1u << I)) != 0);
		}
	}
	return true;
}

bool UEquipmentGlobalSystem_Resource::CycleEquipmentChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag)
{
	return UpdateChamber(Instance, ResourceIdTag, INDEX_NONE);
}

bool UEquipmentGlobalSystem_Resource::SelectEquipmentChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag, int32 ChamberIndex)
{
	return ChamberIndex >= 0 && UpdateChamber(Instance, ResourceIdTag, ChamberIndex);
}

bool UEquipmentGlobalSystem_Resource::UpdateChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag, int32 ChamberIndex)
{
	int32 Index{};
	const auto* Comp{ UE::CommonEquipment::Chamber::FindPool(Instance, ResourceIdTag, Index) };
	if (!Comp)
	{
		return false;
	}
	const auto Context{ BindForUpdate(*Instance, Index, FEquipmentComponent_Resource::StaticStruct()) };
	auto* State{ Context.EditReplicatedState<FComponentState_Resource>() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!Context.HasAuthority() || !Context.Manager || !Context.Manager->IsInstanceAttachedToLiveSlot(Instance)
		|| !State || !State->bInitialized || State->Reload.bIsReloading || State->Reload.bTriggerBlockedByReload
		|| !Local || Local->bTransferring || !Local->ObservedReload.bSlotted)
	{
		return false;
	}
	auto& Chambers{ State->Chambers };
	if (ChamberIndex == INDEX_NONE)
	{
		const int32 Loaded{ UE::CommonEquipment::Chamber::Count(Chambers) };
		if (Loaded >= Comp->ChamberCapacity || Loaded >= State->AnchorAmount)
		{
			return false;
		}
		UE::CommonEquipment::Chamber::Fill(*Comp, Chambers, State->AnchorAmount);
	}
	else
	{
		if (Comp->ChamberTracking != EEquipmentChamberTracking::Independent || ChamberIndex >= Comp->ChamberCapacity
			|| !(Chambers.LoadedMask & (1u << ChamberIndex)))
		{
			return false;
		}
		if (Chambers.NextIndex == ChamberIndex)
		{
			return true;
		}
		Chambers.NextIndex = static_cast<uint8>(ChamberIndex);
	}
	++State->Revision;
	Context.MarkReplicatedStateDirty();
	NotifyResourceChangedSafe(*Instance, Index, Local);
	return true;
}

void UEquipmentGlobalSystem_Resource::PreparePersistentState(const FConstStructView ComponentData,
	const EEquipmentStateScope Scope, const FStructView StateCopy, const double ServerTime) const
{
	if (Scope != EEquipmentStateScope::Replicated)
	{
		return;
	}
	const auto& Comp{ ComponentData.Get<FEquipmentComponent_Resource>() };
	auto& State{ StateCopy.Get<FComponentState_Resource>() };
	FComponentState_Resource Saved{};
	Saved.bInitialized = State.bInitialized;
	Saved.Chambers = State.Chambers;
	Saved.Reload = UE::CommonEquipment::Reload::Snapshot(Comp, State.Reload, State.Chambers, ServerTime, false);
	EvaluateLazyRegen(Comp, State, ServerTime, Saved.AnchorAmount, Saved.bOverheated);

	// Freeze the pool at time zero. Once regeneration has begun the amount already
	// includes all earned units, so only the delay may precede that instant.
	if (UE::CommonEquipment::Resource::Private::SupportsPassiveRegen(Comp))
	{
		const double Delay{ FMath::Max(0.0, static_cast<double>(Comp.RegenDelaySeconds)) };
		Saved.AnchorServerTime = -FMath::Clamp(ServerTime - State.AnchorServerTime, 0.0, Delay);
	}
	State = MoveTemp(Saved);
}

void UEquipmentGlobalSystem_Resource::OnPersistentStateRestored(const FConstStructView ComponentData,
	const EEquipmentStateScope Scope, const FStructView State, const double ServerTime) const
{
	if (Scope != EEquipmentStateScope::Replicated)
	{
		return;
	}
	const auto& Comp{ ComponentData.Get<FEquipmentComponent_Resource>() };
	auto& Saved{ State.Get<FComponentState_Resource>() };
	FComponentState_Resource Restored{};
	if (Saved.bInitialized && FMath::IsFinite(Saved.AnchorAmount))
	{
		Restored.bInitialized = true;
		Restored.AnchorAmount = FMath::Clamp(Saved.AnchorAmount, 0.0f, UE::CommonEquipment::Chamber::Capacity(Comp));
		if (UE::CommonEquipment::Chamber::Enabled(Comp))
		{
			UE::CommonEquipment::Chamber::Restore(Comp, Restored, Saved.Chambers);
		}
		Restored.Reload = UE::CommonEquipment::Reload::Snapshot(Comp, Saved.Reload, Restored.Chambers, ServerTime, true);
		Restored.bOverheated = Comp.bOverheatWhenDepleted && Saved.bOverheated;
		Restored.AnchorServerTime = ServerTime;
		if (UE::CommonEquipment::Resource::Private::SupportsPassiveRegen(Comp) && FMath::IsFinite(Saved.AnchorServerTime))
		{
			const double Delay{ FMath::Max(0.0, static_cast<double>(Comp.RegenDelaySeconds)) };
			Restored.AnchorServerTime += FMath::Clamp(Saved.AnchorServerTime, -Delay, 0.0);
		}
	}
	// Revisions, consumption counters and prediction receipts are instance-local.
	Saved = MoveTemp(Restored);
}

void UEquipmentGlobalSystem_Resource::OnSlotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_Resource* Comp = ComponentData.GetPtr<FEquipmentComponent_Resource>();
	if (!Comp)
	{
		return;
	}

	auto* RepState = Context.EditReplicatedState<FComponentState_Resource>();
	FComponentLocalState_Resource* LocalState = Context.GetLocalState<FComponentLocalState_Resource>();

	if (Context.HasAuthority() && RepState && !RepState->ResolvedOperations.IsEmpty())
	{
		// Also protect instances slotted outside the snapshot path.
		RepState->ResolvedOperations.Reset();
		Context.MarkReplicatedStateDirty();
	}
	if (Context.HasAuthority() && RepState && Comp->StorageMode == EEquipmentResourceStorageMode::PerItem && !RepState->bInitialized)
	{
		const double Now = GetServerNow(Context);
		RepState->AnchorAmount = FMath::Clamp(Comp->InitialAmount, 0.0f, UE::CommonEquipment::Chamber::InitialLimit(*Comp));
		if (UE::CommonEquipment::Chamber::Enabled(*Comp))
		{
			RepState->AnchorAmount = FMath::FloorToFloat(RepState->AnchorAmount);
			if (Comp->bStartChambered || Comp->MaxCapacity == 0)
			{
				UE::CommonEquipment::Chamber::Fill(*Comp, RepState->Chambers, RepState->AnchorAmount);
			}
		}
		RepState->AnchorServerTime = Now;
		RepState->bInitialized = true;
		RepState->bOverheated = false;
		Context.MarkReplicatedStateDirty();
		NotifyResourceChangedSafe(Context.Instance, Context.ComponentIndex, LocalState);
		const auto AfterSeed{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
		LocalState = AfterSeed.GetLocalState<FComponentLocalState_Resource>();
	}

	if (LocalState)
	{
		LocalState->ResetPredictions(Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>());
		LocalState->ObservedReload.bSlotted = true;
		OnReloadHistoryChanged(Context, ComponentData, false);
	}
}

void UEquipmentGlobalSystem_Resource::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	if (FComponentLocalState_Resource* LocalState = Context.GetLocalState<FComponentLocalState_Resource>())
	{
		if (const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() }; State && Context.HasAuthority())
		{
			InterruptReload(Context, ComponentData, State->Reload.Run);
			LocalState = BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct())
				.GetLocalState<FComponentLocalState_Resource>();
			if (!LocalState) { return; }
		}
		LocalState->ResetPredictions();
		LocalState->bTransferring = LocalState->bInterruptPending = false;
		LocalState->PredictedReload = {};
		LocalState->bReloadPlaybackSuppressed = false;
		LocalState->ObservedReload = {};
	}
}

void UEquipmentGlobalSystem_Resource::OnOwnerControllerChanged(
	const FEquipmentGlobalContext& Context, const FConstStructView ComponentData) const
{
	if (FComponentLocalState_Resource* LocalState{ Context.GetLocalState<FComponentLocalState_Resource>() })
	{
		const bool bHadPending{ LocalState->HasPendingPredictions() || LocalState->PredictedReload.bActive };
		auto* RepState{ Context.EditReplicatedState<FComponentState_Resource>() };
		LocalState->ResetPredictions(Context.GetReplicatedState<FComponentState_Resource>());
		LocalState->PredictedReload = {};
		if (Context.HasAuthority() && RepState)
		{
			InterruptReload(Context, ComponentData, RepState->Reload.Run);
			const auto AfterInterrupt{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
			RepState = AfterInterrupt.EditReplicatedState<FComponentState_Resource>();
			LocalState = AfterInterrupt.GetLocalState<FComponentLocalState_Resource>();
			if (!RepState || !LocalState) { return; }
			++RepState->Reload.Run.OwnerEpoch;
			Context.MarkReplicatedStateDirty();
		}
		if (Context.HasAuthority() && RepState && !RepState->ResolvedOperations.IsEmpty())
		{
			RepState->ResolvedOperations.Reset();
			Context.MarkReplicatedStateDirty();
		}
		if (bHadPending)
		{
			NotifyResourceChangedSafe(Context.Instance, Context.ComponentIndex, LocalState);
		}
	}
}

void UEquipmentGlobalSystem_Resource::OnReplicatedStateChanged(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	if (Context.HasAuthority())
	{
		return;
	}

	const FComponentState_Resource* RepState{ Context.GetReplicatedState<FComponentState_Resource>() };
	FComponentLocalState_Resource* LocalState{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!RepState || !LocalState)
	{
		return;
	}

	const double Now{ GetServerNow(Context) };
	PruneExpiredPredictions(*LocalState, *RepState, Now);

	const int32 RevisionDelta{ RepState->Revision - LocalState->LastSeenRevision };
	const int32 ConsumeDelta{ RepState->ConsumeSequence - LocalState->LastSeenConsumeSequence };

	if (ConsumeDelta < 0 || RevisionDelta < ConsumeDelta)
	{
		// A clock reset replaces the baseline. Extra reload revisions never settle a pending shot.
		LocalState->PendingPredictions.Reset();
	}
	else if (RepState->UnkeyedConsumeSequence != LocalState->LastSeenUnkeyedSequence)
	{
		UE::CommonEquipment::Resource::Private::ReconcileUnkeyed(
			*LocalState, RepState->UnkeyedConsumeSequence - LocalState->LastSeenUnkeyedSequence);
	}

	LocalState->LastSeenRevision = RepState->Revision;
	LocalState->LastSeenConsumeSequence = RepState->ConsumeSequence;
	LocalState->LastSeenUnkeyedSequence = RepState->UnkeyedConsumeSequence;
	OnReloadHistoryChanged(Context, ComponentData, false);

	NotifyResourceChangedSafe(Context.Instance, Context.ComponentIndex,
		BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()).GetLocalState<FComponentLocalState_Resource>());
}

TInstancedStruct<FEquipmentLocalReadModel> UEquipmentGlobalSystem_Resource::PublishLocalReadModel(
	FConstStructView Config, FConstStructView Replicated, FConstStructView Local, double ServerTime) const
{
	TInstancedStruct<FEquipmentLocalReadModel> Result;
	const auto& Comp{ Config.Get<FEquipmentComponent_Resource>() };
	if (const auto* State{ Replicated.GetPtr<FComponentState_Resource>() })
	{
		auto& Model{ Result.InitializeAs<FEquipmentResourceReadModel>() };
		Model.bReloading = State->Reload.bIsReloading;
		Model.bHasItemBalance = Comp.StorageMode == EEquipmentResourceStorageMode::PerItem;
		if (Model.bHasItemBalance)
		{
			Model.Capacity = UE::CommonEquipment::Chamber::Capacity(Comp);
			EvaluateEffectiveResource(Comp, *State, Local.GetPtr<FComponentLocalState_Resource>(), ServerTime,
				Model.Amount, Model.bOverheated);
		}
	}
	return Result;
}

bool UEquipmentGlobalSystem_Resource::MatchesResourceComponent(
	const FConstStructView ComponentData,
	const FGameplayTag ResourceIdTag) const
{
	const FEquipmentComponent_Resource* Comp = ComponentData.GetPtr<FEquipmentComponent_Resource>();
	if (!Comp)
	{
		return false;
	}
	return !ResourceIdTag.IsValid() || Comp->ResourceIdTag == ResourceIdTag;
}

bool UEquipmentGlobalSystem_Resource::SupportsReloadBinding(const FConstStructView ComponentData) const
{
	const auto* Comp{ ComponentData.GetPtr<FEquipmentComponent_Resource>() };
	return Comp && Comp->StorageMode == EEquipmentResourceStorageMode::PerItem
		&& UE::CommonEquipment::Resource::Private::SupportsManualReload(*Comp);
}

bool UEquipmentGlobalSystem_Resource::QueryResourceInfo(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	FEquipmentResourceQuery& OutInfo) const
{
	return QueryPool(Context, ComponentData, OutInfo, nullptr);
}

bool UEquipmentGlobalSystem_Resource::QueryPool(const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData, FEquipmentResourceQuery& OutInfo, FEquipmentChamberState* OutReloadChambers) const
{
	const FEquipmentComponent_Resource* Comp = ComponentData.GetPtr<FEquipmentComponent_Resource>();
	if (!Comp)
	{
		return false;
	}

	OutInfo = FEquipmentResourceQuery();
	OutInfo.ResourceIdTag = Comp->ResourceIdTag;
	OutInfo.ResourceComponentIndex = Context.ComponentIndex;
	OutInfo.ReserveResourceTag = Comp->ReserveResourceTag;

	UObject* Provider{ Context.Manager && Comp->ReserveResourceTag.IsValid() && !Comp->bInfiniteReserve
		? Context.Manager->ResolveResourceProvider() : nullptr };
	OutInfo.bHasInfiniteReserve = UE::CommonEquipment::Resource::Private::IsReserveInfinite(*Comp, Provider);
	if (!OutInfo.bHasInfiniteReserve)
	{
		OutInfo.ReserveAmount = UE::CommonEquipment::Resource::Private::GetReserveBalance(*Comp, Provider);
	}

	if (Comp->StorageMode == EEquipmentResourceStorageMode::DirectFromProvider)
	{
		OutInfo.bInfiniteBalance = OutInfo.bHasInfiniteReserve;
		OutInfo.CurrentAmount = OutInfo.ReserveAmount;
		OutInfo.MaxCapacity = OutInfo.CurrentAmount;

		OutInfo.bIsOverheated = false;
		return true;
	}

	const auto* RepState{ Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>() };
	const auto* LocalState{ Context.Instance.GetLocalStateView(Context.ComponentIndex).GetPtr<FComponentLocalState_Resource>() };
	if (!RepState)
	{
		return false;
	}

	const double Now{ GetServerNow(Context) };
	const bool bIsClient{ !Context.HasAuthority() };
	float CurrentAmount = 0.0f;
	bool bOverheated = false;
	bool bHasPendingPrediction{ false };
	FEquipmentChamberState Chambers;
	EvaluateEffectiveResource(
		*Comp,
		*RepState,
		bIsClient ? LocalState : nullptr,
		Now,
		CurrentAmount,
		bOverheated,
		&bHasPendingPrediction,
		&Chambers);

	OutInfo.CurrentAmount = CurrentAmount;
	OutInfo.MaxCapacity = UE::CommonEquipment::Chamber::Capacity(*Comp);

	OutInfo.bIsOverheated = bOverheated;
	OutInfo.bHasPendingPrediction = bHasPendingPrediction;

	const bool bNeedsRefill{ bOverheated || (CurrentAmount + KINDA_SMALL_NUMBER) < OutInfo.MaxCapacity };

	OutInfo.bRequiresContinuousRefresh = bHasPendingPrediction || (bNeedsRefill && Comp->RegenRatePerSecond > 0.0f
		&& UE::CommonEquipment::Resource::Private::SupportsPassiveRegen(*Comp));
	if (UE::CommonEquipment::Resource::Private::SupportsManualReload(*Comp))
	{
		OutInfo.bAutoReloadWhenEmpty = Comp->bAutoReloadWhenEmpty && Comp->DepletionPolicy == EEquipmentResourceDepletionPolicy::KeepEmpty;
		const auto& Reload{ bIsClient && LocalState && LocalState->PredictedReload.bActive
			? LocalState->PredictedReload.State : RepState->Reload };
		const float Capacity{ OutInfo.MaxCapacity };
		const float Reserve{ OutInfo.ReserveAmount };
		UE::CommonEquipment::Reload::Describe(Context, *Comp, Reload, Chambers, Now, OutInfo);
		if (OutReloadChambers)
		{
			*OutReloadChambers = Chambers;
		}
		else
		{
			// Public balances always expose the combined capacity and the provider's actual balance.
			OutInfo.MaxCapacity = Capacity;
			OutInfo.ReserveAmount = Reserve;
		}
	}
	return true;
}

bool UEquipmentGlobalSystem_Resource::CanConsumeResource(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const float Amount) const
{
	const auto* Comp{ ComponentData.GetPtr<FEquipmentComponent_Resource>() };
	if (!Comp || !FMath::IsFinite(Amount) || Amount < 0.0f || IsTriggerBlockedByReload(Context, ComponentData))
	{
		return false;
	}
	if (Comp->StorageMode == EEquipmentResourceStorageMode::DirectFromProvider)
	{
		UObject* Provider{ Context.Manager ? Context.Manager->ResolveResourceProvider() : nullptr };
		return UE::CommonEquipment::Resource::Private::IsReserveInfinite(*Comp, Provider)
			|| UE::CommonEquipment::Resource::Private::GetReserveBalance(*Comp, Provider) >= Amount;
	}
	const auto* RepState{ Context.GetReplicatedState<FComponentState_Resource>() };
	if (!RepState)
	{
		return false;
	}
	const auto* Local{ Context.HasAuthority() ? nullptr : Context.GetLocalState<FComponentLocalState_Resource>() };
	float Available{};
	bool bOverheated{};
	FEquipmentChamberState Chambers;
	EvaluateEffectiveResource(*Comp, *RepState, Local, GetServerNow(Context), Available, bOverheated, nullptr, &Chambers);
	return !bOverheated && Available >= Amount && UE::CommonEquipment::Chamber::CanSpend(*Comp, Chambers, Amount);
}

namespace UE::CommonEquipment::Resource::Private
{
	// No world, adapter, provider or notification access during a magazine mutation.
	[[nodiscard]] static bool DebitMagazine(const FEquipmentComponent_Resource& Comp, FComponentState_Resource& State,
		const FEquipmentResourceOperation Operation, const double Now, const float Amount, float& OutOldAmount, bool& bOutWasOverheated)
	{
		UEquipmentGlobalSystem_Resource::EvaluateLazyRegen(Comp, State, Now, OutOldAmount, bOutWasOverheated);
		if (bOutWasOverheated || OutOldAmount < Amount || !Chamber::CanSpend(Comp, State.Chambers, Amount))
		{
			return false;
		}
		State.AnchorAmount = OutOldAmount - Amount;
		Chamber::Spend(Comp, State.Chambers, Amount, State.AnchorAmount);
		State.AnchorServerTime = Now;
		State.bOverheated = Comp.bOverheatWhenDepleted && State.AnchorAmount <= KINDA_SMALL_NUMBER;
		if (State.AnchorAmount <= KINDA_SMALL_NUMBER)
		{
			UE::CommonEquipment::Reload::Drained(Comp, State.Reload);
		}
		++State.Revision;
		++State.ConsumeSequence;
		if (Operation.IsAttempt())
		{
			RecordDecision(State, Operation);
		}
		else
		{
			++State.UnkeyedConsumeSequence;
		}
		return true;
	}
}

bool UEquipmentGlobalSystem_Resource::CommitConsumeResource(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const float Amount,
	int32* OutPredictionId) const
{
	if (OutPredictionId)
	{
		*OutPredictionId = 0;
	}

	const FEquipmentComponent_Resource* Comp = ComponentData.GetPtr<FEquipmentComponent_Resource>();
	if (!Comp)
	{
		return false;
	}

	if (!CanConsumeResource(Context, ComponentData, Amount))
	{
		if (Context.HasAuthority() && Context.ResourceOperation.IsAttempt())
		{
			ResolveResourceOperation(Context, ComponentData, Context.ResourceOperation);
		}
		return false;
	}

	if (Comp->StorageMode == EEquipmentResourceStorageMode::DirectFromProvider)
	{
		if (Amount == 0.0f || !Context.HasAuthority())
		{
			return true;
		}

		UObject* Provider = Context.Manager ? Context.Manager->ResolveResourceProvider() : nullptr;
		if (UE::CommonEquipment::Resource::Private::IsReserveInfinite(*Comp, Provider))
		{
			return true;
		}
		if (!Provider || !Comp->ReserveResourceTag.IsValid())
		{
			return false;
		}

		const float OldAmount = UE::CommonEquipment::Resource::Private::GetReserveBalance(*Comp, Provider);
		if (!IsValid(Provider) || !Context.Manager || Context.Manager->ResolveResourceProvider() != Provider
			|| !Context.Manager->IsInstanceAttachedToLiveSlot(&Context.Instance))
		{
			return false;
		}
		// A partial withdrawal is useful for reloads but can never pay for a shot.
		if (!IEquipmentResourceProviderInterface::Execute_TryConsumeResourceExact(Provider, Comp->ReserveResourceTag, Amount))
		{
			return false;
		}

		const float NewAmount = UE::CommonEquipment::Resource::Private::GetReserveBalance(*Comp, Provider);
		PublishConsumption(Context, Provider, OldAmount, NewAmount, false, false);
		return true;
	}

	const auto* RepState{ Context.GetReplicatedState<FComponentState_Resource>() };
	FComponentLocalState_Resource* LocalState = Context.GetLocalState<FComponentLocalState_Resource>();
	if (!RepState)
	{
		return false;
	}

	const FEquipmentResourceOperation Operation{ Context.ResourceOperation };
	if (Operation.IsAttempt() && RepState->HasResolved(Operation))
	{
		// A replicated decision may precede the local timer. Never apply its cost twice.
		return !Context.HasAuthority();
	}
	if (Amount == 0.0f)
	{
		// A free attempt may settle a different client cost, but must never debit or restart regen.
		if (Context.HasAuthority() && Operation.IsAttempt())
		{
			ResolveResourceOperation(Context, ComponentData, Operation);
		}
		return true;
	}

	const double Now{ GetServerNow(Context) };
	if (!Context.HasAuthority())
	{
		if (!LocalState)
		{
			return false;
		}
		PruneExpiredPredictions(*LocalState, *RepState, Now);
		if (Operation.IsAttempt())
		{
			if (const FPredictedResourceConsumption* Existing{ LocalState->PendingPredictions.FindByPredicate(
				[Operation](const FPredictedResourceConsumption& Entry) { return Operation.Resolves(Entry.Operation); }) })
			{
				if (OutPredictionId)
				{
					*OutPredictionId = Existing->PredictionId;
				}
				return true;
			}
		}
		if (LocalState->PendingPredictions.IsEmpty())
		{
			LocalState->ResetPredictions(RepState);
		}

		const int32 NewPredictionId{ LocalState->NextPredictionId == MAX_int32 ? 1 : LocalState->NextPredictionId + 1 };
		LocalState->NextPredictionId = NewPredictionId;
		LocalState->PendingPredictions.Add({ NewPredictionId, Operation, Amount, Now });
		if (OutPredictionId)
		{
			*OutPredictionId = NewPredictionId;
		}
		const bool bSuppress{ Operation.IsAttempt() && !LocalState->bReloadPlaybackSuppressed
			&& (LocalState->PredictedReload.bActive || RepState->Reload.bIsReloading) };
		if (bSuppress)
		{
			LocalState->bReloadPlaybackSuppressed = true;
			LocalState->ReloadPlaybackPool = Comp->ResourceIdTag;
		}
		Context.Instance.DispatchResourceNotification([Item = TWeakObjectPtr<UEquipmentInstance>{ &Context.Instance },
			Index = Context.ComponentIndex, bSuppress, Pool = Comp->ResourceIdTag]()
		{
			if (UEquipmentInstance* Instance{ Item.Get() })
			{
				if (bSuppress)
				{
					Instance->SyncReloadVisualState(Pool);
				}
				NotifyResourceChangedSafe(*Instance, Index,
					BindForUpdate(*Instance, Index, FEquipmentComponent_Resource::StaticStruct()).GetLocalState<FComponentLocalState_Resource>());
			}
		});
		return true;
	}

	float OldAmount{};
	bool bWasOverheated{};
	auto* WritableState{ Context.EditReplicatedState<FComponentState_Resource>() };
	if (!WritableState || !UE::CommonEquipment::Resource::Private::DebitMagazine(*Comp, *WritableState, Operation, Now, Amount, OldAmount, bWasOverheated))
	{
		return false;
	}
	Context.MarkReplicatedStateDirty();
	PublishConsumption(Context, nullptr, OldAmount, RepState->AnchorAmount, bWasOverheated, RepState->bOverheated);
	return true;
}

void UEquipmentGlobalSystem_Resource::PublishConsumption(const FEquipmentGlobalContext& Context, UObject* Provider,
	const float OldAmount, const float NewAmount, const bool bWasOverheated, const bool bNewOverheated)
{
	// A shot can reenter the manager. Keep values and weak identities, never borrowed state views.
	Context.Instance.DispatchResourceNotification(
		[Item = TWeakObjectPtr<UEquipmentInstance>{ &Context.Instance }, Reserve = TWeakObjectPtr<UObject>{ Provider },
			Slot = Context.SlotTag, Index = Context.ComponentIndex, OldAmount, NewAmount, bWasOverheated, bNewOverheated]()
	{
		UEquipmentInstance* Instance{ Item.Get() };
		const UEquipmentDefinition* Def{ Instance ? Instance->GetDefinition() : nullptr };
		const auto* Comp{ Def ? Def->GetComponentAt(Index).GetPtr<FEquipmentComponent_Resource>() : nullptr };
		if (!Comp)
		{
			return;
		}

		const bool bDirect{ Comp->StorageMode == EEquipmentResourceStorageMode::DirectFromProvider };
		NotifyResourceChangedSafe(*Instance, Index,
			BindForUpdate(*Instance, Index, FEquipmentComponent_Resource::StaticStruct()).GetLocalState<FComponentLocalState_Resource>());
		UE::CommonEquipment::Reload::EmitLifecycleTags(*Instance, Instance->GetOwnerPawn(), *Comp,
			OldAmount, NewAmount, bDirect ? OldAmount : UE::CommonEquipment::Chamber::Capacity(*Comp), bWasOverheated, bNewOverheated);

		UEquipmentManagerComponent* Manager{ Instance->GetOwningManager() };
		if (Manager && bDirect)
		{
			// Honor the paid shot's notification scope for every item sharing the reserve.
			Manager->NotifyReserveChanged(Comp->ReserveResourceTag);
		}
		if (!Manager || NewAmount > KINDA_SMALL_NUMBER || Comp->DepletionPolicy != EEquipmentResourceDepletionPolicy::RemoveItemWhenEmpty)
		{
			return;
		}
		const auto StillEmpty{ [&]()
		{
			if (bDirect)
			{
				UObject* CurrentProvider{ Reserve.Get() };
				return CurrentProvider && Manager->ResolveResourceProvider() == CurrentProvider
					&& !UE::CommonEquipment::Resource::Private::IsReserveInfinite(*Comp, CurrentProvider)
					&& UE::CommonEquipment::Resource::Private::GetReserveBalance(*Comp, CurrentProvider) <= KINDA_SMALL_NUMBER;
			}
			const auto* Current{ Instance->GetReplicatedStateView(Index).GetPtr<FComponentState_Resource>() };
			if (!Current)
			{
				return false;
			}
			float Amount{};
			bool bOverheated{};
			EvaluateLazyRegen(*Comp, *Current, Manager->GetServerWorldTimeSeconds(), Amount, bOverheated);
			return Amount <= KINDA_SMALL_NUMBER;
		} };
		Manager->RemoveEquipmentIf(Slot, Instance, EquipmentTags::RemoveReason_Consumed.GetTag(), StillEmpty, nullptr, Instance->GetOwnerPawn());
	});
}

void UEquipmentGlobalSystem_Resource::ResolveResourceOperation(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const FEquipmentResourceOperation Operation) const
{
	const FEquipmentComponent_Resource* Comp{ ComponentData.GetPtr<FEquipmentComponent_Resource>() };
	if (!Comp || Comp->StorageMode != EEquipmentResourceStorageMode::PerItem)
	{
		return;
	}

	if (Context.HasAuthority())
	{
		auto* State{ Context.EditReplicatedState<FComponentState_Resource>() };
		if (State && UE::CommonEquipment::Resource::Private::RecordDecision(*State, Operation))
		{
			// A rejected attempt still needs replication, even with no change to the balance.
			Context.MarkReplicatedStateDirty();
		}
		return;
	}

	FComponentLocalState_Resource* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (Local && Local->PendingPredictions.RemoveAll([Operation](const FPredictedResourceConsumption& Entry)
		{
			return Operation.Resolves(Entry.Operation);
		}) > 0)
	{
		NotifyResourceChangedSafe(Context.Instance, Context.ComponentIndex, Local);
	}
}

bool UEquipmentGlobalSystem_Resource::RejectPredictedConsumeResource(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const int32 PredictionId) const
{
	if (Context.HasAuthority() || PredictionId <= 0)
	{
		return false;
	}

	FComponentLocalState_Resource* LocalState{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!LocalState)
	{
		return false;
	}

	const int32 FoundIdx{ LocalState->PendingPredictions.IndexOfByPredicate(
		[PredictionId](const FPredictedResourceConsumption& Entry)
		{
			return Entry.PredictionId == PredictionId;
		}) };
	if (FoundIdx == INDEX_NONE)
	{
		return false;
	}

	const bool bUnkeyed{ !LocalState->PendingPredictions[FoundIdx].Operation.IsAttempt() };
	const bool bCovered{ LocalState->PendingPredictions[FoundIdx].bCoveredByUnkeyedCommit };
	LocalState->PendingPredictions.RemoveAt(FoundIdx);
	if (bUnkeyed)
	{
		UE::CommonEquipment::Resource::Private::ReconcileUnkeyed(*LocalState, bCovered ? 1 : 0);
	}
	NotifyResourceChangedSafe(Context.Instance, Context.ComponentIndex, LocalState);
	return true;
}

void UEquipmentGlobalSystem_Resource::EvaluateLazyRegen(
	const FEquipmentComponent_Resource& Comp,
	const FComponentState_Resource& RepState,
	const double Now,
	float& OutAmount,
	bool& OutOverheated)
{
	OutAmount = FMath::Clamp(RepState.AnchorAmount, 0.0f, UE::CommonEquipment::Chamber::Capacity(Comp));
	OutOverheated = RepState.bOverheated;

	if (!UE::CommonEquipment::Resource::Private::SupportsPassiveRegen(Comp)
		|| Comp.RegenRatePerSecond <= 0.0f
		|| Comp.MaxCapacity <= 0.0f)
	{
		return;
	}

	const double ElapsedAfterDelay = FMath::Max(0.0, (Now - RepState.AnchorServerTime) - static_cast<double>(Comp.RegenDelaySeconds));
	if (ElapsedAfterDelay > 0.0)
	{
		const float Regenerated = static_cast<float>(ElapsedAfterDelay * static_cast<double>(Comp.RegenRatePerSecond));
		OutAmount = FMath::Clamp(OutAmount + Regenerated, 0.0f, Comp.MaxCapacity);
	}

	if (OutOverheated)
	{
		const float RecoveryThreshold = Comp.MaxCapacity * FMath::Clamp(Comp.OverheatRecoveryRatio, 0.0f, 1.0f);
		if ((OutAmount + KINDA_SMALL_NUMBER) >= RecoveryThreshold || (OutAmount + KINDA_SMALL_NUMBER) >= Comp.MaxCapacity)
		{
			OutOverheated = false;
		}
	}
}

void UEquipmentGlobalSystem_Resource::EvaluateEffectiveResource(
	const FEquipmentComponent_Resource& Comp,
	const FComponentState_Resource& RepState,
	const FComponentLocalState_Resource* LocalState,
	const double Now,
	float& OutAmount,
	bool& OutOverheated,
	bool* OutHasPendingPrediction,
	FEquipmentChamberState* OutChambers)
{
	if (OutChambers)
	{
		*OutChambers = RepState.Chambers;
	}
	if (OutHasPendingPrediction)
	{
		*OutHasPendingPrediction = false;
	}

	if (!LocalState || LocalState->PendingPredictions.IsEmpty())
	{
		EvaluateLazyRegen(Comp, RepState, Now, OutAmount, OutOverheated);
		return;
	}

	// Avoid copying the receipt history on every HUD refresh and cost check.
	FComponentState_Resource SimState;
	SimState.AnchorAmount = RepState.AnchorAmount;
	SimState.Chambers = RepState.Chambers;
	SimState.AnchorServerTime = RepState.AnchorServerTime;
	SimState.bOverheated = RepState.bOverheated;
	bool bAnyActivePrediction{ false };

	for (const FPredictedResourceConsumption& Entry : LocalState->PendingPredictions)
	{
		if (Entry.bCoveredByUnkeyedCommit || RepState.HasResolved(Entry.Operation))
		{
			continue;
		}
		if (FMath::Abs(Now - Entry.PredictedServerTime) >= PredictionTimeoutSeconds)
		{
			continue;
		}

		bAnyActivePrediction = true;
		const double StepTime{ FMath::Max(SimState.AnchorServerTime, Entry.PredictedServerTime) };
		float AmountAtShot{ 0.0f };
		bool bOverheatedAtShot{ false };
		EvaluateLazyRegen(Comp, SimState, StepTime, AmountAtShot, bOverheatedAtShot);

		if (!UE::CommonEquipment::Chamber::CanSpend(Comp, SimState.Chambers, Entry.Cost))
		{
			continue;
		}
		const float NewAmount{ FMath::Max(0.0f, AmountAtShot - Entry.Cost) };
		UE::CommonEquipment::Chamber::Spend(Comp, SimState.Chambers, Entry.Cost, NewAmount);
		SimState.AnchorAmount = NewAmount;
		SimState.AnchorServerTime = StepTime;
		SimState.bOverheated = bOverheatedAtShot || (Comp.bOverheatWhenDepleted && NewAmount <= KINDA_SMALL_NUMBER);
	}

	if (OutHasPendingPrediction)
	{
		*OutHasPendingPrediction = bAnyActivePrediction;
	}

	if (OutChambers)
	{
		*OutChambers = SimState.Chambers;
	}
	EvaluateLazyRegen(Comp, SimState, Now, OutAmount, OutOverheated);
}

void UEquipmentGlobalSystem_Resource::PruneExpiredPredictions(
	FComponentLocalState_Resource& LocalState,
	const FComponentState_Resource& RepState,
	const double Now)
{
	LocalState.PendingPredictions.RemoveAll([&RepState, Now](const FPredictedResourceConsumption& Entry)
	{
		return RepState.HasResolved(Entry.Operation)
			|| FMath::Abs(Now - Entry.PredictedServerTime) >= PredictionTimeoutSeconds;
	});
}

void UEquipmentGlobalSystem_Resource::NotifyResourceChangedSafe(
	UEquipmentInstance& Instance,
	const int32 ComponentIndex,
	FComponentLocalState_Resource* LocalState)
{
	if (LocalState)
	{
		if (LocalState->bNotifyingStateChange)
		{
			return;
		}
		LocalState->bNotifyingStateChange = true;
		if (LocalState->bReloadPlaybackSuppressed && !LocalState->HasPendingPredictions())
		{
			LocalState->bReloadPlaybackSuppressed = false;
			const auto* Current{ Instance.GetReplicatedStateView(ComponentIndex).GetPtr<FComponentState_Resource>() };
			if (LocalState->PredictedReload.bActive || (Current && Current->Reload.bIsReloading))
			{
				Instance.SyncReloadVisualState(LocalState->ReloadPlaybackPool);
			}
		}
		Instance.NotifyResourceStateChanged(ComponentIndex);
		// A listener may have unequipped or replaced this item. Never keep a guard into borrowed storage.
		const auto Current{ BindForUpdate(Instance, ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
		if (auto* Refreshed{ Current.GetLocalState<FComponentLocalState_Resource>() })
		{
			Refreshed->bNotifyingStateChange = false;
		}
		return;
	}

	Instance.NotifyResourceStateChanged(ComponentIndex);
}

double UEquipmentGlobalSystem_Resource::GetServerNow(const FEquipmentGlobalContext& Context)
{
	if (Context.Manager)
	{
		return Context.Manager->GetServerWorldTimeSeconds();
	}
	if (const UWorld* World = Context.Instance.GetWorld())
	{
		return World->GetTimeSeconds();
	}
	return 0.0;
}

#if WITH_EDITOR
void UEquipmentGlobalSystem_Resource::ValidateBinding(const UEquipmentDefinition& Owner, int32 ComponentIndex, FDataValidationContext& Context) const
{
	const auto& Settings{ Owner.GetComponentAt(ComponentIndex).Get<FEquipmentComponent_Resource>() };
	if (Settings.ResourceIdTag.IsValid())
	{
		for (int32 Index{}; Index < ComponentIndex; ++Index)
		{
			const auto* Earlier{ Owner.GetComponentAt(Index).GetPtr<FEquipmentComponent_Resource>() };
			if (Earlier && Earlier->ResourceIdTag == Settings.ResourceIdTag)
			{
				Context.AddError(FText::FromString(FString::Printf(
					TEXT("Components[%d].ResourceIdTag duplicates '%s' on Components[%d]. Resource IDs must be unique even with different persistence IDs."),
					ComponentIndex, *Settings.ResourceIdTag.ToString(), Index)));
				break;
			}
		}
	}
	if (Settings.StorageMode == EEquipmentResourceStorageMode::PerItem)
	{
		if (Settings.RefillMode == EEquipmentResourceRefillMode::ManualReload || Settings.RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)
		{
			using EGate = EEquipmentReloadStageCompletionMode;
			for (const auto& Stage : Settings.ReloadStages)
			{
				if (Stage.CompletionMode == EGate::Timed) { continue; }
				if (Stage.CompletionMode != EGate::Interaction && Stage.Duration == 0)
				{
					Context.AddWarning(INVTEXT("Zero-duration hybrid reload has no timed window."));
				}
				int32 Logical{}, Physical{}, AI{};
				for (const auto& Data : Owner.Components)
				{
					const auto* Input{ Data.GetPtr<FEquipmentComponent_ReloadInput>() };
					if (!Input) { continue; }
					for (const auto& Binding : Input->Bindings)
					{
						if (Binding.InteractionTag != Stage.InteractionTag || (Binding.ResourceIdTag.IsValid() && Binding.ResourceIdTag != Settings.ResourceIdTag)) { continue; }
						Logical += Binding.bLogical && Binding.EquipmentActionTag.IsValid();
						Physical += Binding.bPhysical;
						AI += Binding.bAuthorityAI;
					}
				}
				if (Logical > 1 || Physical > 1 || AI > 1)
				{
					Context.AddError(INVTEXT("Ambiguous reload interaction for this resource pool."));
				}
				else if (!Logical && !Physical && !AI && Stage.CompletionMode != EGate::TimedOrInteraction)
				{
					Context.AddWarning(INVTEXT("Required reload action has no local binding. A root-hosted grant must supply one at activation."));
				}
			}
		}
	}
}
#endif

#if WITH_GAMEPLAY_DEBUGGER
FString UEquipmentGlobalSystem_Resource::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const auto& Settings{ Config.Get<FEquipmentComponent_Resource>() };
	const TCHAR* StorageLabel = (Settings.StorageMode == EEquipmentResourceStorageMode::PerItem) ? TEXT("PerItem") : TEXT("Direct");

	if (Settings.StorageMode == EEquipmentResourceStorageMode::DirectFromProvider)
	{
		float ProviderAmount = 0.0f;
		bool bHasProvider = false;
		bool bProviderInfinite = Settings.bInfiniteReserve;
		if (const UEquipmentManagerComponent* Manager = Context.Manager)
		{
			if (UObject* Provider = Manager->ResolveResourceProvider())
			{
				bHasProvider = true;
				if (Settings.ReserveResourceTag.IsValid())
				{
					bProviderInfinite = bProviderInfinite || IEquipmentResourceProviderInterface::Execute_HasInfiniteResource(Provider, Settings.ReserveResourceTag);
					ProviderAmount = IEquipmentResourceProviderInterface::Execute_GetResourceAmount(Provider, Settings.ReserveResourceTag);
				}
			}
		}

		return FString::Printf(
			TEXT("{grey}Mode: {white}%s  {grey}ReserveTag: {white}%s  {grey}Reserve: {white}%s"),
			StorageLabel,
			Settings.ReserveResourceTag.IsValid() ? *Settings.ReserveResourceTag.ToString() : TEXT("none"),
			bProviderInfinite
				? TEXT("INF")
				: (bHasProvider ? *FString::Printf(TEXT("%.1f"), ProviderAmount) : TEXT("{red}no provider")));
	}

	const FComponentState_Resource* RepState = Context.GetReplicatedState<FComponentState_Resource>();
	const FComponentLocalState_Resource* LocalState = Context.GetLocalState<FComponentLocalState_Resource>();
	if (!RepState)
	{
		return FString::Printf(TEXT("{grey}Mode: {white}%s  {red}No replicated state"), StorageLabel);
	}

	const double Now = Context.Manager
		? Context.Manager->GetServerWorldTimeSeconds()
		: RepState->AnchorServerTime;

	float EffectiveAmount = 0.0f;
	bool bOverheated = false;
	UEquipmentGlobalSystem_Resource::EvaluateEffectiveResource(
		Settings,
		*RepState,
		Context.bIsServerView ? nullptr : LocalState,
		Now,
		EffectiveAmount,
		bOverheated);

	const int32 PendingCount{ (!Context.bIsServerView && LocalState) ? LocalState->PendingPredictions.Num() : 0 };
	const auto& R{ RepState->Reload };
	return FString::Printf(TEXT("%s  %.1f/%.1f  Overheat %d  Rev %d Seq %d Pending %d  %s %s #%d  Saved %.0f%%  Lock %d %s  Cycle %lld Seq %lld"),
		StorageLabel, EffectiveAmount, UE::CommonEquipment::Chamber::Capacity(Settings), bOverheated, RepState->Revision, RepState->ConsumeSequence, PendingCount,
		*Settings.ResourceIdTag.ToString(), *(R.bIsReloading ? R.ActiveStageTag : R.ResumeStageTag).ToString(),
		R.StageIteration, R.SavedStageProgress * 100, R.bTriggerBlockedByReload, *R.MandatoryStageTag.ToString(), R.Run.ReloadCycleId, R.ReloadSequence);
}
#endif
