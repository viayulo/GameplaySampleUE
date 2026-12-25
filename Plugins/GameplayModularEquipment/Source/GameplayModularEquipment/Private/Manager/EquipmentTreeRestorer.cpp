#include "Manager/EquipmentTreeRestorer.h"

#include "EquipmentInstanceAccess.h"
#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Engine/AssetManager.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "GameFramework/Actor.h"
#include "Manager/EquipmentLoadoutResolver.h"
#include "Templates/Casts.h"
#include "UObject/UObjectGlobals.h"

bool FEquipmentTreeRestorer::Compatible(const UEquipmentDefinition& Parent, const FEquipmentAttachmentSlotConfig& Slot,
	const UEquipmentDefinition& Child)
{
	return Slot.SlotTag.IsValid() && Child.PartRole != EEquipmentPartRole::RootOrStandalone
		&& !Parent.BlockedAttachSlotTags.HasTag(Slot.SlotTag)
		&& (Slot.AllowedPartQuery.IsEmpty() || Slot.AllowedPartQuery.Matches(Child.PartTags));
}

UEquipmentInstance* FEquipmentTreeRestorer::BuildAndRestoreTree(const UEquipmentDefinition& Definition,
	const FEquipmentSnapshotEntry& Entry, UObject* Source,
	TFunctionRef<void(int32, EEquipmentLoadoutIssue)> Diagnose)
{
	const auto& Records{ Entry.AttachedParts };
	TMap<int32, TMap<FGameplayTag, int32>> Children;
	for (int32 I{}; I < Records.Num(); ++I)
	{
		const auto& R{ Records[I] };
		if (R.ParentIndex < INDEX_NONE || R.ParentIndex >= I || !R.AttachSlotTag.IsValid()
			|| R.bExplicitlyEmpty == R.DefinitionId.IsValid()
			|| (R.bExplicitlyEmpty && !R.States.IsEmpty())
			|| (R.ParentIndex >= 0 && Records[R.ParentIndex].bExplicitlyEmpty))
		{
			return nullptr;
		}
		auto& Group{ Children.FindOrAdd(R.ParentIndex) };
		if (Group.Contains(R.AttachSlotTag))
		{
			return nullptr;
		}
		Group.Add(R.AttachSlotTag, I);
	}

	const auto Build{ [&](auto&& Self, const UEquipmentDefinition& Def, int32 Record, int32 Depth) -> UEquipmentInstance*
	{
		if (Depth > UE::Equipment::MaxAttachmentDepth)
		{
			return nullptr;
		}
		auto* Node{ NewObject<UEquipmentInstance>(&Manager) };
		FEquipmentInstanceAccess::BeginTree(*Node);
		Node->SetGlobalSystemRegistryOverride(FEquipmentManagerAccess::RegistryOverride(Manager));
		Node->InitializeFromDefinition(Def, Entry.SlotTag, Source);
		if (Record != INDEX_NONE || Depth == 0)
		{
			const auto& States{ Depth == 0 ? Entry.States : Records[Record].States };
			Node->ApplyPersistentStates(States, Diagnose);
		}
		const auto* Group{ Depth && Record == INDEX_NONE ? nullptr : Children.Find(Record) };
		int32 Matched{};
		TSet<FGameplayTag> Seen;
		for (const auto& Slot : Def.AttachmentSlots)
		{
			if (!Slot.SlotTag.IsValid() || Seen.Contains(Slot.SlotTag))
			{
				return nullptr;
			}
			Seen.Add(Slot.SlotTag);
			const int32* Saved{ Group ? Group->Find(Slot.SlotTag) : nullptr };
			const UEquipmentDefinition* Part{};
			if (Saved)
			{
				++Matched;
				const auto& R{ Records[*Saved] };
				if (R.bExplicitlyEmpty)
				{
					if (Slot.bRequired)
					{
						return nullptr;
					}
					continue;
				}
				Part = FEquipmentLoadoutResolver{ Manager }.ResolveDefinitionByAssetId(R.DefinitionId, Resident);
				if (!Part && bAllowSyncLoad && UAssetManager::IsInitialized())
				{
					Part = Cast<UEquipmentDefinition>(UAssetManager::Get().GetPrimaryAssetPath(R.DefinitionId).TryLoad());
				}
			}
			else if (!Slot.DefaultPart.IsNull())
			{
				Part = bAllowSyncLoad ? Slot.DefaultPart.LoadSynchronous() : Slot.DefaultPart.Get();
			}
			else if (!Slot.bRequired)
			{
				continue;
			}
			if (!Part || !Compatible(Def, Slot, *Part))
			{
				return nullptr;
			}
			for (const auto& Other : FEquipmentInstanceAccess::Attachments(*Node))
			{
				if (Part->BlockedAttachSlotTags.HasTag(Other.AttachSlotTag)
					|| Other.Instance->GetDefinition()->BlockedAttachSlotTags.HasTag(Slot.SlotTag))
				{
					return nullptr;
				}
			}
			auto* Child{ Self(Self, *Part, Saved ? *Saved : INDEX_NONE, Depth + 1) };
			if (!Child)
			{
				return nullptr;
			}
			FEquipmentInstanceAccess::SetChild(*Node, Slot.SlotTag, Child);
		}
		if (Group && Matched != Group->Num())
		{
			return nullptr;
		}
		return Node;
	} };
	auto* Root{ Build(Build, Definition, INDEX_NONE, 0) };
	if (Root && !bStageOnly)
	{
		FEquipmentInstanceAccess::FinishTopology(*Root);
	}
	if (Root && !bStageOnly && Root->ResolveModulePath(Entry.ActiveModuleSlotPath))
	{
		FEquipmentInstanceAccess::SelectModule(*Root, Entry.ActiveModuleSlotPath);
	}
	return Root;
}

void FEquipmentTreeRestorer::Capture(const UEquipmentInstance& Root, FEquipmentSnapshotEntry& Out, int32 ParentIndex)
{
	if (ParentIndex == INDEX_NONE)
	{
		Out.ActiveModuleSlotPath = FEquipmentInstanceAccess::ModulePath(Root);
		Out.AttachedParts.Reset();
	}
	if (!Root.GetDefinition())
	{
		return;
	}
	for (const auto& Slot : Root.GetDefinition()->AttachmentSlots)
	{
		const auto* Child{ Root.FindAttachedPart(Slot.SlotTag) };
		if (!Child && Slot.DefaultPart.IsNull())
		{
			continue;
		}
		const int32 Index{ Out.AttachedParts.AddDefaulted() };
		auto& R{ Out.AttachedParts[Index] };
		R.ParentIndex = ParentIndex;
		R.AttachSlotTag = Slot.SlotTag;
		R.bExplicitlyEmpty = !Child;
		if (Child)
		{
			R.DefinitionId = Child->GetDefinitionId();
			Child->CapturePersistentStates(R.States);
			Capture(*Child, Out, Index);
		}
	}
}

bool UEquipmentManagerComponent::CanAttachPart(const FEquipmentAttachPartParams& Params) const
{
	const auto* Parent{ Params.ParentInstance.Get() };
	if (!IsInstanceAttachedToLiveSlot(Parent) || !Parent->IsClientReady() || !Params.Definition)
	{
		return false;
	}
	const auto* Slot{ Parent->GetDefinition()->FindAttachmentSlot(Params.AttachSlotTag) };
	if (!Slot || !FEquipmentTreeRestorer::Compatible(*Parent->GetDefinition(), *Slot, *Params.Definition))
	{
		return false;
	}
	for (const auto& Other : Parent->GetDefinition()->AttachmentSlots)
	{
		auto* Sibling{ Parent->FindAttachedPart(Other.SlotTag) };
		if (Sibling && Other.SlotTag != Slot->SlotTag && (Params.Definition->BlockedAttachSlotTags.HasTag(Other.SlotTag)
			|| Sibling->GetDefinition()->BlockedAttachSlotTags.HasTag(Slot->SlotTag)))
		{
			return false;
		}
	}
	int32 Depth{};
	for (auto* Node{ Parent }; Node; Node = Node->GetParentInstance())
	{
		++Depth;
	}
	return Depth <= UE::Equipment::MaxAttachmentDepth;
}

void UEquipmentManagerComponent::ReplaceChild(UEquipmentInstance& Parent, FGameplayTag Slot, UEquipmentInstance* Child)
{
	auto* Old{ Parent.FindAttachedPart(Slot) };
	if (Old && Child)
	{
		for (const auto& Target : Child->GetDefinition()->AttachmentSlots)
		{
			auto* Part{ Old->FindAttachedPart(Target.SlotTag) };
			if (!Part || !FEquipmentTreeRestorer::Compatible(*Child->GetDefinition(), Target, *Part->GetDefinition()))
			{
				continue;
			}
			const bool bConflict{ FEquipmentInstanceAccess::Attachments(*Child).ContainsByPredicate([&](const auto& Other)
			{
				return Other.AttachSlotTag != Target.SlotTag && (Part->GetDefinition()->BlockedAttachSlotTags.HasTag(Other.AttachSlotTag)
					|| Other.Instance->GetDefinition()->BlockedAttachSlotTags.HasTag(Target.SlotTag));
			}) };
			if (!bConflict)
			{
				FEquipmentInstanceAccess::SetChild(*Old, Target.SlotTag, nullptr);
				FEquipmentInstanceAccess::SetChild(*Child, Target.SlotTag, Part);
			}
		}
	}
	FEquipmentInstanceAccess::SetChild(Parent, Slot, Child);
	FEquipmentInstanceAccess::FinishTopology(*Parent.GetRootInstance());
}

UEquipmentInstance* UEquipmentManagerComponent::AttachPartToEquipment(const FEquipmentAttachPartParams& Params)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !CanAttachPart(Params))
	{
		return nullptr;
	}
	auto* Parent{ Params.ParentInstance.Get() };
	FEquipmentSnapshotEntry Entry;
	Entry.SlotTag = Parent->GetRootInstance()->GetSlotTag();
	auto* Child{ FEquipmentTreeRestorer{ *this, true, nullptr, true }.BuildAndRestoreTree(*Params.Definition, Entry, nullptr) };
	if (!Child || !CanAttachPart(Params))
	{
		return nullptr;
	}
	int32 Depth{};
	for (auto* Node{ Parent }; Node; Node = Node->GetParentInstance())
	{
		++Depth;
	}
	bool bTooDeep{};
	Child->ForEachTreeNodeCanonical([&](UEquipmentInstance&, int32 D) { bTooDeep |= Depth + D > UE::Equipment::MaxAttachmentDepth; });
	if (bTooDeep)
	{
		return nullptr;
	}
	ReplaceChild(*Parent, Params.AttachSlotTag, Child);
	return Child;
}

bool UEquipmentManagerComponent::DetachPartFromEquipment(UEquipmentInstance* Parent, FGameplayTag Slot)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsInstanceAttachedToLiveSlot(Parent) || !Parent->FindAttachedPart(Slot))
	{
		return false;
	}
	const auto* Config{ Parent->GetDefinition()->FindAttachmentSlot(Slot) };
	if (!Config)
	{
		return false;
	}
	if (Config->bRequired)
	{
		FEquipmentAttachPartParams Params;
		Params.ParentInstance = Parent;
		Params.AttachSlotTag = Slot;
		Params.Definition = Config->DefaultPart.LoadSynchronous();
		return AttachPartToEquipment(Params) != nullptr;
	}
	ReplaceChild(*Parent, Slot, nullptr);
	return true;
}
