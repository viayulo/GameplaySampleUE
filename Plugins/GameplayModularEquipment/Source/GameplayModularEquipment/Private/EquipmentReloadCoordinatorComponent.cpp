#include "EquipmentReloadCoordinatorComponent.h"
#include "Net/EquipmentRecentHistory.h"

#include "Engine/World.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "Math/UnrealMathUtility.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentReloadCoordinatorComponent)

UEquipmentReloadCoordinatorComponent::UEquipmentReloadCoordinatorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	ReloadHistory.Owner = this;
}

void UEquipmentReloadCoordinatorComponent::BeginPlay()
{
	Super::BeginPlay();
	bShuttingDown = false;
	if (auto* Owner{ GetOwner() }) { Connect(Owner->FindComponentByClass<UEquipmentManagerComponent>()); }
}

void UEquipmentReloadCoordinatorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bShuttingDown = true;
	ClearReloadDrivers();
	if (!ReloadHistory.Items.IsEmpty() && GetOwner() && GetOwner()->HasAuthority())
	{
		ReloadHistory.Items.Reset();
		ReloadHistory.MarkArrayDirty();
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ReloadHistory, this);
	}
	ReloadAdapter.Reset();
	if (auto* World{ GetWorld() }) { World->GetTimerManager().ClearTimer(HistoryTimer); }
	PendingJoins.Reset();
	BoundManager.Reset();
	Super::EndPlay(EndPlayReason);
}

void UEquipmentReloadCoordinatorComponent::Connect(UEquipmentManagerComponent* Manager)
{
	if (IsValid(Manager) && GetOwner() && Manager->GetOwner() == GetOwner() && !BoundManager.IsValid() && !bShuttingDown)
	{
		BoundManager = Manager;
	}
}

UEquipmentReloadCoordinatorComponent* UEquipmentReloadCoordinatorComponent::Find(const UEquipmentManagerComponent* Manager)
{
	auto* Owner{ IsValid(Manager) ? Manager->GetOwner() : nullptr };
	auto* Reload{ Owner ? Owner->FindComponentByClass<UEquipmentReloadCoordinatorComponent>() : nullptr };
	if (!IsValid(Reload) || Reload->bShuttingDown) { return nullptr; }
	// A replicated slot can be ready before either sibling has dispatched BeginPlay.
	if (!Reload->BoundManager.IsValid()) { Reload->Connect(Owner->FindComponentByClass<UEquipmentManagerComponent>()); }
	return Reload->BoundManager.Get() == Manager ? Reload : nullptr;
}

void UEquipmentReloadCoordinatorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ReloadHistory, Params);
	Params.Condition = COND_OwnerOnly;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ReloadControl, Params);
}

bool UEquipmentReloadCoordinatorComponent::IsInstanceAttachedToLiveSlot(const UEquipmentInstance* Item) const
{
	return !bShuttingDown && BoundManager.IsValid() && BoundManager->IsInstanceAttachedToLiveSlot(Item);
}

UObject* UEquipmentReloadCoordinatorComponent::ResolveResourceProvider() const
{
	return BoundManager.IsValid() ? BoundManager->ResolveResourceProvider() : nullptr;
}

double UEquipmentReloadCoordinatorComponent::GetServerWorldTimeSeconds() const
{
	return BoundManager.IsValid() ? BoundManager->GetServerWorldTimeSeconds() : 0.0;
}

void UEquipmentReloadCoordinatorComponent::ResetControllerState()
{
	++ControllerGeneration;
	ClearReloadDrivers();
	ReloadReceipts.Reset();
	LastReloadAttempt = NextReloadAttempt = 0;
	ReloadRateCount = 0;
	ReloadRateStart = 0.0;
}

FEquipmentReloadRequest UEquipmentReloadCoordinatorComponent::AllocateReloadRequest(int32 SourceSerial)
{
	NextAuthorityReloadId = NextAuthorityReloadId == MIN_int32 ? -1 : NextAuthorityReloadId - 1;
	return { NextAuthorityReloadId, SourceSerial };
}

void UEquipmentReloadCoordinatorComponent::AppendReloadTransition(int32 HostSerial, int32 ComponentIndex,
	const FEquipmentReloadTransitionRecord& Record)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || HostSerial <= 0) { return; }
	auto* Row{ ReloadHistory.Items.FindByPredicate([&](const auto& Item)
	{
		return Item.HostSerial == HostSerial && Item.ComponentIndex == ComponentIndex;
	}) };
	if (!Row)
	{
		Row = &ReloadHistory.Items.AddDefaulted_GetRef();
		Row->HostSerial = HostSerial;
		Row->ComponentIndex = ComponentIndex;
	}
	UE::Equipment::AppendRecent<FEquipmentReloadHistory::Limit>(Row->RecentTransitions, Record);
	ReloadHistory.MarkItemDirty(*Row);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ReloadHistory, this);
}

const FEquipmentReloadHistoryItem* UEquipmentReloadCoordinatorComponent::FindReloadHistory(int32 HostSerial, int32 ComponentIndex) const
{
	return ReloadHistory.Items.FindByPredicate([&](const auto& Item)
	{
		return Item.HostSerial == HostSerial && Item.ComponentIndex == ComponentIndex;
	});
}

void FEquipmentReloadHistoryItem::PostReplicatedAdd(const FEquipmentReloadHistory& History)
{
	PostReplicatedChange(History);
}

void FEquipmentReloadHistoryItem::PostReplicatedChange(const FEquipmentReloadHistory& History)
{
	if (History.Owner) { History.Owner->NotifyReloadHistory(HostSerial, ComponentIndex); }
}

void UEquipmentReloadCoordinatorComponent::NotifyReloadHistory(int32 HostSerial, int32 ComponentIndex)
{
	if (!BoundManager.IsValid() && GetOwner()) { Connect(GetOwner()->FindComponentByClass<UEquipmentManagerComponent>()); }
	if (!BoundManager.IsValid() || HostSerial <= 0) { return; }
	// Rows can arrive before the live item. OnSlotted and resource replication also read the buffered row.
	UEquipmentInstance* Host{};
	for (const auto& Slot : BoundManager->GetSlotList().Items)
	{
		if (!Slot.Instance) { continue; }
		Slot.Instance->ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
		{
			if (Node.GetInstanceSerialId() == HostSerial) { Host = &Node; }
		});
		if (Host) { break; }
	}
	if (Host) { Host->NotifyReloadHistory(ComponentIndex); }
}

void UEquipmentReloadCoordinatorComponent::RetireHost(UEquipmentInstance& Host)
{
	const int32 Serial{ Host.GetInstanceSerialId() };
	PendingReloadActions.RemoveAll([&](const auto& Request)
	{
		return Request.Entry.HostSerial == Serial || Request.Entry.Run.Request.SourceSerial == Serial;
	});
	CancelHistoryWait(Host, INDEX_NONE);
	// The authority already published its terminal event locally. Peers clean up on unslot,
	// even if a final transition and row removal coalesce into one replication poll.
	if (Host.HasAuthority() && ReloadHistory.Items.RemoveAll([Serial](const auto& Row) { return Row.HostSerial == Serial; }))
	{
		ReloadHistory.MarkArrayDirty();
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ReloadHistory, this);
	}
}

double UEquipmentReloadCoordinatorComponent::JoinClock() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (BoundManager.IsValid() && BoundManager->IsSimulatingPredictingClientForTest()) { return GetServerWorldTimeSeconds(); }
#endif
	const auto* World{ GetWorld() };
	return World ? World->GetTimeSeconds() : GetServerWorldTimeSeconds();
}

bool UEquipmentReloadCoordinatorComponent::AwaitHistory(UEquipmentInstance& Host, int32 ComponentIndex)
{
	constexpr int32 MaxPending{ 32 };
	constexpr double Timeout{ 0.35 };
	if (Host.HasAuthority() || !IsInstanceAttachedToLiveSlot(&Host)) { return false; }
	const int32 Serial{ Host.GetInstanceSerialId() };
	for (const auto& Wait : PendingJoins)
	{
		if (Wait.Serial == Serial && Wait.ComponentIndex == ComponentIndex)
		{
			// Repeated snapshots do not extend the first gap's deadline.
			return Wait.Host.Get() == &Host && JoinClock() < Wait.Deadline;
		}
	}
	if (PendingJoins.Num() >= MaxPending) { return false; }
	PendingJoins.Add({ &Host, Serial, ComponentIndex, JoinClock() + Timeout });
	SchedulePendingJoins();
	return true;
}

void UEquipmentReloadCoordinatorComponent::CancelHistoryWait(const UEquipmentInstance& Host, int32 ComponentIndex)
{
	if (PendingJoins.IsEmpty()) { return; }
	PendingJoins.RemoveAll([&](const auto& Wait)
	{
		return Wait.Host.Get() == &Host && (ComponentIndex == INDEX_NONE || Wait.ComponentIndex == ComponentIndex);
	});
	if (PendingJoins.IsEmpty() && GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(HistoryTimer); }
}

void UEquipmentReloadCoordinatorComponent::SchedulePendingJoins()
{
	auto* World{ GetWorld() };
	if (!World || PendingJoins.IsEmpty() || HistoryTimer.IsValid()) { return; }
	double Next{ PendingJoins[0].Deadline };
	for (const auto& Wait : PendingJoins) { Next = FMath::Min(Next, Wait.Deadline); }
	const float Delay{ FMath::Max(0.001f, static_cast<float>(Next - JoinClock())) };
	World->GetTimerManager().SetTimer(HistoryTimer, this, &ThisClass::PumpPendingJoins, Delay, false);
}

void UEquipmentReloadCoordinatorComponent::PumpPendingJoins()
{
	HistoryTimer.Invalidate();
	const double Now{ JoinClock() };
	TArray<FPendingJoin, TInlineAllocator<4>> Due;
	PendingJoins.RemoveAll([&](const auto& Wait)
	{
		if (Wait.Deadline > Now) { return false; }
		Due.Add(Wait);
		return true;
	});
	SchedulePendingJoins();
	for (const auto& Wait : Due)
	{
		auto* Host{ Wait.Host.Get() };
		if (Host && Host->GetInstanceSerialId() == Wait.Serial && IsInstanceAttachedToLiveSlot(Host))
		{
			Host->NotifyReloadHistory(Wait.ComponentIndex, true);
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
void UEquipmentReloadCoordinatorComponent::PumpPendingJoinsForTest()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(HistoryTimer); }
	PumpPendingJoins();
}
#endif
