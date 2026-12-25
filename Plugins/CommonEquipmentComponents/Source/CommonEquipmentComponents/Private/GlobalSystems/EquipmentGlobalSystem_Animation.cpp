#include "GlobalSystems/EquipmentGlobalSystem_Animation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/EquipmentAnimLayerSubsystem.h"
#include "Components/EquipmentComponent_Animation.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadBlueprintLibrary.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Pawn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Animation)

const UScriptStruct* UEquipmentGlobalSystem_Animation::GetTargetComponentType() const
{
	return FEquipmentComponent_Animation::StaticStruct();
}

void UEquipmentGlobalSystem_Animation::OnEquipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_Animation* Comp = ComponentData.GetPtr<FEquipmentComponent_Animation>();
	FComponentLocalState_Animation* LocalState = Context.GetLocalState<FComponentLocalState_Animation>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->WieldingPoint = Context.ActiveWieldingPoint;
	LocalState->bWielded = true;
	USkeletalMeshComponent* MeshComp{ ResolveTargetMesh(Context) };
	UAnimInstance* Graph{ MeshComp && MeshComp->bEnableAnimation ? MeshComp->GetAnimInstance() : nullptr };
	const auto DesiredLayer{ Comp->ResolveAnimLayerForPoint(Context.ActiveWieldingPoint) };
	if (LocalState->LinkedLayerClass && (!Graph || LocalState->LayerOwner.ResolveObjectPtr() != Graph
		|| LocalState->LinkedLayerClass != DesiredLayer))
	{
		UnlinkActiveLayer(*LocalState);
	}

	if (Graph && DesiredLayer && !LocalState->LinkedLayerClass)
	{
		UWorld* World{ MeshComp->GetWorld() };
		if (auto* Registry{ World ? World->GetSubsystem<UEquipmentAnimLayerSubsystem>() : nullptr })
		{
			LocalState->LayerRegistry = Registry;
			LocalState->LayerOwner = TObjectKey<UAnimInstance>{ Graph };
			LocalState->LinkedLayerClass = DesiredLayer;
			Registry->Acquire(*Graph, DesiredLayer);
		}
	}

	const bool bSkipMontage = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
	if (!bSkipMontage && Comp->EquipMontage)
	{
		PlayTransitionMontage(Context, *Comp, *LocalState, MeshComp, Comp->EquipMontage);
	}
}

void UEquipmentGlobalSystem_Animation::OnUnequipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_Animation* Comp = ComponentData.GetPtr<FEquipmentComponent_Animation>();
	FComponentLocalState_Animation* LocalState = Context.GetLocalState<FComponentLocalState_Animation>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bWielded = false;
	StopReload(*LocalState);
	if (EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Rollback))
	{
		StopActiveMontage(*Comp, *LocalState);
	}

	const bool bSkipMontage = EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition);
	if (!bSkipMontage && Comp->UnequipMontage)
	{
		if (USkeletalMeshComponent* MeshComp = ResolveTargetMesh(Context))
		{
			PlayTransitionMontage(Context, *Comp, *LocalState, MeshComp, Comp->UnequipMontage);
		}
	}
}

void UEquipmentGlobalSystem_Animation::OnUnequipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_Animation* Comp = ComponentData.GetPtr<FEquipmentComponent_Animation>();
	FComponentLocalState_Animation* LocalState = Context.GetLocalState<FComponentLocalState_Animation>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bWielded = false;
	StopReload(*LocalState);
	if (EnumHasAnyFlags(Context.Flags, EEquipmentTransitionFlags::Rollback))
	{
		StopActiveMontage(*Comp, *LocalState);
	}

	UnlinkActiveLayer(*LocalState);
}

void UEquipmentGlobalSystem_Animation::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_Animation* Comp = ComponentData.GetPtr<FEquipmentComponent_Animation>();
	FComponentLocalState_Animation* LocalState = Context.GetLocalState<FComponentLocalState_Animation>();
	if (!Comp || !LocalState)
	{
		return;
	}

	LocalState->bWielded = false;
	StopReload(*LocalState);
	StopActiveMontage(*Comp, *LocalState);
	UnlinkActiveLayer(*LocalState);
}

USkeletalMeshComponent* UEquipmentGlobalSystem_Animation::ResolveTargetMesh(const FEquipmentGlobalContext& Context)
{
	if (Context.Manager && Context.ActiveWieldingPoint.IsValid())
	{
		FEquipmentAttachTarget Target;
		if (Context.Manager->FindAttachTarget(Context.ActiveWieldingPoint, Target))
		{
			if (USkeletalMeshComponent* AttachMesh = Cast<USkeletalMeshComponent>(Target.TargetComponent.Get()))
			{
				return AttachMesh;
			}
		}
	}

	if (APawn* Pawn = Context.GetOwnerPawn())
	{
		return Pawn->FindComponentByClass<USkeletalMeshComponent>();
	}

	return nullptr;
}

void UEquipmentGlobalSystem_Animation::PlayTransitionMontage(
	const FEquipmentGlobalContext& Context,
	const FEquipmentComponent_Animation& Comp,
	FComponentLocalState_Animation& LocalState,
	USkeletalMeshComponent* MeshComp,
	UAnimMontage* Montage)
{
	UAnimInstance* AnimInst = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
	if (!AnimInst || !Montage)
	{
		return;
	}

	const float MontageLength = Montage->GetPlayLength();
	const float PlayRate = (Context.TransitionDuration > KINDA_SMALL_NUMBER && MontageLength > KINDA_SMALL_NUMBER)
		? (MontageLength / Context.TransitionDuration)
		: 1.0f;
	const float StartPosition = (MontageLength > KINDA_SMALL_NUMBER)
		? FMath::Clamp(Context.TransitionElapsed * PlayRate, 0.0f, MontageLength)
		: 0.0f;

	if (MontageLength <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	const float Played{ AnimInst->Montage_Play(
		Montage,
		PlayRate,
		EMontagePlayReturnType::MontageLength,
		StartPosition,
		/*bStopAllMontages=*/false) };
	if (const auto* Active{ AnimInst->GetActiveInstanceForMontage(Montage) }; Played > 0.0f && Active)
	{
		LocalState.MontageOwner = AnimInst;
		LocalState.ActiveMontage = Montage;
		LocalState.MontageInstanceId = Active->GetInstanceID();
	}
}

void UEquipmentGlobalSystem_Animation::StopActiveMontage(
	const FEquipmentComponent_Animation& Comp,
	FComponentLocalState_Animation& LocalState)
{
	UAnimMontage* Montage{ LocalState.ActiveMontage.Get() };
	UAnimInstance* AnimInst{ LocalState.MontageOwner.Get() };
	const int32 Playback{ LocalState.MontageInstanceId };
	LocalState.ActiveMontage.Reset();
	LocalState.MontageOwner.Reset();
	LocalState.MontageInstanceId = INDEX_NONE;
	if (Montage && AnimInst)
	{
		const auto* Active{ AnimInst->GetActiveInstanceForMontage(Montage) };
		if (Active && Active->GetInstanceID() == Playback && AnimInst->Montage_IsPlaying(Montage))
		{
			AnimInst->Montage_Stop(Comp.MontageBlendOutOnStop, Montage);
		}
	}
}

void UEquipmentGlobalSystem_Animation::UnlinkActiveLayer(FComponentLocalState_Animation& LocalState)
{
	auto* Registry{ LocalState.LayerRegistry.Get() };
	const auto Graph{ LocalState.LayerOwner };
	const auto Layer{ LocalState.LinkedLayerClass };
	LocalState.LayerRegistry.Reset();
	LocalState.LayerOwner = TObjectKey<UAnimInstance>{};
	LocalState.LinkedLayerClass = nullptr;
	if (Registry && Layer)
	{
		Registry->Release(Graph, Layer);
	}
}

void UEquipmentGlobalSystem_Animation::StopReload(FComponentLocalState_Animation& Local)
{
	auto* Graph{ Local.ReloadOwner.Get() };
	auto* Montage{ Local.ReloadMontage.Get() };
	const int32 Playback{ Local.ReloadPlayback };
	Local.ReloadOwner.Reset();
	Local.ReloadMontage.Reset();
	Local.ReloadPlayback = INDEX_NONE;
	Local.ReloadIndex = INDEX_NONE;
	if (Graph && Montage)
	{
		const auto* Active{ Graph->GetActiveInstanceForMontage(Montage) };
		if (Active && Active->GetInstanceID() == Playback)
		{
			Graph->Montage_Stop(Local.ReloadBlend, Montage);
		}
	}
}

void UEquipmentGlobalSystem_Animation::OnEquipmentEvent(const FEquipmentGlobalContext& Context,
	FConstStructView ComponentData, const FEquipmentEvent& Event) const
{
	using EType = EEquipmentReloadEventType;
	const auto* P{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Animation>() };
	const auto& Comp{ ComponentData.Get<FEquipmentComponent_Animation>() };
	if (!P || P->bHistorical || !Local || !Local->bWielded
		|| (Comp.ReloadResourceIdFilter.IsValid() && Comp.ReloadResourceIdFilter != P->ResourceIdTag)
		|| (Context.Manager && Context.Manager->GetNetMode() == NM_DedicatedServer))
	{
		return;
	}

	const bool bSync{ P->EventType == EType::StateSync };
	const bool bSamePool{ Local->ReloadIndex == P->ResourceComponentIndex };
	if (P->bSuppressPlayback || P->EventType == EType::Completed || P->EventType == EType::Interrupted || (bSync && !P->bIsReloading))
	{
		if (bSamePool && (bSync || P->bSuppressPlayback || Local->ReloadRun == P->Run))
		{
			StopReload(*Local);
		}
		return;
	}
	if (!bSync && P->EventType != EType::StageEntered)
	{
		return;
	}

	// Return control to the graph's waiting pose. A static prompt owns no montage.
	if (UEquipmentReloadBlueprintLibrary::ShouldHoldReloadPose(*P))
	{
		if (bSamePool) { StopReload(*Local); }
		return;
	}
	const auto* Mapping{ P->bStartedEmpty ? Comp.EmptyReloadStageAnimations.Find(P->StageTag) : nullptr };
	if (!Mapping)
	{
		Mapping = Comp.ReloadStageAnimations.Find(P->StageTag);
	}
	auto* Montage{ Mapping ? Mapping->Montage.Get() : nullptr };
	const float Rate{ Montage ? UEquipmentReloadBlueprintLibrary::ComputeMontageSectionReloadPlayRate(
		Montage, Mapping->SectionName, *P, Comp.MinReloadStageDurationForPlayRate, Comp.MaxReloadAnimPlayRate) : 0.0f };
	FEquipmentGlobalContext PlaybackContext{ Context };
	PlaybackContext.ActiveWieldingPoint = Local->WieldingPoint;
	auto* Mesh{ ResolveTargetMesh(PlaybackContext) };
	auto* Graph{ Mesh && Mesh->bEnableAnimation ? Mesh->GetAnimInstance() : nullptr };
	if (!Graph || !Montage || Rate <= 0.0f)
	{
		if (bSamePool)
		{
			StopReload(*Local);
		}
		return;
	}

	float Start{}, End{ Montage->GetPlayLength() };
	if (!Mapping->SectionName.IsNone())
	{
		Montage->GetSectionStartAndEndTime(Montage->GetSectionIndex(Mapping->SectionName), Start, End);
	}
	const float Position{ FMath::Lerp(Start, End, FMath::Clamp(P->StageStartProgress, 0.0f, 1.0f)) };
	const auto* Current{ Graph->GetActiveInstanceForMontage(Montage) };
	if (bSamePool && Local->ReloadRun == P->Run && Local->ReloadStage == P->StageTag
		&& Local->ReloadIteration == P->StageIteration && Local->ReloadOwner.Get() == Graph
		&& Local->ReloadMontage.Get() == Montage && Current && Current->GetInstanceID() == Local->ReloadPlayback)
	{
		Graph->Montage_SetPlayRate(Montage, Rate);
		if (FMath::Abs(Graph->Montage_GetPosition(Montage) - Position) > 0.05f)
		{
			Graph->Montage_SetPosition(Montage, Position);
		}
		return;
	}

	StopReload(*Local);
	const float Played{ Graph->Montage_Play(Montage, Rate, EMontagePlayReturnType::MontageLength, Position, false) };
	if (const auto* Active{ Graph->GetActiveInstanceForMontage(Montage) }; Played > 0 && Active)
	{
		if (!Mapping->SectionName.IsNone())
		{
			Graph->Montage_SetNextSection(Mapping->SectionName, NAME_None, Montage);
		}
		Local->ReloadOwner = Graph;
		Local->ReloadMontage = Montage;
		Local->ReloadPlayback = Active->GetInstanceID();
		Local->ReloadIndex = P->ResourceComponentIndex;
		Local->ReloadRun = P->Run;
		Local->ReloadStage = P->StageTag;
		Local->ReloadIteration = P->StageIteration;
		Local->ReloadBlend = Mapping->BlendOutOverride >= 0 ? Mapping->BlendOutOverride : Comp.MontageBlendOutOnStop;
	}
}

#if WITH_GAMEPLAY_DEBUGGER
FString UEquipmentGlobalSystem_Animation::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const FComponentLocalState_Animation* LocalState = Context.GetLocalState<FComponentLocalState_Animation>();
	const TSubclassOf<UAnimInstance> LayerClass = LocalState ? LocalState->LinkedLayerClass : TSubclassOf<UAnimInstance>();
	const UAnimMontage* Montage = LocalState ? LocalState->ActiveMontage.Get() : nullptr;

	float MontagePos = 0.0f;
	bool bPlaying = false;
	if (Montage && LocalState)
	{
		if (const UAnimInstance* AnimInst{ LocalState->MontageOwner.Get() })
		{
			const auto* Playback{ AnimInst->GetActiveInstanceForMontage(Montage) };
			if (Playback && Playback->GetInstanceID() == LocalState->MontageInstanceId && AnimInst->Montage_IsPlaying(Montage))
			{
				bPlaying = true;
				MontagePos = AnimInst->Montage_GetPosition(Montage);
			}
		}
	}

	return FString::Printf(
		TEXT("{grey}Layer: {white}%s  {grey}Montage: {white}%s (pos=%.2fs)"),
		LayerClass ? *LayerClass->GetName() : TEXT("None"),
		(Montage && bPlaying) ? *Montage->GetName() : TEXT("None"),
		MontagePos);
}
#endif
