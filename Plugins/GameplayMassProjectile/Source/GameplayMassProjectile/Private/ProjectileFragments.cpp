#include "ProjectileFragments.h"

FProjectileRicochetConfigSharedFragment::FProjectileRicochetConfigSharedFragment()
{
	FProjectileRicochetSurfaceParams DefaultParams{};
	DefaultParams.MaxGrazingAngleDeg = MaxGrazingAngleDeg;
	DefaultParams.SpeedRetention = SpeedRetention;
	DefaultParams.RicochetChance = RicochetChance;
	DefaultParams.DirectionSpreadHalfAngleDeg = DirectionSpreadHalfAngleDeg;

	for (FProjectileRicochetSurfaceParams& Entry : SurfaceParams)
	{
		Entry = DefaultParams;
	}
}

FProjectilePenetrationConfigSharedFragment::FProjectilePenetrationConfigSharedFragment()
{
	for (float& Value : SurfaceResistance)
	{
		Value = 1.0f;
	}
}
