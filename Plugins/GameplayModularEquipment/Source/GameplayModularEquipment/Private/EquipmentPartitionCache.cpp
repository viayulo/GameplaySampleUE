#include "EquipmentInstance.h"

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "EquipmentCapabilities.h"
#include "EquipmentComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentShot.h"
#include "Math/Matrix.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/Vector4.h"
#include "Misc/Optional.h"
#include "StructUtils/StructView.h"
#include "Templates/Casts.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/WeakObjectPtrTemplates.h"

/** Immutable after publication. Neither child instances nor handler CDOs are retained by this snapshot. */
struct FEquipmentCompiledPartitionCache
{
	struct FFamily
	{
		TArray<FEquipmentPartitionComponentRef, TInlineAllocator<1>> Candidates;
		FEquipmentPartitionComponentRef Winner;
		int32 Priority{ MIN_int32 };
	};

	TMap<const UScriptStruct*, FFamily> Families;
	TMap<TWeakObjectPtr<const UEquipmentInstance>, FMatrix> ToRoot;
	TOptional<FEquipmentProjectileTraceParams> Trace;
	TArray<TWeakObjectPtr<const UEquipmentGlobalSystem>, TInlineAllocator<2>> Reactions;
};

void UEquipmentInstance::CompilePartitionCache()
{
	struct FTraceCandidate
	{
		const IEquipmentTraceParamProvider* Provider;
		FConstStructView Config;
		int32 Priority;
		int32 Depth;
	};

	TSharedPtr<FEquipmentCompiledPartitionCache> Compiled{ MakeShared<FEquipmentCompiledPartitionCache>() };
	TArray<FTraceCandidate, TInlineAllocator<2>> TraceCandidates;
	TArray<const UScriptStruct*, TInlineAllocator<4>> ReactionTypes;
	ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32 Depth)
	{
		FMatrix ToRoot{ FMatrix::Identity };
		bool bHasOffset{};
		const auto* DefinitionView{ Node.GetDefinition() };
		for (int32 Index{}; DefinitionView && Index < DefinitionView->GetNumComponents(); ++Index)
		{
			const auto View{ DefinitionView->GetComponentAt(Index) };
			const auto* Component{ View.GetPtr() };
			if (!Component)
			{
				continue;
			}
			const FEquipmentPartitionComponentRef Entry{ &Node, Index, Depth };
			const bool bEligible{ Depth == 0 || Component->bOverridesHostComponent };
			for (const UStruct* Type{ View.GetScriptStruct() }; Type; Type = Type->GetSuperStruct())
			{
				const auto* Struct{ Cast<UScriptStruct>(Type) };
				if (!Struct) { break; }
				auto& Family{ Compiled->Families.FindOrAdd(Struct) };
				Family.Candidates.Add(Entry);
				// A tie keeps the first canonical slot, then the lower component index.
				if (bEligible && (Family.Winner.ComponentIndex == INDEX_NONE || Component->OverridePriority > Family.Priority
					|| (Component->OverridePriority == Family.Priority && Depth > Family.Winner.Depth)))
				{
					Family.Winner = Entry;
					Family.Priority = Component->OverridePriority;
				}
			}
			if (const auto* System{ Node.GetResolvedGlobalSystem(Index) })
			{
				if (const auto* Socket{ System->AsSocketProvider() }; Socket && !bHasOffset)
				{
					ToRoot = Socket->GetRelativeOffset(View).ToMatrixWithScale();
					bHasOffset = true;
				}
				if (!bEligible) { continue; }
				if (System->AsShotReaction())
				{
					ReactionTypes.AddUnique(System->GetTargetComponentType());
				}
				if (const auto* Provider{ System->AsTraceParamProvider() })
				{
					TraceCandidates.Add({ Provider, View, Component->OverridePriority, Depth });
				}
			}
		}

		// Canonical traversal visits the parent first. Independent hosts inherit geometry across
		// the partition boundary without inheriting their parent's tuning or trace providers.
		if (const auto* Parent{ Node.GetParentInstance() })
		{
			const auto* ParentDef{ Parent->GetDefinition() };
			if (const auto* Slot{ ParentDef ? ParentDef->FindAttachmentSlot(Node.GetAttachedSlotTag()) : nullptr })
			{
				ToRoot *= Slot->AttachOffset.ToMatrixWithScale();
			}
			const auto* OuterCache{ Depth ? Compiled.Get() : Parent->GetExecutionHostInstance()->PartitionCache.Get() };
			if (const auto* Offset{ OuterCache ? OuterCache->ToRoot.Find(Parent) : nullptr })
			{
				ToRoot *= *Offset;
			}
		}
		if (!ToRoot.Equals(FMatrix::Identity, 0.0))
		{
			Compiled->ToRoot.Add(&Node, ToRoot);
		}
	}, /*bPartitionOnly=*/true);

	for (auto& Pair : Compiled->Families)
	{
		Pair.Value.Candidates.StableSort([](const auto& A, const auto& B) { return A.Depth > B.Depth; });
	}
	for (const auto* Type : ReactionTypes)
	{
		if (const auto* Family{ Compiled->Families.Find(Type) })
		{
			if (const auto* Source{ Family->Winner.Source.Get() })
			{
				const auto* System{ Source->GetResolvedGlobalSystem(Family->Winner.ComponentIndex) };
				if (System && System->AsShotReaction())
				{
					Compiled->Reactions.AddUnique(TWeakObjectPtr<const UEquipmentGlobalSystem>{ System });
				}
			}
		}
	}

	// Trace providers can decline a configuration. The next eligible provider then supplies clearance.
	TraceCandidates.StableSort([](const FTraceCandidate& A, const FTraceCandidate& B)
	{
		return A.Priority != B.Priority ? A.Priority > B.Priority : A.Depth > B.Depth;
	});
	for (const auto& Candidate : TraceCandidates)
	{
		FEquipmentProjectileTraceParams Params;
		if (Candidate.Provider->QueryProjectileTraceParams(Candidate.Config, Params))
		{
			Compiled->Trace = Params;
			break;
		}
	}
	PartitionCache = Compiled;
}

const TSharedPtr<const FEquipmentCompiledPartitionCache>& UEquipmentInstance::GetCompiledPartitionCache() const
{
	auto* Host{ GetExecutionHostInstance() };
	if (!Host->IsClientReady() || (Host->ParentInstance && !Host->GetRootInstance()->IsClientReady()))
	{
		static const TSharedPtr<const FEquipmentCompiledPartitionCache> Empty;
		return Empty;
	}
	// Slots are already pinned and warm. Standalone instances can be re-bound to a different registry.
	if (!Host->bGlobalSystemsPinned)
	{
		Host->EnsureGlobalSystemsResolved();
	}
	if (!Host->PartitionCache)
	{
		Host->CompilePartitionCache();
	}
	return Host->PartitionCache;
}

TConstArrayView<FEquipmentPartitionComponentRef> UEquipmentInstance::GetPartitionCandidates(const UScriptStruct* Type) const
{
	const auto& Compiled{ GetCompiledPartitionCache() };
	if (const auto* Family{ Compiled ? Compiled->Families.Find(Type) : nullptr })
	{
		return Family->Candidates;
	}
	return {};
}

FVector UEquipmentInstance::GetAuthoredPositionInRootSpace(const FVector& LocalPosition) const
{
	const auto& Compiled{ GetCompiledPartitionCache() };
	const auto* Transform{ Compiled ? Compiled->ToRoot.Find(this) : nullptr };
	return Transform ? FVector{ Transform->TransformPosition(LocalPosition) } : LocalPosition;
}

const FEquipmentComponent* UEquipmentInstance::FindEffectiveComponent(const UScriptStruct* Type,
	UEquipmentInstance*& OutSource, int32& OutIndex) const
{
	const auto& Compiled{ GetCompiledPartitionCache() };
	const auto* Family{ Compiled ? Compiled->Families.Find(Type) : nullptr };
	OutSource = Family ? Family->Winner.Source.Get() : nullptr;
	OutIndex = OutSource ? Family->Winner.ComponentIndex : INDEX_NONE;
	return OutSource && OutSource->Definition ? OutSource->Definition->GetComponentAt(OutIndex).GetPtr() : nullptr;
}

bool UEquipmentInstance::QueryProjectileTraceParams(FEquipmentProjectileTraceParams& Out) const
{
	const auto& Compiled{ GetCompiledPartitionCache() };
	if (Compiled && Compiled->Trace.IsSet())
	{
		Out = Compiled->Trace.GetValue();
		return true;
	}
	Out = {};
	return false;
}

void UEquipmentInstance::DispatchShotReactions(double Now)
{
	// Hold the original list through callbacks which may synchronously swap a part.
	const auto Compiled{ GetCompiledPartitionCache() };
	if (!Compiled) { return; }
	for (const auto& Entry : Compiled->Reactions)
	{
		const auto* System{ Entry.Get() };
		if (const auto* Reaction{ System ? System->AsShotReaction() : nullptr })
		{
			Reaction->OnShotExecuted(*this, Now);
		}
	}
}
