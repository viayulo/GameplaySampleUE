#include "Processors/ProjectileISMSyncProcessor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/CriticalSection.h"
#include "InstancedStaticMesh/InstanceAttributeTracker.h"
#include "Mass/EntityHandle.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "MassRequirements.h"
#include "Materials/MaterialInterface.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileFXFragments.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"

namespace UE::MassProjectileFX::Private
{
	struct FISMTransformGatherItem
	{
		FMassEntityHandle Entity{};
		const FProjectileFXAssetConfigSharedFragment* AssetConfig{nullptr};
		FTransform CurrTransform{FTransform::Identity};
		FTransform PrevTransform{FTransform::Identity};
	};
}

UProjectileISMSyncProcessor::UProjectileISMSyncProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::ISMSync;
	ExecutionOrder.ExecuteAfter.Add(UE::MassProjectile::ProcessorGroups::AttachmentSync);
}

void UProjectileISMSyncProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FProjectileKinematicsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FProjectileLifecycleFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FProjectileFXRoutingSharedFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FProjectileFXAssetConfigSharedFragment>(EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FProjectileAttachmentFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FProjectileNetFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FProjectileStuckTag>(EMassFragmentPresence::Optional);
}

void UProjectileISMSyncProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_ISMSync);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_ISMSync);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	UProjectileFXRegistry* FXRegistry = World ? World->GetSubsystem<UProjectileFXRegistry>() : nullptr;
	if (!World || !Subsystem || !FXRegistry || Subsystem->IsFXDisabledForWorld())
	{
		return;
	}

	const float FrameDt = FMath::Min(Context.GetDeltaTimeSeconds(), 0.1f);

	FCriticalSection GatherMutex;
	TArray<UE::MassProjectileFX::Private::FISMTransformGatherItem> GatheredItems;

	EntityQuery.ParallelForEachEntityChunk(Context, [FrameDt, &GatherMutex, &GatheredItems](FMassExecutionContext& ChunkContext)
	{
		const FProjectileFXRoutingSharedFragment& FXRouting =
			ChunkContext.GetConstSharedFragment<FProjectileFXRoutingSharedFragment>();
		const FProjectileFXAssetConfigSharedFragment& FXAssetConfig =
			ChunkContext.GetConstSharedFragment<FProjectileFXAssetConfigSharedFragment>();

		const bool bIsStuck = ChunkContext.DoesArchetypeHaveTag<FProjectileStuckTag>();
		const bool bNeedsISM = (FXRouting.BodyMode == EProjectileBodyMode::ISM) || bIsStuck;
		if (!bNeedsISM || FXAssetConfig.BodyMesh.IsNull())
		{
			return;
		}

		const TConstArrayView<FProjectileKinematicsFragment> KinematicsList =
			ChunkContext.GetFragmentView<FProjectileKinematicsFragment>();
		const TConstArrayView<FProjectileLifecycleFragment> LifecycleList =
			ChunkContext.GetFragmentView<FProjectileLifecycleFragment>();

		const bool bHasAttachment = bIsStuck && ChunkContext.DoesArchetypeHaveFragment<FProjectileAttachmentFragment>();
		const TConstArrayView<FProjectileAttachmentFragment> AttachmentList =
			bHasAttachment ? ChunkContext.GetFragmentView<FProjectileAttachmentFragment>() : TConstArrayView<FProjectileAttachmentFragment>();
		const bool bHasNet = ChunkContext.DoesArchetypeHaveFragment<FProjectileNetFragment>();
		const TConstArrayView<FProjectileNetFragment> NetList =
			bHasNet ? ChunkContext.GetFragmentView<FProjectileNetFragment>() : TConstArrayView<FProjectileNetFragment>();

		TArray<UE::MassProjectileFX::Private::FISMTransformGatherItem> LocalItems;
		LocalItems.Reserve(ChunkContext.GetNumEntities());

		const FVector Scale(FXAssetConfig.MeshScale);

		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FProjectileKinematicsFragment& Kinematics = KinematicsList[EntityIt];
			const FProjectileLifecycleFragment& Lifecycle = LifecycleList[EntityIt];
			const FProjectileNetFragment* NetFrag = bHasNet ? &NetList[EntityIt] : nullptr;
			const FMassEntityHandle Entity = ChunkContext.GetEntity(EntityIt);

			FQuat CurrRot = FQuat::Identity;
			FQuat PrevRot = FQuat::Identity;

			if (bHasAttachment)
			{
				const FProjectileAttachmentFragment& Attach = AttachmentList[EntityIt];
				CurrRot = FQuat(Attach.WorldRot);
				PrevRot = FQuat(Attach.PrevWorldRot);
			}
			else
			{
				const FVector Vel(Kinematics.Velocity);
				const FQuat BaseRot = (!Vel.IsNearlyZero()) ? Vel.ToOrientationQuat() : FQuat::Identity;

				switch (FXAssetConfig.OrientationMode)
				{
				case EProjectileOrientationMode::Velocity:
					CurrRot = BaseRot;
					PrevRot = BaseRot;
					break;

				case EProjectileOrientationMode::Fixed:
					CurrRot = FQuat::Identity;
					PrevRot = FQuat::Identity;
					break;

				case EProjectileOrientationMode::RandomSpin:
					{
						constexpr float SpinRateRadPerSec = 12.0f;
						const float SpinPhase = static_cast<float>((Entity.Index % 360)) * (UE_PI / 180.0f);
						const float CurrRoll = SpinPhase + Lifecycle.Age * SpinRateRadPerSec;
						const float PrevRoll = SpinPhase + FMath::Max(0.0f, Lifecycle.Age - FrameDt) * SpinRateRadPerSec;
						CurrRot = BaseRot * FQuat(FVector::ForwardVector, CurrRoll);
						PrevRot = BaseRot * FQuat(FVector::ForwardVector, PrevRoll);
					}
					break;
				}
			}

			const FVector RenderOffset = (!bHasAttachment && NetFrag) ? FVector(NetFrag->VisualOffset) : FVector::ZeroVector;
			UE::MassProjectileFX::Private::FISMTransformGatherItem& Item = LocalItems.AddDefaulted_GetRef();
			Item.Entity = Entity;
			Item.AssetConfig = &FXAssetConfig;
			Item.CurrTransform = FTransform(CurrRot, Kinematics.Location + RenderOffset, Scale);
			const FVector PreviousOffset{(!bHasAttachment && NetFrag) ? FVector(NetFrag->PreviousVisualOffset) : FVector::ZeroVector};
			Item.PrevTransform = FTransform(PrevRot, Kinematics.PreviousLocation + PreviousOffset, Scale);
		}

		if (!LocalItems.IsEmpty())
		{
			FScopeLock Lock(&GatherMutex);
			GatheredItems.Append(MoveTemp(LocalItems));
		}
	});

	if (GatheredItems.IsEmpty())
	{
		return;
	}

	struct FResolvedPoolInfo
	{
		FProjectileISMPoolKey Key;
		UInstancedStaticMeshComponent* ISM{nullptr};
	};

	TMap<const FProjectileFXAssetConfigSharedFragment*, FResolvedPoolInfo> ResolvedPools;
	TSet<UInstancedStaticMeshComponent*> DirtyComponents;

	for (const UE::MassProjectileFX::Private::FISMTransformGatherItem& Item : GatheredItems)
	{
		FResolvedPoolInfo* PoolInfo = ResolvedPools.Find(Item.AssetConfig);
		if (!PoolInfo)
		{
			PoolInfo = &ResolvedPools.Add(Item.AssetConfig);
			UStaticMesh* Mesh = Item.AssetConfig->BodyMesh.Get();
			if (!Mesh && !Item.AssetConfig->BodyMesh.IsNull())
			{
				Mesh = Item.AssetConfig->BodyMesh.LoadSynchronous();
			}

			if (Mesh)
			{
				TArray<UMaterialInterface*> ResolvedMaterials;
				ResolvedMaterials.Reserve(Item.AssetConfig->MaterialOverrides.Num());
				PoolInfo->Key.MeshKey = TObjectKey<UStaticMesh>(Mesh);
				PoolInfo->Key.MaterialKeys.Reserve(Item.AssetConfig->MaterialOverrides.Num());

				for (const TSoftObjectPtr<UMaterialInterface>& MatRef : Item.AssetConfig->MaterialOverrides)
				{
					UMaterialInterface* Mat = MatRef.Get();
					if (!Mat && !MatRef.IsNull())
					{
						Mat = MatRef.LoadSynchronous();
					}
					ResolvedMaterials.Add(Mat);
					PoolInfo->Key.MaterialKeys.Add(TObjectKey<UMaterialInterface>(Mat));
				}

				PoolInfo->ISM = FXRegistry->GetOrCreateISMComponent(Mesh, ResolvedMaterials, PoolInfo->Key);
			}
		}

		UInstancedStaticMeshComponent* ISM = PoolInfo->ISM;
		if (!ISM)
		{
			continue;
		}

		FProjectileISMPoolKey ExistingKey;
		FPrimitiveInstanceId InstanceId;
		if (FXRegistry->FindISMInstance(Item.Entity, ExistingKey, InstanceId))
		{
			ISM->UpdateInstanceTransformById(InstanceId, Item.CurrTransform, true, false);
			ISM->SetPreviousTransformById(InstanceId, Item.PrevTransform, true);
		}
		else
		{
			const FPrimitiveInstanceId NewId = ISM->AddInstanceById(Item.CurrTransform, true);
			ISM->SetPreviousTransformById(NewId, Item.PrevTransform, true);
			FXRegistry->RegisterISMInstance(Item.Entity, PoolInfo->Key, NewId);
		}

		DirtyComponents.Add(ISM);
	}

	for (UInstancedStaticMeshComponent* DirtyISM : DirtyComponents)
	{
		if (IsValid(DirtyISM))
		{
			DirtyISM->MarkRenderStateDirty();
		}
	}
}
