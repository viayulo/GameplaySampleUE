#include "EquipmentGlobalSystem_Projectile.h"

#include "CommonEquipmentProjectileWorldSubsystem.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"
#include "EquipmentShot.h"
#include "Internationalization/Text.h"
#include "MassEntityConfigAsset.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/DataValidation.h"
#include "ProjectileCoreTrait.h"
#include "Templates/Casts.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Projectile)

const UProjectileCoreTrait* UEquipmentGlobalSystem_Projectile::GetValidatedCore(const FEquipmentComponent_Projectile& Component)
{
	auto* Config{ Component.Config.Get() };
	const auto PelletCount{ Component.PelletCount };
	const auto PelletSpreadHalfAngleDeg{ Component.PelletSpreadHalfAngleDeg };
	const auto* Trait{ Config ? Cast<UProjectileCoreTrait>(Config->FindTrait(UProjectileCoreTrait::StaticClass())) : nullptr };
	if (!Trait || !Trait->NetConfig.bRequireExternalAuthorization || PelletCount < 1
		|| PelletCount > Trait->NetConfig.MaxPelletsPerShot
		|| Trait->NetConfig.MaxPelletsPerShot > FProjectileLaunchToken::MaxSupportedPelletsPerShot
		|| !(PelletSpreadHalfAngleDeg >= 0 && PelletSpreadHalfAngleDeg <= 90)
		|| !(Component.MaxAimDirectionToleranceDeg >= 0 && Component.MaxAimDirectionToleranceDeg <= 180)
		|| !FMath::IsFinite(Component.MaxPoseOriginToleranceCm) || Component.MaxPoseOriginToleranceCm < 0.f
		|| !FMath::IsFinite(Trait->CoreConfig.TraceRadius) || Trait->CoreConfig.TraceRadius < 0.f) return nullptr;
	return Trait;
}

#if WITH_EDITOR
void UEquipmentGlobalSystem_Projectile::ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const
{
	if (!GetValidatedCore(Definition.Components[Index].Get<FEquipmentComponent_Projectile>()))
	{
		Context.AddError(NSLOCTEXT("Equipment", "ProjectileInvalid", "Projectile requires a Core trait with external authorization, 1 <= pellets <= maximum <= 64 and a spread in [0, 90]."));
	}
}
#endif

bool UEquipmentGlobalSystem_Projectile::QueryProjectileTraceParams(FConstStructView Data, FEquipmentProjectileTraceParams& Out) const
{
	const auto* Core{ GetValidatedCore(Data.Get<FEquipmentComponent_Projectile>()) };
	if (!Core) return false;
	Out.ProbeRadiusCm = Core->CoreConfig.TraceRadius;
	Out.TraceChannel = Core->CoreConfig.TraceChannel;
	return true;
}

void UEquipmentGlobalSystem_Projectile::OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView) const
{
	if (!Context.HasAuthority() || !Context.Instance.GetWorld()) return;
	auto* Service{ Context.Instance.GetWorld()->GetSubsystem<UCommonEquipmentProjectileWorldSubsystem>() };
	auto* Host{ Context.Instance.GetExecutionHostInstance() };
	if (Host && Service) Service->ObserveHost(*Host);
}
