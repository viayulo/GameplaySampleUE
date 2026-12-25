#include "ProjectileGASTags.h"

namespace UE::MassProjectile::GASTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_Distance,
		"SetByCaller.Projectile.Distance",
		"Total projectile distance traveled in cm at the time of impact.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_SpeedRatio,
		"SetByCaller.Projectile.SpeedRatio",
		"Ratio of impact speed to initial launch speed (|V| / InitialSpeed).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_PenetrationCount,
		"SetByCaller.Projectile.PenetrationCount",
		"Number of surfaces penetrated prior to or at this impact.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_BounceCount,
		"SetByCaller.Projectile.BounceCount",
		"Number of ricochet bounces prior to this impact.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_AreaStrength,
		"SetByCaller.Projectile.AreaStrength",
		"Persistent area multiplier at the contact, from zero to one.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_SprayStrength,
		"SetByCaller.Projectile.SprayStrength",
		"Spray strength at this target after distance falloff, from zero to one.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Projectile_ExplosionDistanceRatio,
		"SetByCaller.Projectile.ExplosionDistanceRatio",
		"Radial falloff multiplier evaluated from clamp(1 - ClosestPointDist / Radius, 0, 1).");
}
