#include "GlobalSystems/EquipmentGlobalSystem_EquipmentActor.h"

#include "CommonEquipmentLog.h"
#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EquipmentActorInterface.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GlobalSystems/EquipmentActorPresentation.h"
#include "Hands/EquipmentHandInteractionComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_EquipmentActor)

const UScriptStruct* UEquipmentGlobalSystem_EquipmentActor::GetTargetComponentType() const
{
	return FEquipmentComponent_EquipmentActor::StaticStruct();
}

void UEquipmentGlobalSystem_EquipmentActor::OnSlotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	if (Context.Instance.GetParentInstance())
	{
		return;
	}
	const FEquipmentComponent_EquipmentActor* Comp = ComponentData.GetPtr<FEquipmentComponent_EquipmentActor>();
	if (!Comp)
	{
		return;
	}

	auto* RepState{ Context.EditReplicatedState<FComponentState_EquipmentActor>() };
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (LocalState)
	{
		LocalState->bSlotted = true;
		LocalState->BoundVisualActor.Reset();
		LocalState->bWantsWieldingPoint = false;
		LocalState->ActiveWieldingPoint = FGameplayTag();
	}

	if (Context.HasAuthority() && RepState && !RepState->SpawnedActor && Comp->ActorClass)
	{
		if (!Comp->ActorClass->ImplementsInterface(UEquipmentActorInterface::StaticClass()))
		{
			UE_LOG(
				LogCommonEquipment,
				Warning,
				TEXT("UEquipmentGlobalSystem_EquipmentActor::OnSlotted: ActorClass '%s' does not implement UEquipmentActorInterface."),
				*GetNameSafe(Comp->ActorClass.Get()));
		}

		APawn* OwnerPawn = Context.GetOwnerPawn();
		UWorld* World = Context.Instance.GetWorld();
		if (World && OwnerPawn)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.Owner = OwnerPawn;
			SpawnParams.Instigator = OwnerPawn;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			if (AActor* Spawned = World->SpawnActor<AActor>(Comp->ActorClass, OwnerPawn->GetActorTransform(), SpawnParams))
			{
				// Attachment is applied deterministically from Effective State on all machines; disable movement replication.
				Spawned->SetReplicates(true);
				Spawned->SetReplicateMovement(false);
				Spawned->bNetUseOwnerRelevancy = true;

				RepState->SpawnedActor = Spawned;
				Context.MarkReplicatedStateDirty();
			}
		}
	}

	ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, *Comp);
	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (GetVisualActor(Context, ComponentData))
	{
		Context.Instance.OnVisualActorChanged.Broadcast();
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnReplicatedStateChanged(
	const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	auto* Local{ Context.GetLocalState<FComponentLocalState_EquipmentActor>() };
	if (!Local || !Local->bSlotted)
	{
		return;
	}

	// The receiver may resolve after the instance's components are already active.
	if (!GetVisualActor(Context, ComponentData))
	{
		ReleaseTargets(Context.Instance, Context.ComponentIndex, *Local);
		Local->BoundVisualActor.Reset();
	}
	else
	{
		ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, ComponentData.Get<FEquipmentComponent_EquipmentActor>());
		BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/true);
	}
	Context.Instance.OnVisualActorChanged.Broadcast();
}

void UEquipmentGlobalSystem_EquipmentActor::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (ShouldDispatchVisualHooks(Context.Instance) && LocalState)
	{
		AActor* VisualActor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex);
		if (VisualActor && LocalState->BoundVisualActor.Get() == VisualActor)
		{
			IEquipmentActorInterface::Execute_OnEquipmentUnslotted(VisualActor, UE::CommonEquipment::Visuals::Snapshot(Context));
		}
	}

	if (LocalState)
	{
		LocalState->bSlotted = false;
		ReleaseTargets(Context.Instance, Context.ComponentIndex, *LocalState);
		LocalState->BoundVisualActor.Reset();
		LocalState->bWantsWieldingPoint = false;
		LocalState->ActiveWieldingPoint = FGameplayTag();
	}

	if (const auto* RepState{ Context.GetReplicatedState<FComponentState_EquipmentActor>() })
	{
		if (AActor* Actor = RepState->SpawnedActor.Get())
		{
			if (auto* Writable{ Context.EditReplicatedState<FComponentState_EquipmentActor>() })
			{
				Writable->SpawnedActor = nullptr;
				Context.MarkReplicatedStateDirty();
				Context.Instance.OnVisualActorChanged.Broadcast();
				if (Actor->GetWorld())
				{
					Actor->Destroy();
				}
			}
			else
			{
				Actor->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
			}
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnEquipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_EquipmentActor* Comp = ComponentData.GetPtr<FEquipmentComponent_EquipmentActor>();
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->ActiveWieldingPoint = Context.ActiveWieldingPoint;
	const bool bInstant = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
	if (Comp->AttachTiming == EEquipmentAttachTiming::OnEquipBegin || bInstant)
	{
		LocalState->bWantsWieldingPoint = true;
	}
	else
	{
		LocalState->bWantsWieldingPoint = false;
	}

	ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, *Comp);
	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (ShouldDispatchVisualHooks(Context.Instance))
	{
		if (AActor* Actor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex))
		{
			IEquipmentActorInterface::Execute_OnEquipmentEquipBegin(Actor, UE::CommonEquipment::Visuals::Snapshot(Context), bInstant);
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnEquipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_EquipmentActor* Comp = ComponentData.GetPtr<FEquipmentComponent_EquipmentActor>();
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->ActiveWieldingPoint = Context.ActiveWieldingPoint;
	LocalState->bWantsWieldingPoint = true;
	ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, *Comp);
	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (ShouldDispatchVisualHooks(Context.Instance))
	{
		if (AActor* Actor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex))
		{
			const bool bInstant = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
			IEquipmentActorInterface::Execute_OnEquipmentEquipped(Actor, UE::CommonEquipment::Visuals::Snapshot(Context), bInstant);
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnUnequipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (ShouldDispatchVisualHooks(Context.Instance))
	{
		if (AActor* Actor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex))
		{
			const bool bInstant = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
			IEquipmentActorInterface::Execute_OnEquipmentUnequipBegin(Actor, UE::CommonEquipment::Visuals::Snapshot(Context), bInstant);
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnUnequipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_EquipmentActor* Comp = ComponentData.GetPtr<FEquipmentComponent_EquipmentActor>();
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bWantsWieldingPoint = false;
	LocalState->ActiveWieldingPoint = FGameplayTag();
	ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, *Comp);
	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (ShouldDispatchVisualHooks(Context.Instance))
	{
		if (AActor* Actor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex))
		{
			const bool bInstant = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
			IEquipmentActorInterface::Execute_OnEquipmentUnequipped(Actor, UE::CommonEquipment::Visuals::Snapshot(Context), bInstant);
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::OnEquipmentEvent(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const FEquipmentEvent& Event) const
{
	const FEquipmentComponent_EquipmentActor* Comp = ComponentData.GetPtr<FEquipmentComponent_EquipmentActor>();
	FComponentLocalState_EquipmentActor* LocalState = Context.GetLocalState<FComponentLocalState_EquipmentActor>();
	if (!Comp || !LocalState)
	{
		return;
	}

	if (const auto* Payload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() }; Payload && Payload->bHistorical)
	{
		return;
	}
	if (Comp->AttachTiming == EEquipmentAttachTiming::OnEventTag
		&& Comp->AttachEventTag.IsValid()
		&& Event.EventTag == Comp->AttachEventTag
		&& !LocalState->bWantsWieldingPoint)
	{
		LocalState->bWantsWieldingPoint = true;
		ApplyAttachment(Context.Instance, Context.Manager, Context.ComponentIndex, *Comp);
	}

	BindVisualActorIfNeeded(Context.Instance, Context.Manager, Context.ComponentIndex, /*bReplayCurrentActivation=*/false);
	if (ShouldDispatchVisualHooks(Context.Instance))
	{
		if (AActor* Actor = ResolveInterfaceActor(Context.Instance, Context.ComponentIndex))
		{
			UE::CommonEquipment::Visuals::SendEvent(Actor, Context, Event);
		}
	}
}

void UEquipmentGlobalSystem_EquipmentActor::ReleaseTargets(UEquipmentInstance& Instance, int32 Index,
	FComponentLocalState_EquipmentActor& Local)
{
	if (auto* Manager{ Instance.GetOwningManager() })
	{
		Manager->SetAttachConsumer(Instance, Index, nullptr);
		auto Handles{ MoveTemp(Local.ProvidedHandles) };
		Local.ProviderComponent.Reset();
		for (auto Handle : Handles) { Manager->UnregisterAttachTarget(Handle); }
	}
}

AActor* UEquipmentGlobalSystem_EquipmentActor::GetVisualActor(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FComponentState_EquipmentActor* RepState = Context.GetReplicatedState<FComponentState_EquipmentActor>();
	return RepState ? RepState->SpawnedActor.Get() : nullptr;
}

void UEquipmentGlobalSystem_EquipmentActor::RefreshWieldedAttachment(UEquipmentInstance& Instance)
{
	const auto* Definition{ Instance.GetDefinition() };
	if (!Definition) { return; }
	const int32 Index{ Definition->FindComponentIndex<FEquipmentComponent_EquipmentActor>() };
	if (Index == INDEX_NONE) { return; }
	const auto* Local{ Instance.GetLocalStateView(Index).GetPtr<FComponentLocalState_EquipmentActor>() };
	if (Local && Local->bSlotted && Local->bWantsWieldingPoint)
	{
		ApplyAttachment(Instance, Instance.GetOwningManager(), Index,
			Definition->GetComponentAt(Index).Get<FEquipmentComponent_EquipmentActor>());
	}
}

void UEquipmentGlobalSystem_EquipmentActor::ApplyAttachment(
	UEquipmentInstance& Instance,
	UEquipmentManagerComponent* Manager,
	const int32 ComponentIndex,
	const FEquipmentComponent_EquipmentActor& Comp)
{
	const FComponentState_EquipmentActor* RepState = Instance.GetReplicatedStateView(ComponentIndex).GetPtr<FComponentState_EquipmentActor>();
	auto* LocalState{ BindForUpdate(Instance, ComponentIndex, FEquipmentComponent_EquipmentActor::StaticStruct()).GetLocalState<FComponentLocalState_EquipmentActor>() };
	AActor* Spawned = RepState ? RepState->SpawnedActor.Get() : nullptr;
	if (!Spawned || !Manager)
	{
		return;
	}

	const FGameplayTag SlotTag = Instance.GetSlotTag();
	FGameplayTag DesiredPoint;
	FTransform Offset{ Comp.AttachOffset };
	if (LocalState && LocalState->bWantsWieldingPoint)
	{
		FGameplayTag WieldPoint = LocalState->ActiveWieldingPoint;
		if (!WieldPoint.IsValid())
		{
			FEquipmentSlotStateSnapshot Snap;
			if (Manager->GetEffectiveSlotState(SlotTag, Snap))
			{
				WieldPoint = Snap.ActiveWieldingPoint;
			}
		}
		DesiredPoint = Comp.AttachPointOverride.IsValid() ? Comp.AttachPointOverride : WieldPoint;
		if (const auto* Pose{ UEquipmentHandInteractionComponent::FindHoldingPose(Instance) }; Pose && Pose->AttachPoint.IsValid())
		{
			DesiredPoint = Pose->AttachPoint;
			Offset = Pose->AttachOffset;
		}
	}
	else
	{
		DesiredPoint = Manager->ResolveHolsterPoint(SlotTag, &Instance);
	}

	auto* Scene{ Spawned->GetRootComponent() };
	if (!Scene || !LocalState || !LocalState->bSlotted) { return; }
	if (LocalState->ProviderComponent != Scene)
	{
		ReleaseTargets(Instance, ComponentIndex, *LocalState);
		LocalState->ProviderComponent = Scene;
		for (int32 Index{}; Index < Comp.ProvidedTargets.Num(); ++Index)
		{
			LocalState->ProvidedHandles.Add(Manager->RegisterProvidedTarget(Instance, ComponentIndex, *Scene, Comp.ProvidedTargets[Index], Index));
		}
	}
	Manager->SetAttachConsumer(Instance, ComponentIndex, Scene, DesiredPoint, Offset, Comp.bHideWhenUnattached);
}

bool UEquipmentGlobalSystem_EquipmentActor::ShouldDispatchVisualHooks(const UEquipmentInstance& Instance)
{
	const UWorld* World = Instance.GetWorld();
	return !World || !World->IsNetMode(NM_DedicatedServer);
}

AActor* UEquipmentGlobalSystem_EquipmentActor::ResolveInterfaceActor(const UEquipmentInstance& Instance, const int32 ComponentIndex)
{
	const FComponentState_EquipmentActor* RepState = Instance.GetReplicatedStateView(ComponentIndex).GetPtr<FComponentState_EquipmentActor>();
	AActor* Spawned = RepState ? RepState->SpawnedActor.Get() : nullptr;
	if (Spawned && Spawned->GetClass()->ImplementsInterface(UEquipmentActorInterface::StaticClass()))
	{
		return Spawned;
	}
	return nullptr;
}

void UEquipmentGlobalSystem_EquipmentActor::BindVisualActorIfNeeded(
	UEquipmentInstance& Instance,
	const UEquipmentManagerComponent* Manager,
	const int32 ComponentIndex,
	const bool bReplayCurrentActivation)
{
	if (!ShouldDispatchVisualHooks(Instance))
	{
		return;
	}

	const auto Context{ BindForUpdate(Instance, ComponentIndex, FEquipmentComponent_EquipmentActor::StaticStruct()) };
	auto* LocalState{ Context.GetLocalState<FComponentLocalState_EquipmentActor>() };
	AActor* Actor = ResolveInterfaceActor(Instance, ComponentIndex);
	if (!Actor || !LocalState || LocalState->BoundVisualActor.Get() == Actor)
	{
		return;
	}

	LocalState->BoundVisualActor = Actor;
	IEquipmentActorInterface::Execute_OnEquipmentSlotted(Actor, UE::CommonEquipment::Visuals::Snapshot(Instance));

	if (bReplayCurrentActivation && Manager)
	{
		FEquipmentSlotStateSnapshot Snap;
		if (Manager->GetEffectiveSlotState(Instance.GetSlotTag(), Snap))
		{
			switch (Snap.ActivationState)
			{
			case EEquipmentSlotActivation::Equipping:
				IEquipmentActorInterface::Execute_OnEquipmentEquipBegin(Actor, UE::CommonEquipment::Visuals::Snapshot(Instance, Snap.ActiveWieldingPoint), /*bInstant=*/true);
				break;
			case EEquipmentSlotActivation::Equipped:
				IEquipmentActorInterface::Execute_OnEquipmentEquipped(Actor, UE::CommonEquipment::Visuals::Snapshot(Instance, Snap.ActiveWieldingPoint), /*bInstant=*/true);
				break;
			case EEquipmentSlotActivation::Unequipping:
				IEquipmentActorInterface::Execute_OnEquipmentUnequipBegin(Actor, UE::CommonEquipment::Visuals::Snapshot(Instance, Snap.ActiveWieldingPoint), /*bInstant=*/true);
				break;
			default:
				break;
			}
		}
	}

	if (IsValid(Actor) && ResolveInterfaceActor(Instance, ComponentIndex) == Actor)
	{
		Instance.SyncAllReloadVisuals(Actor);
	}
}

#if WITH_GAMEPLAY_DEBUGGER
FString UEquipmentGlobalSystem_EquipmentActor::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const auto& Settings{ Config.Get<FEquipmentComponent_EquipmentActor>() };
	const FComponentState_EquipmentActor* RepState = Context.GetReplicatedState<FComponentState_EquipmentActor>();
	const AActor* Spawned = RepState ? RepState->SpawnedActor.Get() : nullptr;

	FString ActorStatus;
	if (Spawned)
	{
		ActorStatus = FString::Printf(TEXT("{white}%s"), *GetNameSafe(Spawned));
	}
	else if (!Context.bIsServerView)
	{
		ActorStatus = TEXT("{yellow}pending replication");
	}
	else
	{
		ActorStatus = TEXT("{red}null");
	}

	FString ParentName = TEXT("none");
	FString SocketName = TEXT("none");
	bool bHidden = false;
	if (Spawned)
	{
		bHidden = Spawned->IsHidden();
		if (const USceneComponent* RootComp = Spawned->GetRootComponent())
		{
			if (const USceneComponent* AttachParent = RootComp->GetAttachParent())
			{
				ParentName = GetNameSafe(AttachParent);
			}
			if (RootComp->GetAttachSocketName() != NAME_None)
			{
				SocketName = RootComp->GetAttachSocketName().ToString();
			}
		}
	}

	return FString::Printf(
		TEXT("{grey}Class: {white}%s  {grey}Actor: %s  {grey}Attach: {white}%s:%s  {grey}Hidden: {white}%s"),
		*GetNameSafe(Settings.ActorClass.Get()),
		*ActorStatus,
		*ParentName,
		*SocketName,
		bHidden ? TEXT("true") : TEXT("false"));
}
#endif
