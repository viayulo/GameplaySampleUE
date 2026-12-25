#include "EquipmentReloadBlueprintLibrary.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Math/UnrealMathUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentReloadBlueprintLibrary)

bool UEquipmentReloadBlueprintLibrary::TryGetReloadEventPayload(const FEquipmentEvent& Event, FEquipmentReloadEventPayload& OutPayload)
{
	const auto* Payload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
	OutPayload = Payload ? *Payload : FEquipmentReloadEventPayload{};
	return Payload != nullptr;
}

float UEquipmentReloadBlueprintLibrary::ComputeReloadStagePlayRate(float AnimLength, float EffectiveStageDuration, float MinDuration, float MaxPlayRate)
{
	if (!FMath::IsFinite(AnimLength) || !FMath::IsFinite(EffectiveStageDuration) || !FMath::IsFinite(MinDuration)
		|| !FMath::IsFinite(MaxPlayRate) || MaxPlayRate < KINDA_SMALL_NUMBER || AnimLength <= 0
		|| EffectiveStageDuration <= FMath::Max(MinDuration, KINDA_SMALL_NUMBER))
	{
		return 0;
	}
	return FMath::Clamp(AnimLength / EffectiveStageDuration, KINDA_SMALL_NUMBER, MaxPlayRate);
}

float UEquipmentReloadBlueprintLibrary::ComputeAnimSequenceReloadPlayRate(const UAnimSequenceBase* Asset,
	const FEquipmentReloadEventPayload& Payload, float MinDuration, float MaxPlayRate)
{
	return !Payload.bTimeSatisfied && Asset && Asset->RateScale > 0 ? ComputeReloadStagePlayRate(Asset->GetPlayLength() / Asset->RateScale,
		Payload.EffectiveStageDuration, MinDuration, MaxPlayRate) : 0.0f;
}

float UEquipmentReloadBlueprintLibrary::ComputeMontageSectionReloadPlayRate(const UAnimMontage* Montage, FName SectionName,
	const FEquipmentReloadEventPayload& Payload, float MinDuration, float MaxPlayRate)
{
	if (SectionName.IsNone())
	{
		return ComputeAnimSequenceReloadPlayRate(Montage, Payload, MinDuration, MaxPlayRate);
	}
	const int32 Index{ Montage ? Montage->GetSectionIndex(SectionName) : INDEX_NONE };
	return !Payload.bTimeSatisfied && Index != INDEX_NONE && Montage->RateScale > 0 ? ComputeReloadStagePlayRate(Montage->GetSectionLength(Index) / Montage->RateScale,
		Payload.EffectiveStageDuration, MinDuration, MaxPlayRate) : 0.0f;
}

bool UEquipmentReloadBlueprintLibrary::PlayReloadStageAnimationOnMesh(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Asset,
	const FEquipmentReloadEventPayload& Payload, float MinDuration, float MaxPlayRate)
{
	const float Rate{ ComputeAnimSequenceReloadPlayRate(Asset, Payload, MinDuration, MaxPlayRate) };
	if (!Mesh || !Mesh->bEnableAnimation || Mesh->GetAnimationMode() != EAnimationMode::AnimationSingleNode
		|| Rate <= 0 || Payload.bHistorical || Payload.bSuppressPlayback || !Payload.bIsReloading
		|| !FMath::IsFinite(Payload.StageStartProgress) || Asset->IsA<UAnimMontage>())
	{
		return false;
	}
	Mesh->PlayAnimation(Asset, false);
	Mesh->SetPlayRate(Rate);
	Mesh->SetPosition(FMath::Clamp(Payload.StageStartProgress, 0.0f, 1.0f) * Asset->GetPlayLength(), false);
	return true;
}
