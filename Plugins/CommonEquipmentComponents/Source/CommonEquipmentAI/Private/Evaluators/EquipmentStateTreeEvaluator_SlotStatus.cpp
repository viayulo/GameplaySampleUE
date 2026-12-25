#include "Evaluators/EquipmentStateTreeEvaluator_SlotStatus.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "EquipmentTypes.h"
#include "Evaluators/EquipmentAIPossessionBridge.h"
#include "GameFramework/Pawn.h"
#include "Math/UnrealMathUtility.h"
#include "StateTreeAsyncExecutionContext.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

bool FEquipmentStateTreeEvaluator_SlotStatus::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

struct FEquipmentAIEventBridge : TSharedFromThis<FEquipmentAIEventBridge>
{
	FStateTreeWeakExecutionContext Context;
	TWeakObjectPtr<APawn> Pawn;
	TStrongObjectPtr<UEquipmentAIPossessionBridge> Receiver;
	UE::Equipment::AI::FControllerSubscription Subscription;
	TWeakObjectPtr<UEquipmentManagerComponent> Manager;
	TWeakObjectPtr<UEquipmentInstance> Root;
	TWeakObjectPtr<UEquipmentInstance> Source;
	TWeakObjectPtr<UEquipmentInstance> Host;
	FEquipmentAITarget Target;
	FGameplayTagContainer Tags;
	FDelegateHandle Added, Removed, Active, Attached, SourceEvent, HostEvent;
	bool bDetached{};

	void Unbind()
	{
		if (Manager.IsValid())
		{
			Manager->OnEquipmentAddedNative.Remove(Added);
			Manager->OnEquipmentRemovedNative.Remove(Removed);
		}
		if (Root.IsValid())
		{
			Root->OnActiveModuleChanged.Remove(Active);
			Root->OnAttachmentTreeChanged.Remove(Attached);
		}
		if (Host.IsValid()) { Host->OnEquipmentEventNative.Remove(HostEvent); }
		if (Source.IsValid() && Source != Host) { Source->OnEquipmentEventNative.Remove(SourceEvent); }
		Manager.Reset();
		Root.Reset();
		Host.Reset();
		Source.Reset();
	}

	void OnPossessionLost()
	{
		bDetached = true;
		Subscription.Reset();
		Unbind();
	}

	void Attach()
	{
		if (!Pawn.IsValid()) { return; }
		bDetached = false;
		Subscription.Bind(*Pawn, AsShared());
		Refresh();
	}

	void Refresh()
	{
		if (!Pawn.IsValid() || bDetached) { return; }
		const auto Resolved{ UE::Equipment::AI::Resolve(*Pawn, Target) };
		if (Manager.Get() == Resolved.Manager && Root.Get() == Resolved.Root
			&& Host.Get() == Resolved.Host && Source.Get() == Resolved.Source) { return; }

		Unbind();
		Manager = Resolved.Manager;
		Root = Resolved.Root;
		Host = Resolved.Host;
		Source = Resolved.Source;
		if (!Manager.IsValid()) { return; }
		Added = Manager->OnEquipmentAddedNative.AddSP(AsShared(), &FEquipmentAIEventBridge::OnAdded);
		Removed = Manager->OnEquipmentRemovedNative.AddSP(AsShared(), &FEquipmentAIEventBridge::OnRemoved);
		if (!Root.IsValid()) { return; }
		Active = Root->OnActiveModuleChanged.AddSP(AsShared(), &FEquipmentAIEventBridge::Refresh);
		Attached = Root->OnAttachmentTreeChanged.AddSP(AsShared(), &FEquipmentAIEventBridge::Refresh);
		if (Host.IsValid()) { HostEvent = Host->OnEquipmentEventNative.AddSP(AsShared(), &FEquipmentAIEventBridge::Forward); }
		if (Source.IsValid() && Source != Host)
		{
			SourceEvent = Source->OnEquipmentEventNative.AddSP(AsShared(), &FEquipmentAIEventBridge::Forward);
		}
	}

	void OnAdded(UEquipmentInstance*, FGameplayTag, AActor*) { Refresh(); }
	void OnRemoved(const FEquipmentSnapshotEntry&, FGameplayTag, AActor*) { Refresh(); }

	void Forward(UEquipmentInstance&, const FEquipmentEvent& Event)
	{
		if (Tags.HasTagExact(Event.EventTag))
		{
			Context.MakeStrongExecutionContext().SendEvent(Event.EventTag, Event.Payload, FName{ TEXT("EquipmentEvent") });
		}
	}

	~FEquipmentAIEventBridge()
	{
		Unbind();
		if (Pawn.IsValid() && Receiver.IsValid())
		{
			Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(Receiver.Get(), &UEquipmentAIPossessionBridge::ControllerChanged);
		}
	}
};

void UEquipmentAIPossessionBridge::ControllerChanged(APawn*, AController*, AController* NewController)
{
	if (auto Bridge{ Listener.Pin() })
	{
		Bridge->OnPossessionLost();
		if (NewController) { Bridge->Attach(); }
	}
}

void FEquipmentStateTreeEvaluator_SlotStatus::TreeStart(FStateTreeExecutionContext& Context) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	Data.Bridge.Reset();
	if (!Data.ForwardedEventTags.IsEmpty())
	{
		const auto Bridge{ MakeShared<FEquipmentAIEventBridge>() };
		Data.Bridge = Bridge;
		Bridge->Context = Context.MakeWeakExecutionContext();
		Bridge->Pawn = &Pawn;
		Bridge->Target = Data;
		Bridge->Tags = Data.ForwardedEventTags;
		if (Context.GetOwner() == &Pawn)
		{
			Bridge->Receiver.Reset(NewObject<UEquipmentAIPossessionBridge>());
			Bridge->Receiver->Listener = Bridge;
			Pawn.ReceiveControllerChangedDelegate.AddDynamic(Bridge->Receiver.Get(), &UEquipmentAIPossessionBridge::ControllerChanged);
		}
		Bridge->Attach();
	}
	Tick(Context, 0.f);
}

void FEquipmentStateTreeEvaluator_SlotStatus::Tick(FStateTreeExecutionContext& Context, float) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	if (const auto& Bridge{ Data.Bridge })
	{
		Bridge->Target = Data;
		Bridge->Tags = Data.ForwardedEventTags;
		if (Bridge->Receiver.IsValid() && Pawn.GetController() != Bridge->Subscription.Controller.Get())
		{
			Bridge->OnPossessionLost();
			if (Pawn.GetController()) { Bridge->Attach(); }
		}
		else { Bridge->Refresh(); }
	}

	const auto Target{ UE::Equipment::AI::Resolve(Pawn, Data) };
	Data.SlotRoot = Target.Root;
	Data.GrantingSource = Target.Source;
	Data.ExecutionHost = Target.Host;
	Data.bHasItem = Target.Root != nullptr;
	FEquipmentSlotStateSnapshot State;
	Data.bIsEquipped = Target.Root && Target.Manager->GetEffectiveSlotState(Data.SlotTag, State)
		&& State.ActivationState == EEquipmentSlotActivation::Equipped;
	Data.ActiveWieldingPoint = State.ActiveWieldingPoint;
	Data.bIsReadyForUse = Target.Host && Target.Root->IsReadyForUse(0.f);
	const int32 Trigger{ Target.Source ? Target.Source->ResolveTriggerIndex(Data.TriggerSelector) : INDEX_NONE };
	Data.bHasTrigger = Trigger != INDEX_NONE;
	Data.ActiveTriggerModeIndex = Data.bHasTrigger ? Target.Manager->GetEffectiveTriggerModeIndex(Target.Source, Trigger) : INDEX_NONE;

	FEquipmentResourceQuery Info;
	Data.bHasResource = UE::Equipment::AI::QueryResource(Target, Data.ResourceIdTag, Info);
	if (!Data.bHasResource) { Info = {}; }
	Data.CurrentResource = Info.CurrentAmount;
	Data.MaxCapacity = Info.MaxCapacity;
	Data.bInfiniteBalance = Info.bInfiniteBalance;
	Data.NormalizedResource = Info.bInfiniteBalance ? 1.f :
		Info.MaxCapacity > 0.f ? FMath::Clamp(Info.CurrentAmount / Info.MaxCapacity, 0.f, 1.f) : 0.f;
	Data.bIsEmpty = Data.bHasResource && !Info.bInfiniteBalance && Info.CurrentAmount <= UE_KINDA_SMALL_NUMBER;
	Data.bCanReload = Info.bCanReload;
	Data.bIsReloading = Info.bIsReloading;
	Data.bReloadBlocksTrigger = Info.bReloadBlocksTrigger;
	Data.bIsOverheated = Info.bIsOverheated;
}

void FEquipmentStateTreeEvaluator_SlotStatus::TreeStop(FStateTreeExecutionContext& Context) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	Data.Bridge.Reset();
	Data.SlotRoot = nullptr;
	Data.GrantingSource = nullptr;
	Data.ExecutionHost = nullptr;
}
