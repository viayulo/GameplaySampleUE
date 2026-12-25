#include "ViewModels/EquipmentHUDViewModel.h"

#include "Engine/Texture2D.h"
#include "EquipmentResourceTypes.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/SharedPointer.h"
#include "ViewModels/EquipmentHUDSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentHUDViewModel)

void UEquipmentHUDViewModel::BeginDestroy()
{
	if (Source) Source->Unbind();
	Source.Reset();
	Super::BeginDestroy();
}

void UEquipmentHUDViewModel::InitializeForEquipment(UEquipmentInstance* InInstance, const FGameplayTag InResourceIdTag)
{
	if (Source) Source->Unbind();
	Source.Reset();
	if (InInstance)
	{
		Source = MakeShared<FEquipmentHUDSource>();
		Source->Bind(*this, *InInstance, InResourceIdTag);
	}
	RefreshAllFields();
	RefreshReticle();
}

void UEquipmentHUDViewModel::Deinitialize()
{
	InitializeForEquipment(nullptr);
}

float UEquipmentHUDViewModel::GetShotPulse(const float Duration) const
{
	return Source ? Source->GetShotPulse(Duration) : 0.f;
}

bool UEquipmentHUDViewModel::ShouldShowEquipmentReticle(const bool bHasIdleReticle) const
{
	switch (ReticleStyle.Visibility)
	{
	case EEquipmentReticleVisibility::Automatic:
		return !bHasIdleReticle || ReticleFeedback.bAiming;
	case EEquipmentReticleVisibility::AlwaysVisible:
		return true;
	case EEquipmentReticleVisibility::OnlyWhenAiming:
		return ReticleFeedback.bAiming;
	case EEquipmentReticleVisibility::Hidden:
		return false;
	}
	return false;
}

void UEquipmentHUDViewModel::RefreshReticle()
{
	const auto Binding{ Source };
	const auto Data{ Binding ? Binding->ReadReticle(ReticleStyle) : FEquipmentHUDSource::FReticle{} };
	if (Binding != Source) return;
	UE_MVVM_SET_PROPERTY_VALUE(SpreadAngle, Data.SpreadAngle);
	UE_MVVM_SET_PROPERTY_VALUE(NormalizedSpread, Data.NormalizedSpread);
	UE_MVVM_SET_PROPERTY_VALUE(ShotSequence, Data.ShotSequence);
	UE_MVVM_SET_PROPERTY_VALUE(bIsMuzzleObstructed, Data.bObstructed);
	UE_MVVM_SET_PROPERTY_VALUE(PredictedShotOffset, Data.Offset);
	UE_MVVM_SET_PROPERTY_VALUE(bHasPredictedShot, Data.bProjected);
	UE_MVVM_SET_PROPERTY_VALUE(ReticleFeedback, Data.Feedback);
}

void UEquipmentHUDViewModel::RefreshAllFields()
{
	RefreshMetadataFields();
	RefreshDualWieldState();
	RefreshResourceFields();
	RefreshTriggerModeFields();
}

void UEquipmentHUDViewModel::RefreshDynamicFields()
{
	RefreshResourceFields();
	RefreshTriggerModeFields();
}

void UEquipmentHUDViewModel::RefreshDualWieldState()
{
	const auto Data{ Source ? Source->ReadSlot() : FEquipmentHUDSource::FSlot{} };
	UE_MVVM_SET_PROPERTY_VALUE(SlotTag, Data.Slot);
	UE_MVVM_SET_PROPERTY_VALUE(ActiveWieldingPoint, Data.Point);
	UE_MVVM_SET_PROPERTY_VALUE(ActivationState, Data.Activation);
	UE_MVVM_SET_PROPERTY_VALUE(OccupiedWieldingPoints, Data.Occupied);
	UE_MVVM_SET_PROPERTY_VALUE(EquippedItemCount, Data.Count);
	UE_MVVM_SET_PROPERTY_VALUE(bIsDualWielding, Data.Count >= 2);
}

bool UEquipmentHUDViewModel::NeedsContinuousRefresh() const
{
	return Source && Source->NeedsContinuousRefresh(TriggerChargeProgress);
}

float UEquipmentHUDViewModel::GetResourcePercent() const
{
	if (MaxResource <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return FMath::Clamp(CurrentResource / MaxResource, 0.0f, 1.0f);
}

int32 UEquipmentHUDViewModel::GetCurrentResourceInt() const
{
	return FMath::RoundToInt(CurrentResource);
}

int32 UEquipmentHUDViewModel::GetMaxResourceInt() const
{
	return FMath::RoundToInt(MaxResource);
}

int32 UEquipmentHUDViewModel::GetReserveResourceInt() const
{
	return FMath::RoundToInt(ReserveResource);
}

void UEquipmentHUDViewModel::RefreshMetadataFields()
{
	const auto Data{ Source ? Source->ReadIdentity() : FEquipmentHUDSource::FIdentity{} };
	ReticleStyle = Data.Style;
	UE_MVVM_SET_PROPERTY_VALUE(DisplayName, Data.DisplayName);
	UE_MVVM_SET_PROPERTY_VALUE(Description, Data.Description);
	UE_MVVM_SET_PROPERTY_VALUE(Manufacturer, Data.Manufacturer);
	UE_MVVM_SET_PROPERTY_VALUE(Icon, Data.Icon);
	UE_MVVM_SET_PROPERTY_VALUE(MetadataTags, Data.Tags);
}

void UEquipmentHUDViewModel::RefreshResourceFields()
{
	const auto Binding{ Source };
	FEquipmentResourceQuery Info;
	const bool bFound{ Binding && Binding->ReadResource(Info) };
	if (Binding != Source) return;
	UE_MVVM_SET_PROPERTY_VALUE(ReloadEntry, Info.ReloadEntry);
	UE_MVVM_SET_PROPERTY_VALUE(CompletionMode, Info.CompletionMode);
	UE_MVVM_SET_PROPERTY_VALUE(InteractionTag, Info.InteractionTag);
	UE_MVVM_SET_PROPERTY_VALUE(FinishLoopTag, Info.FinishLoopTag);
	UE_MVVM_SET_PROPERTY_VALUE(bTimeSatisfied, Info.bTimeSatisfied);
	UE_MVVM_SET_PROPERTY_VALUE(bInteractionSatisfied, Info.bInteractionSatisfied);
	UE_MVVM_SET_PROPERTY_VALUE(bHasReloadTimer, Info.bHasReloadTimer);
	UE_MVVM_SET_PROPERTY_VALUE(bWaitingForReloadInteraction, Info.bWaitingForReloadInteraction);
	UE_MVVM_SET_PROPERTY_VALUE(bCanSubmitReloadInteraction, Info.bCanSubmitReloadInteraction);
	UE_MVVM_SET_PROPERTY_VALUE(bCanFinishReloadLoop, Info.bCanFinishReloadLoop);
	UE_MVVM_SET_PROPERTY_VALUE(bReloadInteractionPending, Info.bReloadInteractionPending);
	UE_MVVM_SET_PROPERTY_VALUE(bReloadDurationIsIndeterminate, Info.bReloadDurationIsIndeterminate);
	UE_MVVM_SET_PROPERTY_VALUE(GateRevision, Info.GateRevision);
	UE_MVVM_SET_PROPERTY_VALUE(bEntryConfirmed, Info.bEntryConfirmed);
	UE_MVVM_SET_PROPERTY_VALUE(TotalReloadDuration, Info.TotalReloadDuration);
	UE_MVVM_SET_PROPERTY_VALUE(RemainingReloadDuration, Info.RemainingReloadDuration);
	const bool bShow{ Binding && Binding->ShouldShowPrompt() && Info.bWaitingForReloadInteraction };
	UE_MVVM_SET_PROPERTY_VALUE(ReloadPrompt, bShow ? ReloadPrompts.FindRef(Info.InteractionTag) : FText::GetEmpty());
	UE_MVVM_SET_PROPERTY_VALUE(FinishPrompt, bShow && Info.bCanFinishReloadLoop ? ReloadPrompts.FindRef(Info.FinishLoopTag) : FText::GetEmpty());
	UE_MVVM_SET_PROPERTY_VALUE(bIsReloading, Info.bIsReloading);
	UE_MVVM_SET_PROPERTY_VALUE(bHasSavedReloadProgress, Info.bHasSavedReloadProgress);
	UE_MVVM_SET_PROPERTY_VALUE(bReloadBlocksTrigger, Info.bReloadBlocksTrigger);
	UE_MVVM_SET_PROPERTY_VALUE(ActiveReloadStageTag, Info.ActiveReloadStageTag);
	UE_MVVM_SET_PROPERTY_VALUE(CompletedReloadStageCount, Info.CompletedReloadStageCount);
	UE_MVVM_SET_PROPERTY_VALUE(CompletedLoopIterations, Info.CompletedLoopIterations);
	UE_MVVM_SET_PROPERTY_VALUE(TotalReloadStages, Info.TotalReloadStages);
	UE_MVVM_SET_PROPERTY_VALUE(ReloadStageProgress, Info.ReloadStageProgress);

	const float NewReserve{ bFound ? Info.ReserveAmount : 0.0f };
	const bool bNewInfiniteReserve{ bFound && Info.bHasInfiniteReserve };

	const float NewCurrent = bFound ? Info.CurrentAmount : 0.0f;
	const float NewMax = bFound ? Info.MaxCapacity : 0.0f;
	const bool bNewEmpty = bFound && !Info.bInfiniteBalance && (NewCurrent <= KINDA_SMALL_NUMBER);
	const bool bNewOverheated = bFound && Info.bIsOverheated;
	const bool bNewCanReload = bFound && Info.bCanReload;

	UE_MVVM_SET_PROPERTY_VALUE(bHasResource, bFound);
	const bool bAmountChanged = UE_MVVM_SET_PROPERTY_VALUE(CurrentResource, NewCurrent);
	const bool bMaxChanged = UE_MVVM_SET_PROPERTY_VALUE(MaxResource, NewMax);
	const bool bReserveChanged = UE_MVVM_SET_PROPERTY_VALUE(ReserveResource, NewReserve);
	UE_MVVM_SET_PROPERTY_VALUE(bHasInfiniteReserve, bNewInfiniteReserve);
	UE_MVVM_SET_PROPERTY_VALUE(bIsEmpty, bNewEmpty);
	UE_MVVM_SET_PROPERTY_VALUE(bIsOverheated, bNewOverheated);
	UE_MVVM_SET_PROPERTY_VALUE(bCanReload, bNewCanReload);

	if (bAmountChanged || bMaxChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetResourcePercent);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentResourceInt);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetMaxResourceInt);
	}

	if (bReserveChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetReserveResourceInt);
	}
}

void UEquipmentHUDViewModel::RefreshTriggerModeFields()
{
	const auto Binding{ Source };
	const auto Data{ Binding ? Binding->ReadTrigger() : FEquipmentHUDSource::FTrigger{} };
	if (Binding != Source) return;
	UE_MVVM_SET_PROPERTY_VALUE(TriggerModeIndex, Data.Index);
	UE_MVVM_SET_PROPERTY_VALUE(TriggerModeName, Data.Name);
	UE_MVVM_SET_PROPERTY_VALUE(TriggerChargeProgress, Data.Progress);
}
