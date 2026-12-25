#include "EquipmentManagerComponent.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Set.h"
#include "EquipmentInstance.h"
#include "EquipmentLog.h"
#include "GameFramework/Actor.h"
#include "Logging/StructuredLog.h"
#include "Templates/UnrealTemplate.h"

struct FEquipmentAttachRegistry
{
	enum class EKind : uint8 { PawnDefault, Manual, Equipment };
	struct FOrder
	{
		int32 Slot{ MAX_int32 };
		int32 Preorder{ MAX_int32 };
		int32 Component{ INDEX_NONE };

		bool operator<(const FOrder& Other) const
		{
			if (Slot != Other.Slot) { return Slot < Other.Slot; }
			if (Preorder != Other.Preorder) { return Preorder < Other.Preorder; }
			return Component < Other.Component;
		}
	};
	struct FProvider
	{
		FEquipmentAttachTargetHandle Handle;
		FGameplayTag Point;
		FEquipmentAttachTarget Target;
		int32 Priority{};
		EKind Kind{};
		FName Id;
		TWeakObjectPtr<UEquipmentInstance> Node;
		int32 Index{};
		FOrder Order;

		bool operator<(const FProvider& Other) const
		{
			if (Priority != Other.Priority) { return Priority > Other.Priority; }
			if (Kind != Other.Kind) { return Kind > Other.Kind; }
			if (Order < Other.Order) { return true; }
			if (Other.Order < Order) { return false; }
			if (Index != Other.Index) { return Index < Other.Index; }
			return Id.LexicalLess(Other.Id);
		}
	};
	struct FConsumer
	{
		TWeakObjectPtr<UEquipmentInstance> Node;
		TWeakObjectPtr<USceneComponent> Scene;
		FGameplayTag Point;
		FTransform Offset;
		FOrder Order;
		bool bHide{};
	};
	struct FBone { int32 Count{}; bool bWasHidden{}; };
	TMap<TPair<TWeakObjectPtr<USkeletalMeshComponent>, FName>, FBone> HiddenBones;
	TArray<FProvider> Providers;
	TArray<FConsumer> Consumers;
	uint64 NextId{};
	bool bResolving{};
	bool bPending{};

	static void Apply(const TArray<FConsumer>& Active, const TArray<FProvider>& Candidates, USceneComponent* Fallback);
};

namespace UE::Equipment::Attach
{
	using FRegistry = FEquipmentAttachRegistry;
	static FRegistry& Get(TSharedPtr<FRegistry>& Registry)
	{
		if (!Registry) { Registry = MakeShared<FRegistry>(); }
		return *Registry;
	}
}

FEquipmentAttachTargetHandle UEquipmentManagerComponent::RegisterAttachTarget(FGameplayTag PointTag,
	const FEquipmentAttachTarget& Target, int32 Priority, FName ProviderId)
{
	if (!PointTag.IsValid() || !Target.IsValid()) { return {}; }
	auto& Registry{ UE::Equipment::Attach::Get(AttachRegistry) };
	if (Registry.Providers.ContainsByPredicate([&](const auto& P)
		{ return P.Kind == FEquipmentAttachRegistry::EKind::Manual && P.Point == PointTag && P.Id == ProviderId && P.Target.IsValid(); }))
	{
		UE_LOGFMT(LogEquipment, Error, "Duplicate manual attach provider {Id} for {Point}", ProviderId, PointTag.ToString());
		return {};
	}
	FEquipmentAttachTargetHandle Handle;
	Handle.Manager = this;
	Handle.Id = ++Registry.NextId;
	Registry.Providers.Add({ Handle, PointTag, Target, Priority, FEquipmentAttachRegistry::EKind::Manual, ProviderId });
	RefreshAttachTargets();
	return Handle;
}

void UEquipmentManagerComponent::RegisterDefaultTarget(FGameplayTag Point, const FEquipmentAttachTarget& Target, int32 Index)
{
	auto& Registry{ UE::Equipment::Attach::Get(AttachRegistry) };
	FEquipmentAttachTargetHandle Handle;
	Handle.Manager = this;
	Handle.Id = ++Registry.NextId;
	Registry.Providers.Add({ Handle, Point, Target, 0, FEquipmentAttachRegistry::EKind::PawnDefault, NAME_None, {}, Index });
	RefreshAttachTargets();
}

FEquipmentAttachTargetHandle UEquipmentManagerComponent::RegisterProvidedTarget(UEquipmentInstance& Node, int32 ComponentIndex,
	USceneComponent& Scene, const FEquipmentProvidedAttachTarget& Target, int32 EntryIndex)
{
	if (!Target.PointTag.IsValid() || !IsInstanceAttachedToLiveSlot(&Node) || !IsValid(&Scene)) { return {}; }
	auto& Registry{ UE::Equipment::Attach::Get(AttachRegistry) };
	FEquipmentAttachTargetHandle Handle;
	Handle.Manager = this;
	Handle.Id = ++Registry.NextId;
	Registry.Providers.Add({ Handle, Target.PointTag, { &Scene, Target.SocketName, Target.RelativeOffset },
		Target.Priority, FEquipmentAttachRegistry::EKind::Equipment, Target.ProviderId, &Node, EntryIndex,
		{ MAX_int32, MAX_int32, ComponentIndex } });
	RefreshAttachTargets();
	return Handle;
}

void UEquipmentManagerComponent::UnregisterAttachTarget(FEquipmentAttachTargetHandle Handle)
{
	if (Handle.Manager == this && AttachRegistry && AttachRegistry->Providers.RemoveAllSwap([&](const auto& P) { return P.Handle == Handle; }))
	{
		RefreshAttachTargets();
	}
}

bool UEquipmentManagerComponent::FindAttachTarget(FGameplayTag Point, FEquipmentAttachTarget& OutTarget) const
{
	if (AttachRegistry)
	{
		for (const auto& P : AttachRegistry->Providers)
		{
			if (P.Point == Point && P.Target.IsValid() && (P.Kind != FEquipmentAttachRegistry::EKind::Equipment || IsInstanceAttachedToLiveSlot(P.Node.Get())))
			{
				OutTarget = P.Target;
				return true;
			}
		}
	}
	OutTarget = {};
	return false;
}

void UEquipmentManagerComponent::SetAttachConsumer(UEquipmentInstance& Node, int32 ComponentIndex, USceneComponent* Scene,
	FGameplayTag Point, const FTransform& Offset, bool bHideWhenUnattached)
{
	if (!AttachRegistry && !Scene) { return; }
	auto& Registry{ UE::Equipment::Attach::Get(AttachRegistry) };
	auto& Consumers{ Registry.Consumers };
	const int32 Index{ Consumers.IndexOfByPredicate([&](const auto& C) { return C.Node == &Node && C.Order.Component == ComponentIndex; }) };
	if (Index != INDEX_NONE)
	{
		const auto& Old{ Consumers[Index] };
		if (Scene && Old.Scene == Scene && Old.Point == Point && Old.Offset.Equals(Offset) && Old.bHide == bHideWhenUnattached) { return; }
		Consumers.RemoveAtSwap(Index);
	}
	else if (!Scene) { return; }
	if (Scene && IsInstanceAttachedToLiveSlot(&Node))
	{
		Consumers.Add({ &Node, Scene, Point, Offset, { MAX_int32, MAX_int32, ComponentIndex }, bHideWhenUnattached });
	}
	RefreshAttachTargets();
}

void UEquipmentManagerComponent::RefreshAttachTargets()
{
	const auto KeepAlive{ AttachRegistry };
	if (!KeepAlive) { return; }
	auto& Registry{ *KeepAlive };
	if (Registry.bResolving) { Registry.bPending = true; return; }
	TGuardValue<bool> Guard{ Registry.bResolving, true };
	do
	{
		Registry.bPending = false;
		TMap<const UEquipmentInstance*, FEquipmentAttachRegistry::FOrder> Orders;
		for (int32 Slot{}; Slot < SlotConfigs.Num(); ++Slot)
		{
			if (auto* Root{ GetSlotInstance(SlotConfigs[Slot].SlotTag) })
			{
				int32 Preorder{};
				Root->ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
				{
					Orders.Add(&Node, { Slot, Preorder++ });
				});
			}
		}
		const auto RestoreOrder{ [&](auto& Entry)
		{
			const auto* Order{ Orders.Find(Entry.Node.Get()) };
			if (!Order) { return false; }
			Entry.Order.Slot = Order->Slot;
			Entry.Order.Preorder = Order->Preorder;
			return true;
		} };
		Registry.Providers.RemoveAllSwap([&](auto& P)
		{
			return !P.Target.IsValid() || (P.Kind == FEquipmentAttachRegistry::EKind::Equipment && !RestoreOrder(P));
		});
		Registry.Providers.Sort();
		AttachTargets.Reset();
		for (const auto& P : Registry.Providers)
		{
			if (!AttachTargets.Contains(P.Point)) { AttachTargets.Add(P.Point, P.Target); }
		}
		Registry.Consumers.RemoveAllSwap([&](auto& C) { return !C.Scene.IsValid() || !RestoreOrder(C); });
		Registry.Consumers.Sort([](const auto& A, const auto& B) { return A.Order < B.Order; });
		// Scene callbacks can change the registry during application.
		const auto Active{ Registry.Consumers };
		const auto Candidates{ Registry.Providers };
		FEquipmentAttachRegistry::Apply(Active, Candidates, GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
		OnAttachTargetsChangedNative.Broadcast();
	} while (Registry.bPending && AttachRegistry == KeepAlive);
}

void FEquipmentAttachRegistry::Apply(const TArray<FConsumer>& Active, const TArray<FProvider>& Candidates, USceneComponent* Fallback)
{
	if (Active.IsEmpty()) { return; }
	using FRoot = const UEquipmentInstance*;
	TMap<const USceneComponent*, FRoot> Replaceable;
	for (const auto& C : Active) { Replaceable.Add(C.Scene.Get(), C.Node->GetRootInstance()); }

	struct FChoice
	{
		int32 Provider{ INDEX_NONE };
		FRoot Parent{};
		FEquipmentAttachTarget Target;
	};
	TSet<TPair<int32, int32>> Rejected;
	// Each retry permanently excludes one failing edge for this solve.
	for (;;)
	{
		TArray<FChoice> Choices;
		TMultiMap<FRoot, FRoot> Edges;
		for (int32 I{}; I < Active.Num(); ++I)
		{
			const auto& C{ Active[I] };
			auto& Choice{ Choices.AddDefaulted_GetRef() };
			Choice.Target.TargetComponent = Fallback;
			if (!C.Node.IsValid() || !C.Scene.IsValid()) { continue; }
			const auto* Root{ C.Node->GetRootInstance() };
			for (int32 P{}; P < Candidates.Num(); ++P)
			{
				const auto& Candidate{ Candidates[P] };
				if (C.Point != Candidate.Point || !Candidate.Target.IsValid() || Rejected.Contains({ I, P })) { continue; }
				FRoot Parent{ Candidate.Node.IsValid() ? Candidate.Node->GetRootInstance() : nullptr };
				bool bCycle{ Parent == Root };
				// A replaceable physical edge says nothing about the desired parent this pass.
				for (auto* Scene{ Candidate.Target.TargetComponent.Get() }; Scene; Scene = Scene->GetAttachParent())
				{
					if (Scene == C.Scene.Get()) { bCycle = true; break; }
					if (const auto* Managed{ Replaceable.Find(Scene) }) { Parent = *Managed; break; }
				}
				TArray<FRoot> Stack;
				TSet<FRoot> Seen;
				if (Parent) { Stack.Add(Parent); }
				while (Stack.Num() && !bCycle)
				{
					FRoot Head{ Stack.Pop(EAllowShrinking::No) };
					if (Head == Root) { bCycle = true; break; }
					if (Seen.Contains(Head)) { continue; }
					Seen.Add(Head);
					Edges.MultiFind(Head, Stack);
				}
				if (bCycle) { continue; }
				if (Parent) { Edges.Add(Root, Parent); }
				Choice = { P, Parent, Candidate.Target };
				break;
			}
		}

		for (int32 I{}; I < Active.Num(); ++I)
		{
			auto* Scene{ Active[I].Scene.Get() };
			const auto& Target{ Choices[I].Target };
			if (Scene && Scene->GetAttachParent() && (Scene->GetAttachParent() != Target.TargetComponent.Get()
				|| Scene->GetAttachSocketName() != Target.SocketName || !Scene->GetRelativeTransform().Equals(Active[I].Offset * Target.RelativeOffset)))
			{
				Scene->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
			}
		}

		TSet<int32> Done;
		bool bRetry{};
		while (Done.Num() < Active.Num())
		{
			int32 Next{ INDEX_NONE };
			for (int32 I{}; I < Active.Num(); ++I)
			{
				if (Done.Contains(I)) { continue; }
				bool bWaiting{};
				if (Choices[I].Parent)
				{
					for (int32 J{}; J < Active.Num(); ++J)
					{
						if (!Done.Contains(J) && Active[J].Node.IsValid() && Active[J].Node->GetRootInstance() == Choices[I].Parent)
						{
							bWaiting = true;
							break;
						}
					}
				}
				if (!bWaiting) { Next = I; break; }
			}
			if (!ensure(Next != INDEX_NONE)) { return; }
			Done.Add(Next);
			const auto& C{ Active[Next] };
			const auto& Choice{ Choices[Next] };
			auto* Scene{ C.Scene.Get() };
			auto* Target{ Choice.Target.TargetComponent.Get() };
			if (!Scene) { continue; }
			const bool bAttached{ Target && Target != Scene && !Target->IsAttachedTo(Scene)
				&& Scene->AttachToComponent(Target, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Choice.Target.SocketName) };
			if (!bAttached && Choice.Provider != INDEX_NONE)
			{
				Rejected.Add({ Next, Choice.Provider });
				bRetry = true;
				break;
			}
			if (bAttached) { Scene->SetRelativeTransform(C.Offset * Choice.Target.RelativeOffset); }
			if (auto* Actor{ Scene->GetOwner() }; Actor && Actor->GetRootComponent() == Scene)
			{
				Actor->SetActorHiddenInGame(C.bHide && (!bAttached || Choice.Provider == INDEX_NONE));
			}
		}
		if (!bRetry) { break; }
	}
}

void UEquipmentManagerComponent::SetEquipmentBoneHidden(USkeletalMeshComponent& Parent, FName Bone, bool bHidden)
{
	auto& Bones{ UE::Equipment::Attach::Get(AttachRegistry).HiddenBones };
	const TPair<TWeakObjectPtr<USkeletalMeshComponent>, FName> Key{ &Parent, Bone };
	if (bHidden)
	{
		auto& Entry{ Bones.FindOrAdd(Key) };
		if (Entry.Count++ == 0)
		{
			Entry.bWasHidden = Parent.IsBoneHiddenByName(Bone);
			if (!Entry.bWasHidden) { Parent.HideBoneByName(Bone, PBO_None); }
		}
	}
	else if (auto* Entry{ Bones.Find(Key) }; Entry && --Entry->Count == 0)
	{
		if (!Entry->bWasHidden) { Parent.UnHideBoneByName(Bone); }
		Bones.Remove(Key);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
int32 UEquipmentManagerComponent::GetBoneHideCountForTest(USkeletalMeshComponent& Parent, FName Bone) const
{
	if (!AttachRegistry) { return 0; }
	const auto* Entry{ AttachRegistry->HiddenBones.Find({ &Parent, Bone }) };
	return Entry ? Entry->Count : 0;
}
#endif
