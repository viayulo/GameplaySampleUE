#include "Processors/ProjectileFrameSnapshotProcessor.h"
#include "Components/SceneComponent.h"
#include "Containers/ArrayView.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "MassRequirements.h"
#include "Math/UnrealMathUtility.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "UObject/NameTypes.h"

UProjectileFrameSnapshotProcessor::UProjectileFrameSnapshotProcessor()
	: GuidanceTargetQuery(*this)
	, DebugDrawQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::Snapshot;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::Commands);
}

void UProjectileFrameSnapshotProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	GuidanceTargetQuery.AddRequirement<FProjectileGuidanceStateFragment>(EMassFragmentAccess::ReadWrite);
	GuidanceTargetQuery.AddRequirement<FProjectileGuidanceTargetRefFragment>(EMassFragmentAccess::ReadOnly);
	GuidanceTargetQuery.AddConstSharedRequirement<FProjectileGuidanceConfigSharedFragment>(EMassFragmentPresence::All);
	GuidanceTargetQuery.AddTagRequirement<FProjectileFlyingTag>(EMassFragmentPresence::All);

	DebugDrawQuery.AddRequirement<FProjectileKinematicsFragment>(EMassFragmentAccess::ReadOnly);
	DebugDrawQuery.AddTagRequirement<FProjectileFlyingTag>(EMassFragmentPresence::All);
	DebugDrawQuery.AddTagRequirement<FProjectilePredictedTag>(EMassFragmentPresence::Optional);
	DebugDrawQuery.AddTagRequirement<FProjectileAuthoritativeTag>(EMassFragmentPresence::Optional);
}

void UProjectileFrameSnapshotProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_Snapshot);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Snapshot);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	GuidanceTargetQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& ChunkContext)
	{
		const FProjectileGuidanceConfigSharedFragment& GuidanceConfig =
			ChunkContext.GetConstSharedFragment<FProjectileGuidanceConfigSharedFragment>();
		const TArrayView<FProjectileGuidanceStateFragment> StateList =
			ChunkContext.GetMutableFragmentView<FProjectileGuidanceStateFragment>();
		const TConstArrayView<FProjectileGuidanceTargetRefFragment> RefList =
			ChunkContext.GetFragmentView<FProjectileGuidanceTargetRefFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FProjectileGuidanceStateFragment& State = StateList[EntityIt];
			if (State.Mode != EProjectileGuidanceMode::TargetComponent)
			{
				continue;
			}

			const FProjectileGuidanceTargetRefFragment& TargetRef = RefList[EntityIt];
			if (const USceneComponent* Comp = TargetRef.TargetComponent.Get())
			{
				const FVector NewLocation = (TargetRef.TargetSocketName != NAME_None)
					? Comp->GetSocketLocation(TargetRef.TargetSocketName)
					: Comp->GetComponentLocation();

				State.PrevTargetLocation = State.bHasValidTargetLocation ? State.TargetLocation : NewLocation;
				State.bHasPrevTargetLocation = State.bHasValidTargetLocation;
				State.TargetLocation = NewLocation;
				State.bHasValidTargetLocation = true;
			}
			else
			{
				if (GuidanceConfig.LockLossPolicy == EProjectileLockLossPolicy::HoldLastLocation
					&& State.bHasValidTargetLocation)
				{
					State.Mode = EProjectileGuidanceMode::WorldLocation;
					State.PrevTargetLocation = State.TargetLocation;
					State.bHasPrevTargetLocation = false;
				}
				else
				{
					State.Mode = EProjectileGuidanceMode::None;
					State.bHasValidTargetLocation = false;
					State.bHasPrevTargetLocation = false;
				}
			}
		}
	});

	const float FrameDt = FMath::Min(Context.GetDeltaTimeSeconds(), 0.1f);
	Subsystem->PublishGuidanceChannelSnapshot(FrameDt);
	Subsystem->SnapshotCameraLocations(World);
	Subsystem->PublishLagCompSnapshot();

#if ENABLE_DRAW_DEBUG
	if (UE::MassProjectile::GetDebugDrawMode() > 0)
	{
		DebugDrawQuery.ForEachEntityChunk(Context, [World](FMassExecutionContext& ChunkContext)
		{
			const TConstArrayView<FProjectileKinematicsFragment> KinematicsList =
				ChunkContext.GetFragmentView<FProjectileKinematicsFragment>();
			const bool bPredicted = ChunkContext.DoesArchetypeHaveTag<FProjectilePredictedTag>();
			const bool bAuthoritative = ChunkContext.DoesArchetypeHaveTag<FProjectileAuthoritativeTag>();
			const FColor LineColor = bAuthoritative ? FColor::Green : (bPredicted ? FColor::Yellow : FColor::Orange);

			for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				const FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
				DrawDebugLine(World, Kinematics.PreviousLocation, Kinematics.Location, LineColor, false, 0.05f, 0, 1.0f);
			}
		});
	}
#endif

	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
