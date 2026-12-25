#include "Processors/ProjectileCommandProcessor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/MpscQueue.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassProcessingTypes.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProjectileCommands.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "UObject/NameTypes.h"

UProjectileCommandProcessor::UProjectileCommandProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	QueryBasedPruning = EMassQueryBasedPruning::Never;
	ExecutionOrder.ExecuteInGroup = UE::MassProjectile::ProcessorGroups::Commands;
}

void UProjectileCommandProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
}

void UProjectileCommandProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_Commands);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Commands);

	UWorld* World = Context.GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const double StartTimeSeconds = FPlatformTime::Seconds();

	TMpscQueue<FProjectileCommand>& Queue = Subsystem->GetMutableCommandQueue();
	TArray<FProjectileDetonationRequest>& PendingDetonations = Subsystem->GetMutablePendingDetonationRequests();
	TArray<FMassEntityHandle>& PendingDestroys = Subsystem->GetMutablePendingDestroyEntities();
	const TMap<const UScriptStruct*, FProjectileCommandHandler>& CustomHandlers = Subsystem->GetCustomCommandHandlers();

	while (TOptional<FProjectileCommand> OptCmd = Queue.Dequeue())
	{
		const FProjectileCommand& Cmd = OptCmd.GetValue();

		// Handle authoritative terminal reconciliation BEFORE IsEntityActive checks because predicted/cosmetic
		// entities may already have terminated locally and still require FX dedupe / late impact FX spawning.
		if (const FProjectileCmd_TerminalCorrection* TermCorrection = Cmd.Payload.GetPtr<FProjectileCmd_TerminalCorrection>())
		{
			const FProjectileNetTerminalEvent& Term = TermCorrection->Event;
			FMassEntityHandle LocalEntity;
			if (!Subsystem->ResolveTerminal(Term, LocalEntity)) continue;
			const FVector TermLoc(Term.Location);
			const FVector TermNormal = FVector(Term.Normal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);

			float CueDedupeDist = 50.0f;
			FProjectileFXRoutingSharedFragment FXRouting;
			bool bHasFXRouting = false;

			if (LocalEntity.IsSet() && EntityManager.IsEntityActive(LocalEntity))
			{
				EntityManager.GetFragmentDataChecked<FProjectileLifecycleFragment>(LocalEntity).bSkipFlight = true;
				if (const FProjectileNetConfigSharedFragment* NetConfig =
					EntityManager.GetConstSharedFragmentDataPtr<FProjectileNetConfigSharedFragment>(LocalEntity))
				{
					CueDedupeDist = NetConfig->CueDedupeDistanceCm;
				}
				if (const FProjectileFXRoutingSharedFragment* EntityFX =
					EntityManager.GetConstSharedFragmentDataPtr<FProjectileFXRoutingSharedFragment>(LocalEntity))
				{
					FXRouting = *EntityFX;
					bHasFXRouting = true;
				}

				if (FProjectileKinematicsFragment* Kinematics = EntityManager.GetFragmentDataPtr<FProjectileKinematicsFragment>(LocalEntity))
				{
					Kinematics->Location = TermLoc;
					Kinematics->PreviousLocation = TermLoc;
				}
				if (FProjectileNetFragment* NetFrag = EntityManager.GetFragmentDataPtr<FProjectileNetFragment>(LocalEntity))
				{
					NetFrag->VisualOffset = FVector3f::ZeroVector;
					NetFrag->VisualBlendRemaining = 0.0f;
				}

				if (Term.EventType == EProjectileImpactType::Stuck)
				{
					AActor* HostActor = Term.AttachedActor.Get();
					UPrimitiveComponent* HostPrim{nullptr};
					if (HostActor && Term.AttachedComponentName.IsNone())
					{
						HostPrim = Cast<UPrimitiveComponent>(HostActor->GetRootComponent());
					}
					else if (HostActor)
					{
						TInlineComponentArray<UPrimitiveComponent*> Components{HostActor};
						for (UPrimitiveComponent* Component : Components)
						{
							if (IsValid(Component) && Component->GetFName() == Term.AttachedComponentName)
							{
								HostPrim = Component;
								break;
							}
						}
					}
					FProjectileAttachmentFragment* Attach = EntityManager.GetFragmentDataPtr<FProjectileAttachmentFragment>(LocalEntity);
					if (IsValid(HostPrim) && Attach != nullptr)
					{
						const FTransform HostTransform = (Term.BoneName != NAME_None)
							? HostPrim->GetSocketTransform(Term.BoneName, RTS_World)
							: HostPrim->GetComponentTransform();
						Attach->AttachedComp = HostPrim;
						Attach->BoneName = Term.BoneName;
						Attach->RelativeLoc = FVector3f(Term.RelativeLoc);
						const FQuat StickyWorldRot = (-TermNormal).ToOrientationQuat();
						Attach->RelativeRot = FQuat4f(HostTransform.GetRotation().Inverse() * StickyWorldRot);
						Attach->WorldRot = FQuat4f(StickyWorldRot);
						Attach->PrevWorldRot = Attach->WorldRot;
						Attach->StuckAge = 0.0f;
						Attach->LastHostVelocity = FVector3f::ZeroVector;
						Attach->LastWorldLocation = TermLoc;
						Attach->bHostInitialized = true;
						Attach->bPendingCleanup = false;

						if (FProjectileKinematicsFragment* Kinematics = EntityManager.GetFragmentDataPtr<FProjectileKinematicsFragment>(LocalEntity))
						{
							Kinematics->Velocity = FVector3f::ZeroVector;
						}
						if (EntityManager.DoesEntityHaveElement<FProjectileFlyingTag>(LocalEntity))
						{
							Context.Defer().SwapTags<FProjectileFlyingTag, FProjectileStuckTag>(LocalEntity);
						}
					}
					else
					{
						if (EntityManager.DoesEntityHaveElement<FProjectileFlyingTag>(LocalEntity))
						{
							Context.Defer().RemoveTag<FProjectileFlyingTag>(LocalEntity);
						}
						PendingDestroys.Add(LocalEntity);
					}
				}
				else
				{
					if (EntityManager.DoesEntityHaveElement<FProjectileFlyingTag>(LocalEntity))
					{
						Context.Defer().RemoveTag<FProjectileFlyingTag>(LocalEntity);
					}
					PendingDestroys.Add(LocalEntity);
				}
			}
			else if (const UProjectileWorldSubsystem::FCachedNetFXConfig* CachedFX = Subsystem->FindCachedNetFXConfig(Term.NetworkId))
			{
				CueDedupeDist = CachedFX->CueDedupeDistanceCm;
				FXRouting = CachedFX->FXRouting;
				bHasFXRouting = CachedFX->bHasFXRouting;
			}

			if (Term.EventType != EProjectileImpactType::Expired
				&& !Subsystem->IsFXDisabledForWorld()
				&& !Subsystem->ShouldSuppressDuplicateCue(Term.NetworkId, Term.EventType, TermLoc, CueDedupeDist))
			{
				Subsystem->RecordLocalCue(Term.NetworkId, 0, Term.EventType, TermLoc);

				if (bHasFXRouting
					&& FXRouting.ImpactChannel != FProjectileFXRoutingSharedFragment::InvalidChannel
					&& Subsystem->IsLocationWithinFXDistance(TermLoc, FXRouting.MaxFXDistance))
				{
					if (FProjectileWorkerBuffer* WorkerBuffer = Subsystem->GetWorkerBufferPool().Acquire())
					{
						const int32 SurfaceIdx = FMath::Clamp(static_cast<int32>(Term.SurfaceType), 0, 62);
						FProjectileImpactFXEntry& Entry = WorkerBuffer->ImpactFX.AddDefaulted_GetRef();
						Entry.ChannelIndex = FXRouting.ImpactChannel;
						Entry.Location = TermLoc;
						Entry.Normal = FVector3f(TermNormal);
						Entry.SurfaceVariant = FXRouting.SurfaceVariant[SurfaceIdx];
						Entry.ImpactCategory = FXRouting.ImpactCategory;
						Entry.Scale = FXRouting.ImpactScale;
						Entry.bAuthoritative = false;
						Subsystem->GetWorkerBufferPool().Release(WorkerBuffer);
					}
				}
			}
			continue;
		}

		const FMassEntityHandle Entity = Cmd.TargetHandle.Entity;
		if (!Entity.IsSet() || !EntityManager.IsEntityActive(Entity))
		{
			UE_LOG(LogMassProjectile, Verbose, TEXT("Dropped command for unknown or destroyed projectile: %s"), *Cmd.TargetHandle.ToString());
			continue;
		}

		FProjectileLifecycleFragment* Life{EntityManager.GetFragmentDataPtr<FProjectileLifecycleFragment>(Entity)};
		if (!Life || Life->bSkipFlight)
		{
			continue;
		}

		if (Cmd.Payload.GetPtr<FProjectileCmd_Detonate>() != nullptr)
		{
			Life->bSkipFlight = true;
			const FProjectileDetonationConfigSharedFragment* DetConfig =
				EntityManager.GetConstSharedFragmentDataPtr<FProjectileDetonationConfigSharedFragment>(Entity);
			if (DetConfig)
			{
				const FProjectileKinematicsFragment& Kinematics = EntityManager.GetFragmentDataChecked<FProjectileKinematicsFragment>(Entity);
				const bool bAuthoritative = EntityManager.DoesEntityHaveElement<FProjectileAuthoritativeTag>(Entity);
				const bool bPredicted = EntityManager.DoesEntityHaveElement<FProjectilePredictedTag>(Entity);

				FProjectileDetonationRequest& Req = PendingDetonations.AddDefaulted_GetRef();
				Req.Entity = Entity;
				Req.ContextHandle = Life->ContextHandle;
				Req.Origin = Kinematics.Location;
				Req.Radius = DetConfig->ExplosionRadius;
				Req.DetonationTraceChannel = DetConfig->DetonationTraceChannel;
				Req.bRequireLineOfSight = DetConfig->bRequireLineOfSight;
				Req.bAuthoritative = bAuthoritative;
				Req.bPredicted = bPredicted;
				Req.bLagCompensateDetonation = DetConfig->bLagCompensateDetonation;
			}
			else
			{
				PendingDestroys.Add(Entity);
			}
			continue;
		}

		if (Cmd.Payload.GetPtr<FProjectileCmd_Destroy>() != nullptr)
		{
			Life->bSkipFlight = true;
			PendingDestroys.Add(Entity);
			continue;
		}

		if (const FProjectileCmd_SetGuidanceTarget* SetGuidance = Cmd.Payload.GetPtr<FProjectileCmd_SetGuidanceTarget>())
		{
			if (FProjectileGuidanceStateFragment* GuidanceState = EntityManager.GetFragmentDataPtr<FProjectileGuidanceStateFragment>(Entity))
			{
				GuidanceState->Mode = SetGuidance->Mode;
				GuidanceState->ChannelId = SetGuidance->ChannelId;
				GuidanceState->TargetLocation = SetGuidance->TargetLocation;
				GuidanceState->PrevTargetLocation = SetGuidance->TargetLocation;
				GuidanceState->bAwaitingChannelSnapshot = SetGuidance->Mode == EProjectileGuidanceMode::SharedChannel && Subsystem->IsClientWorld();
				GuidanceState->bHasValidTargetLocation = (SetGuidance->Mode == EProjectileGuidanceMode::WorldLocation);
				GuidanceState->bHasPrevTargetLocation = false;
			}
			if (FProjectileGuidanceTargetRefFragment* TargetRef = EntityManager.GetFragmentDataPtr<FProjectileGuidanceTargetRefFragment>(Entity))
			{
				TargetRef->TargetComponent = SetGuidance->TargetComponent;
				TargetRef->TargetSocketName = SetGuidance->TargetSocketName;
			}
			continue;
		}

		if (Cmd.Payload.IsValid())
		{
			if (const FProjectileCommandHandler* Handler = CustomHandlers.Find(Cmd.Payload.GetScriptStruct()))
			{
				(*Handler)(*Subsystem, EntityManager, Context, Cmd.TargetHandle, Cmd.Payload);
			}
		}
	}

	Subsystem->AddGameThreadProcessorTimeMs((FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
}
