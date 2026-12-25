#include "EquipmentAttachmentTypes.h"

#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "Hash/xxhash.h"
#include "Manager/EquipmentDefinitionLoad.h"
#include "Manager/EquipmentManagerAccess.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Equipment::Topology
{
	static FString Lower(FString S)
	{
		for (auto& C : S)
		{
			if (C >= 'A' && C <= 'Z') { C += 'a' - 'A'; }
		}
		return S;
	}

	static bool AtOrBefore(uint32 Revision, uint32 Limit)
	{
		return Revision && static_cast<int32>(Limit - Revision) >= 0;
	}
}

uint32 FEquipmentTopologyList::Digest(int32 RootSerial, const FPrimaryAssetId& RootId) const
{
	using UE::Equipment::Topology::Lower;
	TArray<uint8> Bytes;
	auto Word{ [&](uint32 Value)
	{
		for (int32 Shift{}; Shift < 32; Shift += 8) { Bytes.Add(static_cast<uint8>(Value >> Shift)); }
	} };
	auto String{ [&](const FString& S)
	{
		const FTCHARToUTF8 Utf8{ *S };
		Word(Utf8.Length());
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	} };
	auto Asset{ [&](const FPrimaryAssetId& Id)
	{
		String(Lower(Id.PrimaryAssetType.ToString()));
		String(Lower(Id.PrimaryAssetName.ToString()));
	} };
	Word(RootSerial);
	Asset(RootId);

	struct FRow { const FEquipmentTopologyItem* Item; FString Slot; };
	TArray<FRow> Sorted;
	for (const auto& Item : Items) { Sorted.Add({ &Item, Lower(Item.AttachSlotTag.ToString()) }); }
	Sorted.Sort([](const FRow& A, const FRow& B)
	{
		if (A.Item->ParentSerialId != B.Item->ParentSerialId) { return A.Item->ParentSerialId < B.Item->ParentSerialId; }
		const int32 Order{ A.Slot.Compare(B.Slot, ESearchCase::CaseSensitive) };
		return Order ? Order < 0 : A.Item->NodeSerialId < B.Item->NodeSerialId;
	});
	for (const auto& Row : Sorted)
	{
		Word(Row.Item->NodeSerialId);
		Word(Row.Item->ParentSerialId);
		String(Row.Slot);
		Asset(Row.Item->DefinitionId);
	}
	const uint64 Hash{ FXxHash64::HashBuffer(Bytes.GetData(), Bytes.Num()).Hash };
	return static_cast<uint32>(Hash ^ (Hash >> 32));
}

bool FEquipmentTopologyList::Matches(const FEquipmentTopologyManifest& M, int32 RootSerial, const FPrimaryAssetId& RootId) const
{
	if (!M.bTopologyInitialized || !M.TopologyRevision || RootSerial <= 0 || Items.Num() + 1 != M.ExpectedNodeSerials.Num()) { return false; }
	TSet<int32> Expected;
	for (int32 Serial : M.ExpectedNodeSerials) { Expected.Add(Serial); }
	if (Expected.Num() != M.ExpectedNodeSerials.Num() || !Expected.Remove(RootSerial)
		|| (M.ActiveModuleSerialId && M.ActiveModuleSerialId != RootSerial && !Expected.Contains(M.ActiveModuleSerialId))) { return false; }
	TMap<int32, int32> Parents;
	TSet<TPair<int32, FGameplayTag>> Slots;
	for (const auto& Row : Items)
	{
		if (Row.NodeSerialId <= 0 || !Expected.Remove(Row.NodeSerialId) || !Row.AttachSlotTag.IsValid()
			|| !UE::Equipment::Topology::AtOrBefore(Row.RowRevision, M.TopologyRevision)
			|| Slots.Contains({ Row.ParentSerialId, Row.AttachSlotTag })) { return false; }
		Parents.Add(Row.NodeSerialId, Row.ParentSerialId);
		Slots.Add({ Row.ParentSerialId, Row.AttachSlotTag });
	}
	for (const auto& Row : Items)
	{
		int32 Id{ Row.NodeSerialId };
		for (int32 Depth{}; Id != RootSerial; ++Depth)
		{
			const int32* Parent{ Parents.Find(Id) };
			if (!Parent || Depth >= UE::Equipment::MaxAttachmentDepth) { return false; }
			Id = *Parent;
		}
	}
	return Digest(RootSerial, RootId) == M.TopologyDigest;
}

void UEquipmentInstance::PublishTopology()
{
	auto& M{ TopologyManifest };
	const bool bWrap{ M.TopologyRevision == MAX_uint32 };
	M.TopologyRevision = bWrap ? 1 : M.TopologyRevision + 1;
	M.bTopologyInitialized = true;
	M.ExpectedNodeSerials.Reset();
	TMap<int32, TObjectPtr<UEquipmentInstance>> Next;
	ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
	{
		Next.Add(Node.InstanceSerialId, &Node);
		M.ExpectedNodeSerials.Add(Node.InstanceSerialId);
	});
	HarvestOutgoing(M.ExpectedNodeSerials);
	CommittedNodes = MoveTemp(Next);
	if (!CommittedNodes.Contains(M.ActiveModuleSerialId)) { M.ActiveModuleSerialId = 0; }

	const auto Prune{ [&](auto& List)
	{
		if (List.Items.RemoveAllSwap([&](const auto& Row) { return !CommittedNodes.Contains(Row.NodeSerialId); }))
		{
			List.MarkArrayDirty();
		}
	} };
	Prune(Topology);
	Prune(ReplicatedStates);
	Prune(ChildPartitionShotStates);
	for (int32 Serial : M.ExpectedNodeSerials)
	{
		auto* Node{ CommittedNodes.FindChecked(Serial).Get() };
		const bool bNew{ Node->CommittedRoot.Get() != this };
		Node->CommittedRoot = this;
		Node->bBuildingTree = false;
		Node->bLocalChild = Node != this;
		Node->SlotTag = SlotTag;
		if (Node != this)
		{
			auto* Row{ Topology.Items.FindByPredicate([Serial](const auto& R) { return R.NodeSerialId == Serial; }) };
			if (!Row) { Row = &Topology.Items.AddDefaulted_GetRef(); }
			if (bWrap || !Row->RowRevision || Row->ParentSerialId != Node->ParentInstance->InstanceSerialId
				|| Row->AttachSlotTag != Node->AttachedSlotTag || Row->DefinitionId != Node->DefinitionId)
			{
				Row->NodeSerialId = Serial;
				Row->ParentSerialId = Node->ParentInstance->InstanceSerialId;
				Row->AttachSlotTag = Node->AttachedSlotTag;
				Row->DefinitionId = Node->DefinitionId;
				Row->RowRevision = M.TopologyRevision;
				Topology.MarkItemDirty(*Row);
			}
			if (bNew && Node->Definition->PartRole == EEquipmentPartRole::IndependentSubEquipment)
			{
				auto& Shot{ ChildPartitionShotStates.Items.AddDefaulted_GetRef() };
				Shot.NodeSerialId = Serial;
				Shot.IntroducedTopologyRevision = M.TopologyRevision;
				Shot.State = Node->ShotRuntime.State;
				ChildPartitionShotStates.MarkItemDirty(Shot);
			}
		}
		for (auto& Source : Node->StagingReplicatedStates.Items)
		{
			auto& Row{ ReplicatedStates.Items.AddDefaulted_GetRef() };
			Row.NodeSerialId = Serial;
			Row.IntroducedTopologyRevision = M.TopologyRevision;
			Row.ComponentIndex = Source.ComponentIndex;
			Row.State = MoveTemp(Source.State);
			ReplicatedStates.MarkItemDirty(Row);
		}
		Node->StagingReplicatedStates.Reset();
	}
	if (bWrap)
	{
		const auto Stamp{ [](auto& List)
		{
			for (auto& Item : List.Items) { Item.IntroducedTopologyRevision = 1; List.MarkItemDirty(Item); }
		} };
		Stamp(ReplicatedStates);
		Stamp(ChildPartitionShotStates);
	}
	ReplicatedStates.RebuildLookup();
	M.TopologyDigest = Topology.Digest(InstanceSerialId, DefinitionId);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, TopologyManifest, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Topology, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ReplicatedStates, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ChildPartitionShotStates, this);
}

void UEquipmentInstance::PublishShotState()
{
	if (bInTeardown) { return; }
	auto* Root{ CommittedRoot.Get() };
	if (!Root || Root == this)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ShotRuntime, this);
		return;
	}
	for (auto& Shot : Root->ChildPartitionShotStates.Items)
	{
		if (Shot.NodeSerialId == InstanceSerialId)
		{
			Shot.State = ShotRuntime.State;
			Root->ChildPartitionShotStates.MarkItemDirty(Shot);
			MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ChildPartitionShotStates, Root);
			break;
		}
	}
}

void UEquipmentInstance::RetainState(const FEquipmentReplicatedStateItem& Item)
{
	if (!RetainedStates.GetStateView(Item.NodeSerialId, Item.ComponentIndex).IsValid())
	{
		RetainedStates.Items.Add(Item);
		RetainedStates.MarkLookupDirty();
	}
}

void UEquipmentInstance::ReceiveState(const FEquipmentReplicatedStateItem& Item, bool bRemoval)
{
	if (FinalizedRemovedNodeSerials.Contains(Item.NodeSerialId)) { return; }
	if (bRemoval)
	{
		RetainState(Item);
		return;
	}
	PendingClientStateNotifications.Add({ Item.NodeSerialId, Item.ComponentIndex }, Item.IntroducedTopologyRevision);
}

void UEquipmentInstance::ReceiveShot(const FEquipmentPartitionShotStateItem& Item, bool bRemoval)
{
	if (FinalizedRemovedNodeSerials.Contains(Item.NodeSerialId)) { return; }
	if (bRemoval) { RetainedShotStates.Add(Item.NodeSerialId, Item); }
	else { PendingClientShotUpdates.Add(Item.NodeSerialId, Item.IntroducedTopologyRevision); }
}

void UEquipmentInstance::PurgeSerial(int32 Serial)
{
	if (RetainedStates.Items.RemoveAllSwap([Serial](const auto& Row) { return Row.NodeSerialId == Serial; }))
	{
		RetainedStates.MarkLookupDirty();
	}
	RetainedShotStates.Remove(Serial);
	PendingClientShotUpdates.Remove(Serial);
	for (auto It{ PendingClientStateNotifications.CreateIterator() }; It; ++It)
	{
		if (It.Key().Key == Serial) { It.RemoveCurrent(); }
	}
	if (FinalizedRemovedNodeSerials.Num() >= 256) { FinalizedRemovedNodeSerials.RemoveAt(0); }
	FinalizedRemovedNodeSerials.AddUnique(Serial);
}

void UEquipmentInstance::HarvestOutgoing(const TArray<int32>& Incoming)
{
	for (const auto& Pair : CommittedNodes)
	{
		if (Incoming.Contains(Pair.Key)) { continue; }
		auto* Node{ Pair.Value.Get() };
		Node->bInTeardown = true;
		for (const auto& Item : ReplicatedStates.Items)
		{
			if (Item.NodeSerialId == Pair.Key) { RetainState(Item); }
		}
		for (const auto& Item : ChildPartitionShotStates.Items)
		{
			if (Item.NodeSerialId == Pair.Key) { RetainedShotStates.Add(Pair.Key, Item); }
		}
		if (!Node->bGlobalSystemsPinned) { Node->FinalizeRemoval(); }
	}
}

void UEquipmentInstance::FinalizeRemoval()
{
	auto* Root{ CommittedRoot.Get() };
	if (!Root) { return; }
	if (!HasAuthority() && Definition)
	{
		for (int32 Index{}; Index < Definition->GetNumComponents(); ++Index)
		{
			if (GetReplicatedStateView(Index).IsValid()) { NotifyReplicatedStateRemoved(Index); }
		}
	}
	Root->PurgeSerial(InstanceSerialId);
	ParentInstance = nullptr;
	AttachedSlotTag = {};
	Attachments.Items.Reset();
	Attachments.Reindex();
	CommittedRoot.Reset();
	ReadinessState = EEquipmentReadinessState::WaitingForInstance;
}

void UEquipmentInstance::FlushPendingState()
{
	if (!IsClientReady()) { return; }
	if (!PendingClientShotUpdates.IsEmpty())
	{
		for (const auto& Row : ChildPartitionShotStates.Items)
		{
			auto* Node{ FindCommittedNodeBySerialId(Row.NodeSerialId) };
			if (Node && PendingClientShotUpdates.Remove(Row.NodeSerialId))
			{
				Node->ShotRuntime.State = Row.State;
				Node->OnRep_ShotState();
			}
		}
	}
	if (PendingClientStateNotifications.IsEmpty() || (GetOwningManager() && !bGlobalSystemsPinned)) { return; }
	// Build the delivery order before invoking callbacks that can change the tree.
	TArray<TPair<int32, int32>> Keys;
	ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
	{
		for (int32 Index{}; Index < Node.Definition->GetNumComponents(); ++Index)
		{
			const TPair<int32, int32> Key{ Node.InstanceSerialId, Index };
			if (PendingClientStateNotifications.Remove(Key)) { Keys.Add(Key); }
		}
	});
	for (const auto& Key : Keys)
	{
		if (auto* Node{ FindCommittedNodeBySerialId(Key.Key) }) { Node->NotifyReplicatedStateChanged(Key.Value); }
	}
}

void UEquipmentInstance::FinishReceivingState()
{
	if (!IsClientReady() || !CommittedRevision || CommittedRevision != TopologyManifest.TopologyRevision)
	{
		EvaluateReadinessGate();
	}
	FlushPendingState();
	PurgeSupersededRows();
}

bool UEquipmentInstance::ResolveTopologyDefinitions(TMap<int32, const UEquipmentDefinition*>& Out)
{
	auto* Assets{ UAssetManager::GetIfInitialized() };
	auto* Manager{ GetOwningManager() };
	TArray<FPrimaryAssetId> Missing;
	const auto Resolve{ [&](int32 Serial, const FPrimaryAssetId& Id)
	{
		const auto* Node{ Serial == InstanceSerialId ? this : FindCommittedNodeBySerialId(Serial) };
		const UEquipmentDefinition* Def{ Node && Node->DefinitionId == Id ? Node->Definition.Get() : nullptr };
		if (!Def) { Def = PendingDefinitions.FindRef(Id).Get(); }
		if (!Def && Manager)
		{
			if (const auto* Test{ FEquipmentManagerAccess::FLoadout{ *Manager }.FindTestDefinition(Id) }) { Def = Test->Get(); }
		}
		if (!Def && Assets) { Def = Assets->GetPrimaryAssetObject<UEquipmentDefinition>(Id); }
		if (Def)
		{
			PendingDefinitions.Add(Id, Def);
			Out.Add(Serial, Def);
		}
		else { Missing.AddUnique(Id); }
	} };
	Resolve(InstanceSerialId, DefinitionId);
	for (const auto& Row : Topology.Items) { Resolve(Row.NodeSerialId, Row.DefinitionId); }
	if (Missing.IsEmpty()) { return true; }
	if (bDefinitionLoadFailed || !Assets || Missing.ContainsByPredicate([&](const auto& Id)
		{ return !Assets->GetPrimaryAssetPath(Id).IsValid(); }))
	{
		SetReadinessState(EEquipmentReadinessState::DefinitionLoadFailed);
		return false;
	}
	SetReadinessState(EEquipmentReadinessState::WaitingForDefinition);
	if (!DefinitionLoadHandle)
	{
		const uint32 Generation{ ++LoadGeneration };
		const uint32 Revision{ LoadingRevision };
		const uint32 Digest{ LoadingDigest };
		FEquipmentDefinitionLoad::Track(*this, DefinitionLoadHandle,
			Assets->PreloadPrimaryAssets(Missing, {}, false, FAssetManagerLoadParams{}),
			[this, Generation, Revision, Digest]() { CompleteDefinitionLoad(Generation, Revision, Digest); });
	}
	return false;
}

void UEquipmentInstance::CompleteDefinitionLoad(uint32 Generation, uint32 Revision, uint32 Digest)
{
	if (Generation != LoadGeneration || Revision != TopologyManifest.TopologyRevision || Digest != TopologyManifest.TopologyDigest) { return; }
	// Only one attempt per stamp. A failed request can finish synchronously.
	bDefinitionLoadFailed = true;
	EvaluateReadinessGate();
}

void UEquipmentInstance::EvaluateReadinessGate()
{
	if (bCommittingTopology || bLocalChild) { return; }
	const auto& M{ TopologyManifest };
	if (!DefinitionId.IsValid() && !Definition)
	{
		SetReadinessState(bDefinitionLoadFailed ? EEquipmentReadinessState::DefinitionLoadFailed : EEquipmentReadinessState::WaitingForDefinition);
		return;
	}
	if (M.TopologyRevision != LoadingRevision || M.TopologyDigest != LoadingDigest)
	{
		CancelPendingDefinitionLoad();
		bDefinitionLoadFailed = false;
		LoadingRevision = M.TopologyRevision;
		LoadingDigest = M.TopologyDigest;
	}
	if (!Topology.Matches(M, InstanceSerialId, DefinitionId))
	{
		SetReadinessState(EEquipmentReadinessState::WaitingForStates);
		return;
	}
	if (IsClientReady() && M.TopologyRevision == CommittedRevision && M.TopologyDigest == CommittedDigest)
	{
		if (M.ActiveModuleSerialId != CommittedActiveModuleSerialId || M.ActiveModuleRequestId != CommittedActiveModuleRequestId)
		{
			const auto* Active{ FindCommittedNodeBySerialId(M.ActiveModuleSerialId) };
			if (M.ActiveModuleSerialId && Active != this && (!Active || Active->Definition->PartRole != EEquipmentPartRole::IndependentSubEquipment)) { return; }
			CommitModuleSelection();
		}
		return;
	}

	TMap<int32, const UEquipmentDefinition*> Definitions;
	if (!ResolveTopologyDefinitions(Definitions)) { return; }
	bDefinitionLoadFailed = false;
	for (const auto& Row : Topology.Items)
	{
		const auto* Parent{ Definitions.FindChecked(Row.ParentSerialId) };
		const auto* Child{ Definitions.FindChecked(Row.NodeSerialId) };
		if (!Parent->FindAttachmentSlot(Row.AttachSlotTag) || Child->PartRole == EEquipmentPartRole::RootOrStandalone
			|| (Row.NodeSerialId == M.ActiveModuleSerialId && Child->PartRole != EEquipmentPartRole::IndependentSubEquipment))
		{
			SetReadinessState(EEquipmentReadinessState::WaitingForStates);
			return;
		}
	}
	for (const auto& Pair : Definitions)
	{
		for (int32 Index{}; Index < Pair.Value->GetNumComponents(); ++Index)
		{
			const auto* Comp{ Pair.Value->GetComponentAt(Index).GetPtr() };
			const auto* Type{ Comp ? Comp->GetReplicatedStateType() : nullptr };
			if (Type && ReplicatedStates.GetStateView(Pair.Key, Index).GetScriptStruct() != Type)
			{
				SetReadinessState(EEquipmentReadinessState::WaitingForStates);
				return;
			}
		}
		if (Pair.Key != InstanceSerialId && Pair.Value->PartRole == EEquipmentPartRole::IndependentSubEquipment
			&& !ChildPartitionShotStates.Items.ContainsByPredicate([&](const auto& Item) { return Item.NodeSerialId == Pair.Key; }))
		{
			SetReadinessState(EEquipmentReadinessState::WaitingForStates);
			return;
		}
	}

	HarvestOutgoing(M.ExpectedNodeSerials);
	TMap<int32, TObjectPtr<UEquipmentInstance>> Next;
	for (const auto& Pair : Definitions)
	{
		auto* Node{ Pair.Key == InstanceSerialId ? this : FindCommittedNodeBySerialId(Pair.Key) };
		if (!Node) { Node = NewObject<UEquipmentInstance>(GetOuter()); }
		Node->bLocalChild = Node != this;
		Node->CommittedRoot = this;
		Node->InstanceSerialId = Pair.Key;
		Node->Definition = Pair.Value;
		Node->DefinitionId = Pair.Value->GetPrimaryAssetId();
		Node->SlotTag = SlotTag;
		Node->Attachments.Items.Reset();
		Node->Attachments.Reindex();
		if (!Node->bLocalStatesInitialized)
		{
			Node->LocalStates.InitializeFromDefinition(*Pair.Value);
			Node->bLocalStatesInitialized = true;
			Node->SetGlobalSystemRegistryOverride(GlobalSystemRegistryOverride);
			Node->EnsureGlobalSystemsResolved();
		}
		Next.Add(Pair.Key, Node);
	}
	CommittedNodes = MoveTemp(Next);
	for (const auto& Row : Topology.Items)
	{
		CommittedNodes.FindChecked(Row.ParentSerialId)->SetChild(Row.AttachSlotTag, CommittedNodes.FindChecked(Row.NodeSerialId));
	}
	PendingDefinitions.Reset();
	CommitReadyTopology();
}

void UEquipmentInstance::CommitReadyTopology()
{
	const auto& M{ TopologyManifest };
	{
		TGuardValue<bool> Guard{ bCommittingTopology, true };
		CommittedRevision = M.TopologyRevision;
		CommittedDigest = M.TopologyDigest;
		for (const auto& Pair : CommittedNodes)
		{
			if (Pair.Value != this) { Pair.Value->ReadinessState = EEquipmentReadinessState::Ready; }
		}
		if (!HasAuthority())
		{
			for (const auto& Shot : ChildPartitionShotStates.Items)
			{
				if (auto* Node{ FindCommittedNodeBySerialId(Shot.NodeSerialId) })
				{
					Node->ShotRuntime.State = Shot.State;
					Node->OnRep_ShotState();
					PendingClientShotUpdates.Remove(Shot.NodeSerialId);
				}
			}
		}
		RebuildTreeData();
		CommittedActiveModuleSerialId = M.ActiveModuleSerialId;
		CommittedActiveModuleRequestId = M.ActiveModuleRequestId;
		SetReadinessState(EEquipmentReadinessState::Ready);
	}

	auto* Manager{ GetOwningManager() };
	if (const auto* Entry{ Manager ? Manager->FindRootSlotEntryForInstance(this) : nullptr })
	{
		Manager->ApplyEffectiveSlotState(Entry->SlotTag);
	}
	FlushPendingState();

	PurgeSupersededRows();
	CommitModuleSelection();
	if (Manager && Manager->IsInstanceAttachedToLiveSlot(this))
	{
		Manager->RefreshAttachTargets();
		OnAttachmentTreeChanged.Broadcast();
	}
}

void UEquipmentInstance::PurgeSupersededRows()
{
	if (!CommittedRevision || bCommittingTopology) { return; }
	// An early state packet can belong to the next manifest. Only discard proven past rows.
	TSet<int32> Obsolete;
	const auto Check{ [&](int32 Id, uint32 Introduced)
	{
		if (!CommittedNodes.Contains(Id) && UE::Equipment::Topology::AtOrBefore(Introduced, CommittedRevision)
			&& !LastAppliedTreeNodes.ContainsByPredicate([Id](const auto& Applied) { return Applied.Node->InstanceSerialId == Id; }))
		{
			Obsolete.Add(Id);
		}
	} };
	for (const auto& Pair : PendingClientStateNotifications) { Check(Pair.Key.Key, Pair.Value); }
	for (const auto& Pair : PendingClientShotUpdates) { Check(Pair.Key, Pair.Value); }
	for (const auto& Row : RetainedStates.Items) { Check(Row.NodeSerialId, Row.IntroducedTopologyRevision); }
	for (const auto& Pair : RetainedShotStates) { Check(Pair.Key, Pair.Value.IntroducedTopologyRevision); }
	for (int32 Serial : Obsolete) { PurgeSerial(Serial); }
}
