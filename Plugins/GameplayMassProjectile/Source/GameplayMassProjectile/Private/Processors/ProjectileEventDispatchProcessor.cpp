#include "Processors/ProjectileEventDispatchProcessor.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "MassEntityManager.h"
#include "Mass/EntityHandle.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileContextPool.h"
#include "ProjectileInterfaces.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

UProjectileEventDispatchProcessor::UProjectileEventDispatchProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::EventDispatch;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::Detonation);
}

void UProjectileEventDispatchProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileEventDispatchProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_EventDispatch);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_EventDispatch);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	TArray<FProjectilePendingImpactEntry>& PendingEntries = Subsystem->GetMutablePendingImpactEvents();
	TArray<FProjectilePendingDetonationEntry>& PendingDetEntries = Subsystem->GetMutablePendingDetonationEvents();
	if (PendingEntries.IsEmpty() && PendingDetEntries.IsEmpty())
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	// Snapshot source and payload before the destroy processor releases the flight context.
	// A terminal hit (or expiry) and its detonation can both occur in this dispatch.
	TSet<FMassEntityHandle> CreatedAreas;
	const auto TryCreateArea = [&](FMassEntityHandle Entity, const FProjectileContextSlot& Slot,
		const FVector& Origin, bool FProjectileAreaConfigSharedFragment::* Trigger)
	{
		if (!Subsystem->IsAuthoritativeWorld() || !EntityManager.IsEntityActive(Entity) || CreatedAreas.Contains(Entity)) return;
		const auto* Config{ EntityManager.GetConstSharedFragmentDataPtr<FProjectileAreaConfigSharedFragment>(Entity) };
		if (!Config || !(Config->*Trigger)) return;
		FProjectileLaunchRequest Source;
		Source.Origin = Origin;
		Source.Instigator = Slot.Instigator;
		Source.SourceObject = Slot.SourceObject;
		Source.NetworkSourceObject = Slot.NetworkSourceObject;
		Source.Launcher = Slot.Launcher;
		Source.ActorsToIgnore = Slot.ActorsToIgnore;
		Source.CustomPayload = Slot.CustomPayload;
		Source.GroupTag = Slot.GroupTag;
		if (AProjectileAreaEffect::Create(*World, Source, *Config, Entity)) CreatedAreas.Add(Entity);
	};

	if (!PendingEntries.IsEmpty())
	{
		DispatchEntries.Reset();
		Swap(DispatchEntries, PendingEntries);

		DispatchEvents.Reset(DispatchEntries.Num());
		DispatchLaunchers.Reset(DispatchEntries.Num());
		for (FProjectilePendingImpactEntry& Entry : DispatchEntries)
		{
			TWeakObjectPtr<UProjectileLauncherComponent> LauncherPtr;
			if (Entry.ContextHandle != FProjectileContextPool::InvalidHandle)
			{
				if (const FProjectileContextSlot* Slot = Subsystem->ResolveContext(Entry.ContextHandle))
				{
					Entry.Event.Instigator = Slot->Instigator;
					Entry.Event.SourceObject = Slot->SourceObject;
					Entry.Event.NetworkSourceObject = Slot->NetworkSourceObject;
					Entry.Event.CustomPayload = Slot->CustomPayload.IsValid() ? &Slot->CustomPayload : nullptr;
					LauncherPtr = Slot->Launcher;
					const auto& Impact{ Entry.Event };
					if (Impact.bAuthoritative && !Impact.bPredicted)
					{
						if (Impact.ImpactType == EProjectileImpactType::TerminalHit)
						{
							// Bias away from the surface so cover checks start outside the collider.
							TryCreateArea(Impact.Handle.Entity, *Slot, Impact.Hit.ImpactPoint + Impact.Hit.ImpactNormal * 2.0,
								&FProjectileAreaConfigSharedFragment::bOnTerminalImpact);
						}
						else if (Impact.ImpactType == EProjectileImpactType::Expired)
						{
							TryCreateArea(Impact.Handle.Entity, *Slot, Impact.Hit.Location, &FProjectileAreaConfigSharedFragment::bOnExpiry);
						}
					}
				}
			}
			DispatchEvents.Add(Entry.Event);
			DispatchLaunchers.Add(LauncherPtr);
		}

		Subsystem->DispatchImpacts(DispatchEvents, DispatchLaunchers);

		DispatchEntries.Reset();
		DispatchEvents.Reset();
		DispatchLaunchers.Reset();
	}

	if (!PendingDetEntries.IsEmpty())
	{
		DispatchDetonationEntries.Reset();
		Swap(DispatchDetonationEntries, PendingDetEntries);

		DispatchDetonationEvents.Reset(DispatchDetonationEntries.Num());
		DispatchDetonationLaunchers.Reset(DispatchDetonationEntries.Num());
		for (FProjectilePendingDetonationEntry& Entry : DispatchDetonationEntries)
		{
			TWeakObjectPtr<UProjectileLauncherComponent> LauncherPtr;
			if (Entry.ContextHandle != FProjectileContextPool::InvalidHandle)
			{
				if (const FProjectileContextSlot* Slot = Subsystem->ResolveContext(Entry.ContextHandle))
				{
					Entry.Event.Instigator = Slot->Instigator;
					Entry.Event.SourceObject = Slot->SourceObject;
					Entry.Event.NetworkSourceObject = Slot->NetworkSourceObject;
					Entry.Event.CustomPayload = Slot->CustomPayload.IsValid() ? &Slot->CustomPayload : nullptr;
					LauncherPtr = Slot->Launcher;
					if (Entry.Event.bAuthoritative && !Entry.Event.bPredicted)
					{
						TryCreateArea(Entry.Event.Handle.Entity, *Slot, Entry.Event.Origin, &FProjectileAreaConfigSharedFragment::bOnDetonation);
					}
				}
			}
			DispatchDetonationEvents.Add(MoveTemp(Entry.Event));
			DispatchDetonationLaunchers.Add(LauncherPtr);
		}

		for (int32 EventIdx = 0; EventIdx < DispatchDetonationEvents.Num(); ++EventIdx)
		{
			const FProjectileDetonationEvent& Event = DispatchDetonationEvents[EventIdx];
			if (UObject* SourceObj = Event.SourceObject.Get())
			{
				if (SourceObj->Implements<UProjectileImpactListener>())
				{
					if (IProjectileImpactListener* NativeListener = Cast<IProjectileImpactListener>(SourceObj))
					{
						NativeListener->OnProjectileDetonationNative(Event);
					}
					else
					{
						IProjectileImpactListener::Execute_OnProjectileDetonation(SourceObj, FProjectileDetonationEventBP::FromNative(Event));
					}
				}
			}
			if (UProjectileLauncherComponent* LauncherComp = DispatchDetonationLaunchers[EventIdx].Get())
			{
				LauncherComp->NotifyProjectileDetonation(Event);
			}
		}

		if (Subsystem->OnProjectileDetonationsBatch.IsBound())
		{
			Subsystem->OnProjectileDetonationsBatch.Broadcast(TConstArrayView<FProjectileDetonationEvent>(DispatchDetonationEvents));
		}

		const bool bHasNativeDetSingle = Subsystem->OnAnyProjectileDetonationNative.IsBound();
		const bool bHasDetBlueprint = Subsystem->OnAnyProjectileDetonation.IsBound();
		if (bHasNativeDetSingle || bHasDetBlueprint)
		{
			for (const FProjectileDetonationEvent& Event : DispatchDetonationEvents)
			{
				if (bHasNativeDetSingle)
				{
					Subsystem->OnAnyProjectileDetonationNative.Broadcast(Event);
				}
				if (bHasDetBlueprint)
				{
					Subsystem->OnAnyProjectileDetonation.Broadcast(FProjectileDetonationEventBP::FromNative(Event));
				}
			}
		}

		DispatchDetonationEntries.Reset();
		DispatchDetonationEvents.Reset();
		DispatchDetonationLaunchers.Reset();
	}

	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
