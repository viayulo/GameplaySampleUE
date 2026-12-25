#include "Components/EquipmentComponent_Animation.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Misc/DataValidation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_Animation)

TSubclassOf<UAnimInstance> FEquipmentComponent_Animation::ResolveAnimLayerForPoint(const FGameplayTag WieldingPoint) const
{
	if (WieldingPoint.IsValid())
	{
		if (const TSubclassOf<UAnimInstance>* Found = AnimLayersByWieldingPoint.Find(WieldingPoint))
		{
			if (*Found)
			{
				return *Found;
			}
		}
	}
	return DefaultAnimLayerClass;
}

#if WITH_EDITOR
void FEquipmentComponent_Animation::ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const
{
	if (!FMath::IsFinite(MaxReloadAnimPlayRate) || MaxReloadAnimPlayRate < KINDA_SMALL_NUMBER
		|| !FMath::IsFinite(MinReloadStageDurationForPlayRate) || MinReloadStageDurationForPlayRate < 0.0f)
	{
		Context.AddError(INVTEXT("Reload animation requires a positive maximum rate and a nonnegative minimum duration."));
	}
	for (const auto* Map : { &ReloadStageAnimations, &EmptyReloadStageAnimations })
	{
		for (const auto& [Tag, Animation] : *Map)
		{
			const auto* Montage{ Animation.Montage.Get() };
			const int32 Section{ Montage ? Montage->GetSectionIndex(Animation.SectionName) : INDEX_NONE };
			if (!Tag.IsValid() || !Montage || !FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0
				|| Montage->GetPlayLength() <= 0 || !FMath::IsFinite(Animation.BlendOutOverride)
				|| (!Animation.SectionName.IsNone() && (Section == INDEX_NONE || Montage->GetSectionLength(Section) <= 0)))
			{
				Context.AddError(FText::Format(INVTEXT("Invalid reload montage, section or rate for stage {0}."), FText::FromName(Tag.GetTagName())));
			}
		}
	}
}
#endif
