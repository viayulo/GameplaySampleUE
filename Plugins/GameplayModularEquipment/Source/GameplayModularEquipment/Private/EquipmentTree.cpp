#include "EquipmentAttachmentTypes.h"

#include "EquipmentInstanceAccess.h"
#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Set.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "Manager/EquipmentInputRouter.h"
#include "Manager/EquipmentPredictionState.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStatTypes.h"
#include "GameFramework/Actor.h"
#include "Net/Core/PushModel/PushModel.h"
#include "UObject/Class.h"

#include "Net/EquipmentSequence.h"

void FEquipmentTopologyList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&)
{
	if (Owner) { Owner->EvaluateReadinessGate(); }
}

UEquipmentInstance* UEquipmentInstance::FindCommittedNodeBySerialId(int32 Serial) const
{
	const auto* Root{ CommittedRoot.Get() };
	return Root ? Root->CommittedNodes.FindRef(Serial).Get() : nullptr;
}

UEquipmentInstance* UEquipmentInstance::GetRootInstance() const
{
	auto* Node{ const_cast<UEquipmentInstance*>(this) };
	for (int32 Depth{}; Node->ParentInstance && Depth < UE::Equipment::MaxAttachmentDepth; ++Depth)
	{
		Node = Node->GetParentInstance();
	}
	return Node;
}

UEquipmentInstance* UEquipmentInstance::GetExecutionHostInstance() const
{
	auto* Node{ const_cast<UEquipmentInstance*>(this) };
	for (int32 Depth{}; Node->ParentInstance && Depth < UE::Equipment::MaxAttachmentDepth; ++Depth)
	{
		if (!Node->Definition || Node->Definition->PartRole != EEquipmentPartRole::HostModifier)
		{
			break;
		}
		Node = Node->GetParentInstance();
	}
	return Node;
}

UEquipmentInstance* UEquipmentInstance::FindAttachedPart(FGameplayTag Slot) const
{
	const int32* Index{ Attachments.SlotTagToItemIndex.Find(Slot) };
	return Index && Attachments.Items.IsValidIndex(*Index) ? Attachments.Items[*Index].Instance.Get() : nullptr;
}

void UEquipmentInstance::ForEachTreeNodeCanonical(TFunctionRef<void(UEquipmentInstance&, int32)> Visit,
	bool bPartitionOnly, int32 Depth) const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (Depth == 0) { ++TreeWalksForTest; }
#endif
	Visit(*const_cast<UEquipmentInstance*>(this), Depth);
	if (!Definition || Depth >= UE::Equipment::MaxAttachmentDepth)
	{
		return;
	}
	for (const auto& Slot : Definition->AttachmentSlots)
	{
		auto* Child{ FindAttachedPart(Slot.SlotTag) };
		if (Child && (!bPartitionOnly || (Child->Definition && Child->Definition->PartRole == EEquipmentPartRole::HostModifier)))
		{
			Child->ForEachTreeNodeCanonical(Visit, bPartitionOnly, Depth + 1);
		}
	}
}

void UEquipmentInstance::RebuildTreeData()
{
	ForEachTreeNodeCanonical([](UEquipmentInstance& Node, int32)
	{
		Node.Stats.Values.Reset();
		if (Node.GetExecutionHostInstance() == &Node)
		{
			Node.CompilePartitionCache();
			Node.CompileLocalSchedules();
		}
		else
		{
			Node.PartitionCache.Reset();
		}
	});
	ForEachTreeNodeCanonical([this](UEquipmentInstance& Node, int32)
	{
		if (!Node.Definition)
		{
			return;
		}
		for (const auto& Comp : Node.Definition->Components)
		{
			if (const auto* Data{ Comp.GetPtr<FEquipmentComponent_StatModifiers>() })
			{
				for (const auto& Mod : Data->Modifiers)
				{
					auto* Target{ Mod.Scope == EEquipmentStatTargetScope::RootEquipment ? this : Node.GetExecutionHostInstance() };
					Target->Stats.Add(Mod);
				}
			}
		}
	});
}

float UEquipmentInstance::EvaluateStat(FGameplayTag Tag, float Base) const
{
	return GetExecutionHostInstance()->Stats.Evaluate(Tag, Base);
}

void UEquipmentInstance::SetChild(FGameplayTag Slot, UEquipmentInstance* Child)
{
	if (const int32* Found{ Attachments.SlotTagToItemIndex.Find(Slot) })
	{
		const int32 Index{ *Found };
		if (auto* Old{ Attachments.Items[Index].Instance.Get() })
		{
			Old->ParentInstance = nullptr;
			Old->AttachedSlotTag = {};
		}
		Attachments.Items.RemoveAtSwap(Index);
	}
	if (Child)
	{
		Child->ParentInstance = this;
		Child->AttachedSlotTag = Slot;
		auto& Entry{ Attachments.Items.AddDefaulted_GetRef() };
		Entry.AttachSlotTag = Slot;
		Entry.Instance = Child;
	}
	Attachments.Reindex();
}

void UEquipmentInstance::FinishTopology()
{
	PublishTopology();
	CommitReadyTopology();
}

void UEquipmentInstance::OnRep_TopologyManifest()
{
	EvaluateReadinessGate();
}

UEquipmentInstance* UEquipmentInstance::ResolveModulePath(const TArray<FGameplayTag>& Path) const
{
	if (Path.Num() > UE::Equipment::MaxAttachmentDepth)
	{
		return nullptr;
	}
	auto* Node{ GetRootInstance() };
	for (FGameplayTag Step : Path)
	{
		Node = Node->FindAttachedPart(Step);
		if (!Node)
		{
			return nullptr;
		}
	}
	return Path.IsEmpty() || (Node->Definition && Node->Definition->PartRole == EEquipmentPartRole::IndependentSubEquipment)
		? Node : nullptr;
}

UEquipmentInstance* UEquipmentInstance::GetEffectiveActiveModuleInstance() const
{
	auto* Root{ GetRootInstance() };
	if (const auto* Manager{ Root->GetOwningManager() })
	{
		const auto* Predicted{ FEquipmentManagerAccess::PredictedModule(*Manager, *Root) };
		if (Predicted && Predicted->Expected.IsValid() && Root->ResolveModulePath(Predicted->Path) == Predicted->Expected.Get())
		{
			return Predicted->Expected.Get();
		}
	}
	auto* Active{ Root->FindCommittedNodeBySerialId(Root->CommittedActiveModuleSerialId) };
	return Active ? Active : Root;
}

TArray<FGameplayTag> FEquipmentInstanceAccess::ModulePath(const UEquipmentInstance& Root)
{
	TArray<FGameplayTag> Path;
	for (const auto* Node{ Root.FindCommittedNodeBySerialId(Root.CommittedActiveModuleSerialId) };
		Node && Node != &Root; Node = Node->GetParentInstance())
	{
		Path.Insert(Node->GetAttachedSlotTag(), 0);
	}
	return Path;
}

void FEquipmentInstanceAccess::ResetModuleRequest(UEquipmentInstance& Root)
{
	Root.TopologyManifest.ActiveModuleRequestId = Root.CommittedActiveModuleRequestId = 0;
	MARK_PROPERTY_DIRTY_FROM_NAME(UEquipmentInstance, TopologyManifest, (&Root));
}

void UEquipmentInstance::CommitModuleSelection()
{
	CommittedActiveModuleSerialId = TopologyManifest.ActiveModuleSerialId;
	CommittedActiveModuleRequestId = TopologyManifest.ActiveModuleRequestId;
	if (auto* Manager{ GetOwningManager() }; Manager && Manager->IsInstanceAttachedToLiveSlot(this))
	{
		const auto* Prediction{ FEquipmentManagerAccess::PredictedModule(*Manager, *this) };
		if (Prediction && (!Prediction->Expected.IsValid() || ResolveModulePath(Prediction->Path) != Prediction->Expected.Get()
			|| (CommittedActiveModuleRequestId && UE::Equipment::IsRequestIdNewerOrEqual(CommittedActiveModuleRequestId, Prediction->RequestId))))
		{
			FEquipmentManagerAccess::ForgetPredictedModule(*Manager, *this);
		}
		FEquipmentManagerAccess::ModuleChanged(*Manager, *this);
	}
}

void UEquipmentInstance::SetActiveModulePath(const TArray<FGameplayTag>& Path, uint16 RequestId)
{
	const auto* Active{ ResolveModulePath(Path) };
	if (!Active) { return; }
	TopologyManifest.ActiveModuleSerialId = Active == this ? 0 : Active->InstanceSerialId;
	if (RequestId) { TopologyManifest.ActiveModuleRequestId = RequestId; }
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, TopologyManifest, this);
	CommitModuleSelection();
}

const FEquipmentSlotEntry* UEquipmentManagerComponent::FindRootSlotEntryForInstance(const UEquipmentInstance* Instance) const
{
	if (!Instance || Instance->GetOuter() != this)
	{
		return nullptr;
	}
	for (int32 Depth{}; Instance->GetParentInstance(); ++Depth)
	{
		auto* Parent{ Instance->GetParentInstance() };
		if (Depth >= UE::Equipment::MaxAttachmentDepth || Parent->FindAttachedPart(Instance->GetAttachedSlotTag()) != Instance)
		{
			return nullptr;
		}
		Instance = Parent;
	}
	return SlotList.FindEntryByInstance(Instance);
}

int32 UEquipmentManagerComponent::AllocateInstanceSerialId()
{
	const int32 Result{ NextInstanceSerialId };
	NextInstanceSerialId = Result == MAX_int32 ? 1 : Result + 1;
	return Result;
}

void UEquipmentManagerComponent::RegisterInstanceTreeSubObjects(UEquipmentInstance& Root)
{
	AddReplicatedSubObject(&Root);
}

void UEquipmentManagerComponent::UnregisterInstanceTreeSubObjects(UEquipmentInstance& Root)
{
	RemoveReplicatedSubObject(&Root);
}

void UEquipmentManagerComponent::NotifyModuleChanged(UEquipmentInstance& Root)
{
	if (!IsInstanceAttachedToLiveSlot(&Root))
	{
		return;
	}
	auto* Current{ Root.GetEffectiveActiveModuleInstance() };
	auto* Previous{ FEquipmentInstanceAccess::RememberModule(Root, Current) };
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(this) }) { Reload->RevalidateReloads(); }
	if (Previous == Current || (!Previous && Current == &Root))
	{
		return;
	}
	FEquipmentInputRouter{ *this }.CancelLatchedRoutesForInstance(&Root);
	auto* Outgoing{ Previous ? Previous : &Root };
	Outgoing->ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
	{
		const auto* Def{ Node.GetDefinition() };
		for (int32 Index{}; Def && Index < Def->GetNumComponents(); ++Index)
		{
			if (const auto* GlobalSystem{ Node.GetResolvedGlobalSystem(Index) })
			{
				FEquipmentGlobalContext Context{ Node, this };
				Context.SlotTag = Root.GetSlotTag();
				Context.ComponentIndex = Index;
				Context.BindState();
				GlobalSystem->OnModuleDeactivated(Context, Def->GetComponentAt(Index));
			}
		}
	}, true);
	Root.OnActiveModuleChanged.Broadcast();
}

bool UEquipmentManagerComponent::RequestSetActiveModule(UEquipmentInstance* Root, const TArray<FGameplayTag>& Path)
{
	if (!Root || Root->GetParentInstance() || !IsInstanceAttachedToLiveSlot(Root) || !Root->IsClientReady())
	{
		return false;
	}
	auto* Module{ Root->ResolveModulePath(Path) };
	if (!Module)
	{
		return false;
	}
	if (!bSimulatePredictingClientForTest && GetOwner() && GetOwner()->HasAuthority())
	{
		FEquipmentInstanceAccess::SelectModule(*Root, Path);
		return true;
	}
	if ((!bSimulatePredictingClientForTest && !IsPredictingOwnerClient()) ||
		PredictedOverlay.Num() + PredictedTriggerModes.Num() + PredictedActiveModules.Num() >= MaxPendingEquipRequests)
	{
		return false;
	}
	const uint16 Id{ FEquipmentPredictionState{ *this }.AllocateRequestId() };
	PredictedActiveModules.Add(Root, FModulePrediction{ Id, Path, Module });
	if (IsPredictingOwnerClient())
	{
		Server_RequestSetActiveModule(Id, Root, Path, Module->GetInstanceSerialId());
	}
	NotifyModuleChanged(*Root);
	return true;
}

void UEquipmentManagerComponent::Server_RequestSetActiveModule_Implementation(uint16 Id, UEquipmentInstance* Root,
	const TArray<FGameplayTag>& Path, int32 ExpectedSerial)
{
	if (!AcceptClientRequest(Id))
	{
		return;
	}
	if (!CheckServerRateLimit(GetServerWorldTimeSeconds()))
	{
		Client_RejectEquipRequest(Id, EquipmentTags::RejectReason_RateLimited);
		return;
	}
	const auto* Expected{ Root ? Root->FindCommittedNodeBySerialId(ExpectedSerial) : nullptr };
	if (!Root || !Expected || Root->GetParentInstance() || !IsInstanceAttachedToLiveSlot(Root)
		|| !Root->IsClientReady() || Root->ResolveModulePath(Path) != Expected)
	{
		Client_RejectEquipRequest(Id, EquipmentTags::RejectReason_InvalidInstance);
		return;
	}
	FEquipmentInstanceAccess::SelectModule(*Root, Path, Id);
}
