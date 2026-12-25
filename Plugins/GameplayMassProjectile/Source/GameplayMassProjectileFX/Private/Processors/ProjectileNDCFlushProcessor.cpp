#include "Processors/ProjectileNDCFlushProcessor.h"
#include "Containers/ArrayView.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityHandle.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "MassRequirements.h"
#include "Math/IntVector.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "NiagaraCommon.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessContext.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannel_GameplayBurst.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileFragments.h"
#include "ProjectileInterfaces.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "Templates/Casts.h"
#include "Templates/UniquePtr.h"
#include "UObject/Object.h"

UProjectileNDCFlushProcessor::UProjectileNDCFlushProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::NDCFlush;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::DestroyFunnel);
}

void UProjectileNDCFlushProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FProjectileKinematicsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FProjectileLifecycleFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FProjectileFXRoutingSharedFragment>(EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FProjectileNetFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FProjectileFlyingTag>(EMassFragmentPresence::All);
}

void UProjectileNDCFlushProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_NDCFlush);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_NDCFlush);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	UProjectileFXRegistry* FXRegistry = World ? World->GetSubsystem<UProjectileFXRegistry>() : nullptr;
	if (!World || !Subsystem || !FXRegistry)
	{
		return;
	}

	FXRegistry->ResetFrameStats();

	if (Subsystem->IsFXDisabledForWorld())
	{
		Subsystem->GetWorkerBufferPool().ResetFXBuffersAndTrackPeaks();
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	for (TPair<uint16, TArray<FProjectileImpactFXEntry>>& Pair : GroupedImpacts)
	{
		Pair.Value.Reset();
	}
	for (TPair<uint16, TArray<FProjectileBodyFXEntry>>& Pair : GroupedBodies)
	{
		Pair.Value.Reset();
	}
	for (TPair<uint16, TArray<FProjectileTrailFXEntry>>& Pair : GroupedTrails)
	{
		Pair.Value.Reset();
	}

	const bool bGatherOnGT = !Subsystem->DidParallelFXGatherThisFrame();
	UObject* AudioSink = Subsystem->GetImpactAudioSink();

	for (const TUniquePtr<FProjectileWorkerBuffer>& BufferPtr : Subsystem->GetWorkerBufferPool().GetAllBuffers())
	{
		const FProjectileWorkerBuffer& Buffer = *BufferPtr;

		for (const FProjectileImpactFXEntry& Impact : Buffer.ImpactFX)
		{
			if (Impact.ChannelIndex != UProjectileFXRegistry::InvalidChannelIndex)
			{
				GroupedImpacts.FindOrAdd(Impact.ChannelIndex).Add(Impact);
			}

			if (AudioSink)
			{
				IProjectileImpactAudioSink::Execute_OnProjectileImpactAudio(
					AudioSink,
					Impact.Location,
					FVector(Impact.Normal),
					Impact.SurfaceVariant,
					Impact.ImpactCategory,
					Impact.Scale,
					Impact.bAuthoritative);
			}
		}

		if (!bGatherOnGT)
		{
			for (const FProjectileBodyFXEntry& Body : Buffer.BodyFX)
			{
				if (Body.ChannelIndex != UProjectileFXRegistry::InvalidChannelIndex)
				{
					GroupedBodies.FindOrAdd(Body.ChannelIndex).Add(Body);
				}
			}

			for (const FProjectileTrailFXEntry& Trail : Buffer.TrailFX)
			{
				if (Trail.ChannelIndex != UProjectileFXRegistry::InvalidChannelIndex)
				{
					GroupedTrails.FindOrAdd(Trail.ChannelIndex).Add(Trail);
				}
			}
		}
	}

	if (bGatherOnGT)
	{
		EntityQuery.ForEachEntityChunk(Context, [this, Subsystem](FMassExecutionContext& ChunkContext)
		{
			const FProjectileFXRoutingSharedFragment& FXRouting =
				ChunkContext.GetConstSharedFragment<FProjectileFXRoutingSharedFragment>();
			const TConstArrayView<FProjectileKinematicsFragment> KinematicsList =
				ChunkContext.GetFragmentView<FProjectileKinematicsFragment>();
			const TConstArrayView<FProjectileLifecycleFragment> LifecycleList =
				ChunkContext.GetFragmentView<FProjectileLifecycleFragment>();
			const bool bHasNet = ChunkContext.DoesArchetypeHaveFragment<FProjectileNetFragment>();
			const TConstArrayView<FProjectileNetFragment> NetList =
				bHasNet ? ChunkContext.GetFragmentView<FProjectileNetFragment>() : TConstArrayView<FProjectileNetFragment>();

			const bool bWantsBody = (FXRouting.BodyMode == EProjectileBodyMode::NDCParticle)
				&& (FXRouting.BodyChannel != UProjectileFXRegistry::InvalidChannelIndex);
			const bool bWantsTrail = (FXRouting.TrailChannel != UProjectileFXRegistry::InvalidChannelIndex)
				&& (FXRouting.TrailPointsPerFrameMax > 0);

			if (!bWantsBody && !bWantsTrail)
			{
				return;
			}

			TArray<FProjectileBodyFXEntry>* BodyDest = bWantsBody ? &GroupedBodies.FindOrAdd(FXRouting.BodyChannel) : nullptr;
			TArray<FProjectileTrailFXEntry>* TrailDest = bWantsTrail ? &GroupedTrails.FindOrAdd(FXRouting.TrailChannel) : nullptr;

			for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				const FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
				const FProjectileLifecycleFragment& Lifecycle = LifecycleList[EntityIt];
				const FProjectileNetFragment* NetFrag = bHasNet ? &NetList[EntityIt] : nullptr;
				const FMassEntityHandle Entity = ChunkContext.GetEntity(EntityIt);

				Subsystem->GatherFlightFX(FXRouting, Entity, Kinematics, Lifecycle, NetFrag, BodyDest, TrailDest);
			}
		});
	}

	constexpr bool bVisibleToGame = true;
	constexpr bool bVisibleToCPU = true;
	constexpr bool bVisibleToGPU = true;

	// Batch GameplayBurst impacts by world-aligned grid cell.
	for (const TPair<uint16, TArray<FProjectileImpactFXEntry>>& Pair : GroupedImpacts)
	{
		const TArray<FProjectileImpactFXEntry>& Entries = Pair.Value;
		if (Entries.IsEmpty())
		{
			continue;
		}

		FProjectileRegisteredNDCChannel* ChannelRec = FXRegistry->GetMutableChannel(Pair.Key);
		const UNiagaraDataChannelAsset* Asset = ChannelRec ? ChannelRec->ChannelAsset.Get() : nullptr;
		const UNiagaraDataChannel* DataChannel = Asset ? Asset->Get() : nullptr;
		if (!ChannelRec || !DataChannel)
		{
			continue;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_NDCFlush_ImpactChannel);

		const int32 TotalCount = Entries.Num();
		const int32 CappedCount = (ChannelRec->MaxEntriesPerFrame > 0)
			? FMath::Min(TotalCount, ChannelRec->MaxEntriesPerFrame)
			: TotalCount;
		const int32 DroppedCount = TotalCount - CappedCount;

		if (DroppedCount > 0)
		{
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCDropped, DroppedCount);
		}
		if (CappedCount <= 0)
		{
			FXRegistry->RecordChannelFlushStats(Pair.Key, 0, 0, DroppedCount);
			continue;
		}

		int32 WriteCalls = 0;
		int32 WrittenCount = 0;

		auto WriteBatch = [&](FNDCAccessContextInst& AccessContext, int32 Count, const int32* Indices)
		{
			FNDCScopedWriter<FProjectileImpactNDCWriter> Writer{ChannelRec->ImpactWriter};
			if (!Writer->BeginWrite(World, DataChannel, AccessContext, Count, bVisibleToGame, bVisibleToCPU, bVisibleToGPU))
			{
				return;
			}
			++WriteCalls;
			for (int32 Index{0}; Index < Count; ++Index)
			{
				const FProjectileImpactFXEntry& Entry{Entries[Indices ? Indices[Index] : Index]};
				Writer->WriteLocation(Index, Entry.Location);
				Writer->WriteNormal(Index, FVector(Entry.Normal));
				Writer->WriteSurfaceVariant(Index, static_cast<int32>(Entry.SurfaceVariant));
				Writer->WriteScale(Index, static_cast<double>(Entry.Scale));
				Writer->WritebAuthoritative(Index, FNiagaraBool(Entry.bAuthoritative));
			}
			WrittenCount += Count;
		};

		auto MakeLocationAccessContext = [DataChannel](const FVector& Location) -> FNDCAccessContextInst
		{
			FNDCAccessContextInst AccessContext{DataChannel->GetAccessContextType()};
			if (auto* Context{AccessContext.Get<FNDCAccessContext>()})
			{
				Context->Location = Location;
				Context->bOverrideLocation = true;
			}
			else if (auto* LegacyContext{AccessContext.Get<FNDCAccessContextLegacy>()})
			{
				LegacyContext->Location = Location;
				LegacyContext->bOverrideLocation = true;
			}
			return AccessContext;
		};

		const auto* GameplayBurst{Cast<UNiagaraDataChannel_GameplayBurst>(DataChannel)};
		if (!GameplayBurst)
		{
			FNDCAccessContextInst AccessContext{DataChannel->GetAccessContextType()};
			WriteBatch(AccessContext, CappedCount, nullptr);
		}
		else if (const FVector CellSize{GameplayBurst->GetGridCellSize()}; CellSize.GetMin() > 0.0)
		{
			// Match UNiagaraDataChannelHandler_GameplayBurst::GenerateKey cell bucketing.
			const FVector InvCellSize{CellSize.Reciprocal()};
			const FVector HalfCellSize{CellSize * 0.5};
			TMap<FInt64Vector, TArray<int32>> Buckets{};
			for (int32 Index{0}; Index < CappedCount; ++Index)
			{
				const FVector& Loc{Entries[Index].Location};
				const FInt64Vector Key{
					FMath::FloorToInt64(Loc.X * InvCellSize.X),
					FMath::FloorToInt64(Loc.Y * InvCellSize.Y),
					FMath::FloorToInt64(Loc.Z * InvCellSize.Z)};
				Buckets.FindOrAdd(Key).Add(Index);
			}
			for (const auto& Bucket : Buckets)
			{
				const FVector Center{FVector(Bucket.Key) * CellSize + HalfCellSize};
				FNDCAccessContextInst AccessContext{MakeLocationAccessContext(Center)};
				WriteBatch(AccessContext, Bucket.Value.Num(), Bucket.Value.GetData());
			}
		}

		if (WrittenCount > 0)
		{
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCWritten, WrittenCount);
		}
		FXRegistry->RecordChannelFlushStats(Pair.Key, WriteCalls, WrittenCount, DroppedCount);
	}

	// Flush Trail NDC channels (Global).
	for (const TPair<uint16, TArray<FProjectileTrailFXEntry>>& Pair : GroupedTrails)
	{
		const TArray<FProjectileTrailFXEntry>& Entries = Pair.Value;
		if (Entries.IsEmpty())
		{
			continue;
		}

		FProjectileRegisteredNDCChannel* ChannelRec = FXRegistry->GetMutableChannel(Pair.Key);
		const UNiagaraDataChannelAsset* Asset = ChannelRec ? ChannelRec->ChannelAsset.Get() : nullptr;
		const UNiagaraDataChannel* DataChannel = Asset ? Asset->Get() : nullptr;
		if (!ChannelRec || !DataChannel)
		{
			continue;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_NDCFlush_TrailChannel);

		const int32 TotalCount = Entries.Num();
		const int32 CappedCount = (ChannelRec->MaxEntriesPerFrame > 0)
			? FMath::Min(TotalCount, ChannelRec->MaxEntriesPerFrame)
			: TotalCount;
		const int32 DroppedCount = TotalCount - CappedCount;

		if (DroppedCount > 0)
		{
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCDropped, DroppedCount);
		}
		if (CappedCount <= 0)
		{
			FXRegistry->RecordChannelFlushStats(Pair.Key, 0, 0, DroppedCount);
			continue;
		}

		int32 WriteCalls = 0;
		int32 WrittenCount = 0;

		FNDCAccessContextInst AccessContext{DataChannel->GetAccessContextType()};
		FNDCScopedWriter<FProjectileTrailNDCWriter> ScopedWriter(ChannelRec->TrailWriter);
		if (ScopedWriter->BeginWrite(World, DataChannel, AccessContext, CappedCount, bVisibleToGame, bVisibleToCPU, bVisibleToGPU))
		{
			++WriteCalls;
			for (int32 i = 0; i < CappedCount; ++i)
			{
				const FProjectileTrailFXEntry& E = Entries[i];
				ScopedWriter->WriteLocation(i, E.Location);
				ScopedWriter->WritePrevLocation(i, E.PreviousLocation);
				ScopedWriter->WriteTrailId(i, static_cast<int32>(E.TrailId));
				ScopedWriter->WriteAge(i, static_cast<double>(E.Age));
			}
			FXRegistry->EnsureGlobalSystem(Pair.Key);
			WrittenCount = CappedCount;
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCWritten, WrittenCount);
		}

		FXRegistry->RecordChannelFlushStats(Pair.Key, WriteCalls, WrittenCount, DroppedCount);
	}

	// Flush Body NDC channels (small emissive bodies, Global or point-located).
	for (const TPair<uint16, TArray<FProjectileBodyFXEntry>>& Pair : GroupedBodies)
	{
		const TArray<FProjectileBodyFXEntry>& Entries = Pair.Value;
		if (Entries.IsEmpty())
		{
			continue;
		}

		FProjectileRegisteredNDCChannel* ChannelRec = FXRegistry->GetMutableChannel(Pair.Key);
		const UNiagaraDataChannelAsset* Asset = ChannelRec ? ChannelRec->ChannelAsset.Get() : nullptr;
		const UNiagaraDataChannel* DataChannel = Asset ? Asset->Get() : nullptr;
		if (!ChannelRec || !DataChannel)
		{
			continue;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_NDCFlush_BodyChannel);

		const int32 TotalCount = Entries.Num();
		const int32 CappedCount = (ChannelRec->MaxEntriesPerFrame > 0)
			? FMath::Min(TotalCount, ChannelRec->MaxEntriesPerFrame)
			: TotalCount;
		const int32 DroppedCount = TotalCount - CappedCount;

		if (DroppedCount > 0)
		{
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCDropped, DroppedCount);
		}
		if (CappedCount <= 0)
		{
			FXRegistry->RecordChannelFlushStats(Pair.Key, 0, 0, DroppedCount);
			continue;
		}

		int32 WriteCalls = 0;
		int32 WrittenCount = 0;

		FNDCAccessContextInst AccessContext{DataChannel->GetAccessContextType()};
		FNDCScopedWriter<FProjectileBodyNDCWriter> ScopedWriter(ChannelRec->BodyWriter);
		if (ScopedWriter->BeginWrite(World, DataChannel, AccessContext, CappedCount, bVisibleToGame, bVisibleToCPU, bVisibleToGPU))
		{
			++WriteCalls;
			for (int32 i = 0; i < CappedCount; ++i)
			{
				const FProjectileBodyFXEntry& E = Entries[i];
				ScopedWriter->WriteLocation(i, E.Location);
				ScopedWriter->WritePrevLocation(i, E.PreviousLocation);
				ScopedWriter->WriteVelocity(i, FVector(E.Velocity));
				ScopedWriter->WriteScale(i, static_cast<double>(E.Scale));
			}
			FXRegistry->EnsureGlobalSystem(Pair.Key);
			WrittenCount = CappedCount;
			INC_DWORD_STAT_BY(STAT_MassProjectile_NDCWritten, WrittenCount);
		}

		FXRegistry->RecordChannelFlushStats(Pair.Key, WriteCalls, WrittenCount, DroppedCount);
	}

	FXRegistry->SetLastNDCFlushMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
	Subsystem->GetWorkerBufferPool().ResetFXBuffersAndTrackPeaks();
}
