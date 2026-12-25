#include "Manager/EquipmentLoadoutResolver.h"

#include "Containers/Array.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutProvider.h"
#include "EquipmentLog.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Logging/StructuredLog.h"
#include "Manager/EquipmentDefinitionLoad.h"
#include "Manager/EquipmentTreeRestorer.h"
#include "Manager/EquipmentTransitionExecutor.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "TimerManager.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

void FEquipmentLoadoutResolver::CancelPendingLoadoutWork()
{
	Loadout.AdvanceGeneration();
	Loadout.ClearProvider();
	FEquipmentDefinitionLoad::CancelBatch(Loadout.PendingHandles());
	Loadout.RetainedDefinitions().Reset();
}

void FEquipmentLoadoutResolver::BeginLoadoutResolution()
{
	const AActor* Owner = Manager.GetOwner();
	if (!Owner || !Owner->HasAuthority() || Loadout.HasStarted())
	{
		return;
	}

	Loadout.Start();
	Loadout.EnsureSlots();

	const uint64 Gen = Loadout.AdvanceGeneration();
	Loadout.Publish({});

	if (Loadout.Providers().IsEmpty())
	{
		BeginDefaultLoadoutLoad(Gen, FName(TEXT("DefaultLoadout")));
		return;
	}

	QueryNextLoadoutProvider(Gen, 0);
}

void FEquipmentLoadoutResolver::QueryNextLoadoutProvider(const uint64 Generation, const int32 ProviderIndex)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}

	int32 IndexToTry = ProviderIndex;
	while (Loadout.Providers().IsValidIndex(IndexToTry) && Loadout.Providers()[IndexToTry] == nullptr)
	{
		++IndexToTry;
	}

	if (!Loadout.Providers().IsValidIndex(IndexToTry))
	{
		BeginDefaultLoadoutLoad(Generation, FName(TEXT("DefaultLoadout")));
		return;
	}

	UEquipmentLoadoutProvider* Provider = Loadout.Providers()[IndexToTry];
	const FName ProviderSource = Provider->GetClass()->GetFName();
	Loadout.SelectProvider(IndexToTry, ProviderSource);

	if (UWorld* World = Manager.GetWorld(); World && Loadout.TimeoutSeconds() > 0.0f)
	{
		TWeakObjectPtr<UEquipmentManagerComponent> WeakThis(&Manager);
		World->GetTimerManager().SetTimer(
			Loadout.TimeoutTimer(),
			FTimerDelegate::CreateWeakLambda(&Manager, [WeakThis, Generation, IndexToTry, ProviderSource]()
			{
				if (UEquipmentManagerComponent* Self = WeakThis.Get())
				{
					FEquipmentLoadoutResolver{ *Self }.HandleProviderTimeout(Generation, IndexToTry, ProviderSource);
				}
			}),
			Loadout.TimeoutSeconds(),
			/*bInLoop=*/false);
	}

	TWeakObjectPtr<UEquipmentManagerComponent> WeakThis(&Manager);
	Provider->RequestLoadout(Manager, FOnEquipmentLoadoutResolved::CreateLambda(
		[WeakThis, Generation, IndexToTry, ProviderSource](const EEquipmentLoadoutResult Result, const FEquipmentLoadoutSnapshot& Snapshot)
		{
			if (UEquipmentManagerComponent* Self = WeakThis.Get())
			{
				FEquipmentLoadoutResolver{ *Self }.HandleProviderResult(Generation, IndexToTry, ProviderSource, Result, Snapshot);
			}
		}));
}

void FEquipmentLoadoutResolver::HandleProviderResult(
	const uint64 Generation,
	const int32 ProviderIndex,
	const FName ProviderSource,
	const EEquipmentLoadoutResult Result,
	const FEquipmentLoadoutSnapshot& Snapshot)
{
	if (Generation != Loadout.Generation() || ProviderIndex != Loadout.ProviderIndex())
	{
		return;
	}

	Loadout.ClearProvider();

	switch (Result)
	{
		case EEquipmentLoadoutResult::Provided:
			// An intentionally empty snapshot is honored: do not spawn DefaultLoadout.
			BeginSnapshotDefinitionLoad(Generation, ProviderSource, Snapshot);
			break;

		case EEquipmentLoadoutResult::NotAvailable:
			QueryNextLoadoutProvider(Generation, ProviderIndex + 1);
			break;

		case EEquipmentLoadoutResult::Failed:
		{
			const uint64 FailureGeneration{ Loadout.AdvanceGeneration() };
			FEquipmentLoadoutApplyReport Report;
			Report.Status.Phase = EEquipmentLoadoutPhase::Failed;
			Report.Status.Source = ProviderSource;
			Loadout.Publish(MoveTemp(Report));
			const FEquipmentLoadoutStatus Failure{ Manager.GetLoadoutStatus() };
			Manager.OnLoadoutFailedNative.Broadcast(Failure);
			if (FailureGeneration != Loadout.Generation())
			{
				return;
			}
			Manager.OnLoadoutFailed.Broadcast(Failure);

			if (Loadout.ShouldFallback())
			{
				BeginDefaultLoadoutLoad(FailureGeneration, FName(TEXT("DefaultLoadout")));
			}
			break;
		}
	}
}

void FEquipmentLoadoutResolver::HandleProviderTimeout(const uint64 Generation, const int32 ProviderIndex, const FName ProviderSource)
{
	if (Generation != Loadout.Generation() || ProviderIndex != Loadout.ProviderIndex())
	{
		return;
	}

	UE_LOG(LogEquipment, Warning,
		TEXT("HandleProviderTimeout: Provider '%s' timed out after %.2fs on %s."),
		*ProviderSource.ToString(),
		Loadout.TimeoutSeconds(),
		*GetNameSafe(Manager.GetOwner()));

	HandleProviderResult(Generation, ProviderIndex, ProviderSource, EEquipmentLoadoutResult::Failed, FEquipmentLoadoutSnapshot());
}

void FEquipmentLoadoutResolver::BeginDefaultLoadoutLoad(const uint64 Generation, const FName SourceName)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}

	TArray<FSoftObjectPath> Paths;
	bool bNeedsLoad{ false };
	for (const FEquipmentDefaultLoadoutEntry& Entry : Loadout.Defaults())
	{
		if (!Entry.Definition.IsNull())
		{
			Paths.AddUnique(Entry.Definition.ToSoftObjectPath());
			bNeedsLoad = bNeedsLoad || !Entry.Definition.IsValid();
		}
	}

	if (!bNeedsLoad || !UAssetManager::IsInitialized())
	{
		ApplyDefaults(Generation, SourceName);
		return;
	}

	// Hold already-resident entries too while waiting for the rest of the batch.
	FEquipmentDefinitionLoad::TrackRetained(Manager, Loadout.PendingHandles(),
		UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths)),
		[Owner = &Manager, Generation, SourceName]()
		{
			FEquipmentLoadoutResolver{ *Owner }.ApplyDefaults(Generation, SourceName);
		});
}

void FEquipmentLoadoutResolver::ApplyDefaults(const uint64 Generation, const FName SourceName)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}

	FEquipmentLoadoutSnapshot Snapshot;
	TMap<FPrimaryAssetId, const UEquipmentDefinition*> PreResolved;

	for (const FEquipmentDefaultLoadoutEntry& Entry : Loadout.Defaults())
	{
		const UEquipmentDefinition* Def = Entry.Definition.Get();
		if (!Def && !Entry.Definition.IsNull())
		{
			Def = Cast<UEquipmentDefinition>(Entry.Definition.ToSoftObjectPath().ResolveObject());
		}
		// Preserve the source index even for a null or unresolved default.
		FEquipmentSnapshotEntry& SnapEntry{ Snapshot.Entries.AddDefaulted_GetRef() };
		SnapEntry.SlotTag = Entry.SlotTag;
		SnapEntry.Activation = Entry.bEquipOnSpawn ? EEquipmentSnapshotActivation::Equipped : EEquipmentSnapshotActivation::Slotted;
		SnapEntry.WieldingPoint = Entry.PreferredWieldingPoint;
		if (Def)
		{
			SnapEntry.DefinitionId = Def->GetPrimaryAssetId();
			PreResolved.Add(SnapEntry.DefinitionId, Def);
		}
	}

	PreloadChildren(Generation, SourceName, Snapshot, MoveTemp(PreResolved));
}

void FEquipmentLoadoutResolver::BeginSnapshotDefinitionLoad(
	const uint64 Generation,
	const FName SourceName,
	const FEquipmentLoadoutSnapshot& Snapshot)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}

	PreloadChildren(Generation, SourceName, Snapshot, {});
}

void FEquipmentLoadoutResolver::PreloadChildren(uint64 Generation, FName Source, const FEquipmentLoadoutSnapshot& Snapshot,
	TMap<FPrimaryAssetId, const UEquipmentDefinition*> Resolved, TArray<FSoftObjectPath> Requested, int32 Pass)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}
	auto* Assets{ UAssetManager::GetIfInitialized() };
	TArray<FSoftObjectPath> Paths;
	const auto Queue{ [&](const FSoftObjectPath& Path)
	{
		if (Path.IsValid() && !Requested.Contains(Path))
		{
			Paths.AddUnique(Path);
		}
	} };
	const auto Resolve{ [&](FPrimaryAssetId Id)
	{
		const auto* Def{ ResolveDefinitionByAssetId(Id, &Resolved) };
		if (Def)
		{
			Resolved.Add(Id, Def);
			Loadout.RetainedDefinitions().AddUnique(Def);
		}
		else if (Assets && Id.IsValid())
		{
			Queue(Assets->GetPrimaryAssetPath(Id));
		}
		return Def;
	} };
	for (const auto& Entry : Snapshot.Entries)
	{
		const auto* Root{ Resolve(Entry.DefinitionId) };
		TMap<int32, TMap<FGameplayTag, int32>> Children;
		for (int32 I{}; I < Entry.AttachedParts.Num(); ++I)
		{
			const auto& Part{ Entry.AttachedParts[I] };
			Children.FindOrAdd(Part.ParentIndex).Add(Part.AttachSlotTag, I);
			Resolve(Part.DefinitionId);
		}
		const auto Visit{ [&](auto&& Self, const UEquipmentDefinition* Node, int32 Parent, int32 Depth) -> void
		{
			if (!Node || Depth >= UE::Equipment::MaxAttachmentDepth)
			{
				return;
			}
			const auto* Group{ Children.Find(Parent) };
			for (const auto& Slot : Node->AttachmentSlots)
			{
				if (const auto* Record{ Group ? Group->Find(Slot.SlotTag) : nullptr })
				{
					Self(Self, Resolved.FindRef(Entry.AttachedParts[*Record].DefinitionId), *Record, Depth + 1);
				}
				else if (const auto* Part{ Slot.DefaultPart.Get() })
				{
					Loadout.RetainedDefinitions().AddUnique(Part);
					Self(Self, Part, -2, Depth + 1);
				}
				else
				{
					Queue(Slot.DefaultPart.ToSoftObjectPath());
				}
			}
		} };
		Visit(Visit, Root, INDEX_NONE, 0);
	}
	if (Assets && !Paths.IsEmpty() && Pass <= UE::Equipment::MaxAttachmentDepth)
	{
		Requested.Append(Paths);
		FEquipmentDefinitionLoad::TrackRetained(Manager, Loadout.PendingHandles(),
			UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths)),
			[Owner = &Manager, Generation, Source, Snapshot, Resolved = MoveTemp(Resolved), Requested = MoveTemp(Requested), Pass]() mutable
			{
				FEquipmentLoadoutResolver{ *Owner }.PreloadChildren(Generation, Source, Snapshot, MoveTemp(Resolved),
					MoveTemp(Requested), Pass + 1);
			});
		return;
	}
	// Detach before calling user hooks so a reentrant load keeps its own batch.
	auto Batch{ MoveTemp(Loadout.PendingHandles()) };
	FinishSnapshotApply(Generation, Source, Snapshot, Resolved);
	if (Generation == Loadout.Generation())
	{
		Loadout.RetainedDefinitions().Reset();
	}
	for (const auto& Handle : Batch)
	{
		if (Handle && Handle->IsActive())
		{
			Handle->ReleaseHandle();
		}
	}
}

void FEquipmentLoadoutResolver::FinishSnapshotApply(
	const uint64 Generation,
	const FName SourceName,
	const FEquipmentLoadoutSnapshot& Snapshot,
	const TMap<FPrimaryAssetId, const UEquipmentDefinition*>& PreResolvedDefinitions,
	const bool bCompleteCycle)
{
	if (Generation != Loadout.Generation())
	{
		return;
	}

	FEquipmentLoadoutApplyReport Report;
	Report.Status.Source = SourceName;
	Report.Status.RequestedEntries = Snapshot.Entries.Num();
	ApplyLoadoutSnapshotInternal(Generation, Snapshot, &PreResolvedDefinitions, Report);
	if (Generation != Loadout.Generation())
	{
		return;
	}
	auto& Status{ Report.Status };
	Status.Phase = Status.AppliedEntries == Status.RequestedEntries && Status.FailedEquips == 0 && Status.SkippedStates == 0
		? EEquipmentLoadoutPhase::Applied : EEquipmentLoadoutPhase::Partial;
	Loadout.Publish(MoveTemp(Report), bCompleteCycle);
	if (!bCompleteCycle)
	{
		return;
	}
	const FEquipmentLoadoutStatus Applied{ Manager.GetLoadoutStatus() };
	Manager.OnLoadoutAppliedNative.Broadcast(Applied);
	if (Generation == Loadout.Generation())
	{
		Manager.OnLoadoutApplied.Broadcast(Applied);
	}
}

void FEquipmentLoadoutResolver::ApplyLoadoutSnapshot(const FEquipmentLoadoutSnapshot& Snapshot)
{
	const AActor* Owner = Manager.GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	const FName Source{ TEXT("DirectSnapshot") };

	// A direct restore supersedes older writes. Only complete a status cycle if one was pending.
	const bool bTakingOver{ Loadout.HasStarted() && Manager.GetLoadoutStatus().Phase == EEquipmentLoadoutPhase::Pending };
	CancelPendingLoadoutWork();
	Loadout.EnsureSlots();
	FinishSnapshotApply(Loadout.Generation(), Source, Snapshot, {}, bTakingOver);
}

void FEquipmentLoadoutResolver::ApplyLoadoutSnapshotInternal(
	const uint64 Generation, FEquipmentLoadoutSnapshot Snapshot,
	const TMap<FPrimaryAssetId, const UEquipmentDefinition*>* PreResolvedDefinitions,
	FEquipmentLoadoutApplyReport& Report)
{
	// Own the entry list. A synchronous provider can reuse its snapshot storage during a hook.
	struct FSlottedEntry
	{
		int32 Index;
		TWeakObjectPtr<UEquipmentInstance> ExpectedInstance;
		FGameplayTag RejectReason;
	};
	TArray<FSlottedEntry> Slotted;
	const auto Diagnose{ [&](const int32 Index, const EEquipmentLoadoutIssue Reason,
		const int32 StateIndex = INDEX_NONE, const FGameplayTag RejectReason = FGameplayTag{})
	{
		const auto& Entry{ Snapshot.Entries[Index] };
		Report.Diagnostics.Add({ Reason, Index, Entry.SlotTag, Entry.DefinitionId, StateIndex, RejectReason });
	} };

	for (int32 Index{ 0 }; Index < Snapshot.Entries.Num(); ++Index)
	{
		const auto& Entry{ Snapshot.Entries[Index] };
		if (!Loadout.HasSlot(Entry.SlotTag))
		{
			Diagnose(Index, EEquipmentLoadoutIssue::InvalidSlot);
			UE_LOG(LogEquipment, Warning,
				TEXT("ApplyLoadoutSnapshot: SlotTag '%s' is not configured on %s; skipping entry."),
				*Entry.SlotTag.ToString(),
				*GetNameSafe(Manager.GetOwner()));
			continue;
		}

		const UEquipmentDefinition* Def = ResolveDefinitionByAssetId(Entry.DefinitionId, PreResolvedDefinitions);
		if (!Def)
		{
			Diagnose(Index, EEquipmentLoadoutIssue::MissingDefinition);
			UE_LOG(LogEquipment, Warning,
				TEXT("ApplyLoadoutSnapshot: Could not resolve Definition '%s' for slot '%s' on %s; skipping entry."),
				*Entry.DefinitionId.ToString(),
				*Entry.SlotTag.ToString(),
				*GetNameSafe(Manager.GetOwner()));
			continue;
		}

		if (!Def->AllowedSlotTags.IsEmpty() && !Def->AllowedSlotTags.HasTag(Entry.SlotTag))
		{
			Diagnose(Index, EEquipmentLoadoutIssue::SlotNotAllowed);
			UE_LOG(LogEquipment, Warning,
				TEXT("ApplyLoadoutSnapshot: Definition '%s' is not allowed in slot '%s' on %s; skipping entry."),
				*Def->GetName(),
				*Entry.SlotTag.ToString(),
				*GetNameSafe(Manager.GetOwner()));
			continue;
		}

		auto* NewInstance{ FEquipmentTreeRestorer{ Manager, false, PreResolvedDefinitions }.BuildAndRestoreTree(
			*Def, Entry, nullptr,
			[&](const int32 StateIndex, const EEquipmentLoadoutIssue Reason)
			{
				Diagnose(Index, Reason, StateIndex);
				++Report.Status.SkippedStates;
			}) };
		if (Generation != Loadout.Generation())
		{
			return;
		}

		if (!NewInstance)
		{
			Diagnose(Index, EEquipmentLoadoutIssue::MissingDefinition);
			UE_LOGFMT(LogEquipment, Warning, "Invalid or unavailable attachment tree for {Slot}", Entry.SlotTag.ToString());
			continue;
		}
		if (const FEquipmentSlotEntry* Existing = Manager.GetSlotList().FindEntry(Entry.SlotTag); Existing && Existing->Instance)
		{
			Manager.UnslotInstanceInternal(Entry.SlotTag, EquipmentTags::RemoveReason_Replaced);
			if (Generation != Loadout.Generation())
			{
				return;
			}
		}

		const bool bSlotted{ Manager.SlotInstanceInternal(Entry.SlotTag, NewInstance) };
		if (Generation != Loadout.Generation())
		{
			return;
		}
		if (bSlotted)
		{
			Slotted.Add({ Index, NewInstance, {} });
		}
		else
		{
			Diagnose(Index, EEquipmentLoadoutIssue::SlotUnavailable);
		}
	}

	for (auto& Item : Slotted)
	{
		const auto& Entry{ Snapshot.Entries[Item.Index] };
		if (Entry.Activation == EEquipmentSnapshotActivation::Equipped
			&& FEquipmentTransitionExecutor::MatchesOccupant(Manager.GetSlotList().FindEntry(Entry.SlotTag), Item.ExpectedInstance))
		{
			Item.RejectReason = Loadout.Equip(Entry.SlotTag, Entry.WieldingPoint, Generation);
			if (Generation != Loadout.Generation())
			{
				return;
			}
		}
	}

	// A later entry or callback can replace a slotted item or displace an earlier equip.
	for (const auto& Item : Slotted)
	{
		const auto& Entry{ Snapshot.Entries[Item.Index] };
		const auto* Live{ Manager.GetSlotList().FindEntry(Entry.SlotTag) };
		if (!FEquipmentTransitionExecutor::MatchesOccupant(Live, Item.ExpectedInstance))
		{
			Diagnose(Item.Index, EEquipmentLoadoutIssue::Replaced);
			continue;
		}

		++Report.Status.AppliedEntries;
		if (Entry.Activation == EEquipmentSnapshotActivation::Equipped
			&& (Item.RejectReason.IsValid() || Live->ActivationState != EEquipmentSlotActivation::Equipped))
		{
			++Report.Status.FailedEquips;
			Diagnose(Item.Index, Item.RejectReason.IsValid() ? EEquipmentLoadoutIssue::EquipRejected
				: EEquipmentLoadoutIssue::EquipInterrupted, INDEX_NONE, Item.RejectReason);
		}
	}
}

const UEquipmentDefinition* FEquipmentLoadoutResolver::ResolveDefinitionByAssetId(
	const FPrimaryAssetId& AssetId,
	const TMap<FPrimaryAssetId, const UEquipmentDefinition*>* PreResolvedDefinitions) const
{
	if (!AssetId.IsValid())
	{
		return nullptr;
	}

	if (PreResolvedDefinitions)
	{
		if (const UEquipmentDefinition* const* Found = PreResolvedDefinitions->Find(AssetId))
		{
			return *Found;
		}
	}

	if (const TObjectPtr<const UEquipmentDefinition>* FoundTest = Loadout.FindTestDefinition(AssetId))
	{
		return FoundTest->Get();
	}

	if (const UAssetManager* AssetManager = UAssetManager::GetIfInitialized())
	{
		return AssetManager->GetPrimaryAssetObject<UEquipmentDefinition>(AssetId);
	}

	return nullptr;
}
