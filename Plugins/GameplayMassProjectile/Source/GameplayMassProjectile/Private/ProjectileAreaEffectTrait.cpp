#include "ProjectileAreaEffectTrait.h"

#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "Math/UnrealMathUtility.h"
#include "ProjectileAreaEffect.h"
#include "StructUtils/SharedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileAreaEffectTrait)

bool FProjectileAreaSettings::IsValid() const
{
	return Shape <= EProjectileAreaShape::Box && TraceChannel < ECC_MAX
		&& Radius >= 1.f && BoxHalfWidth >= 1.f && HalfHeight >= 1.f && EndScale >= 0.f
		&& FMath::IsFinite(Radius) && FMath::IsFinite(BoxHalfWidth) && FMath::IsFinite(HalfHeight)
		&& FMath::IsFinite(HeightOffset) && FMath::IsFinite(Radius * EndScale) && FMath::IsFinite(BoxHalfWidth * EndScale)
		&& ActivationDelay >= 0.f && FMath::IsFinite(ActivationDelay) && Duration >= 0.01f && FMath::IsFinite(Duration)
		&& PulseInterval >= 0.01f && FMath::IsFinite(PulseInterval) && EdgeStrength >= 0.f && EdgeStrength <= 1.f
		&& DamagePerPulse >= 0.f && FMath::IsFinite(DamagePerPulse);
}

void UProjectileAreaEffectTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	if (auto* Entities{ UWorld::GetSubsystem<UMassEntitySubsystem>(&World) })
	{
		BuildContext.AddConstSharedFragment(Entities->GetMutableEntityManager().GetOrCreateConstSharedFragment(AreaConfig));
	}
}
