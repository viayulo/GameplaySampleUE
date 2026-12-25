#include "ProjectilePenetrationTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "Math/UnrealMathUtility.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectilePenetrationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectilePenetrationTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FProjectilePenetrationConfigSharedFragment BakedConfig;
	BakedConfig.InitialPower = FMath::Max(0.0f, InitialPower);
	BakedConfig.EnergyLossPerCm = FMath::Max(0.0f, EnergyLossPerCm);
	BakedConfig.MinExitSpeed = FMath::Max(0.0f, MinExitSpeed);
	BakedConfig.MaxProbeThicknessCm = FMath::Max(1.0f, MaxProbeThicknessCm);

	const float ClampedDefault = FMath::Max(0.0f, DefaultSurfaceResistance);
	for (float& Value : BakedConfig.SurfaceResistance)
	{
		Value = ClampedDefault;
	}

	for (const TPair<TEnumAsByte<EPhysicalSurface>, float>& Pair : SurfaceResistanceOverrides)
	{
		const int32 SurfaceIdx = static_cast<int32>(Pair.Key.GetValue());
		if (SurfaceIdx >= 0 && SurfaceIdx < FProjectilePenetrationConfigSharedFragment::NumSurfaceTypes)
		{
			BakedConfig.SurfaceResistance[SurfaceIdx] = FMath::Max(0.0f, Pair.Value);
		}
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(BakedConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);

	FProjectilePenetrationStateFragment& State = BuildContext.AddFragment_GetRef<FProjectilePenetrationStateFragment>();
	State.RemainingPower = BakedConfig.InitialPower;
	State.PenetrationCount = 0;
	State.NextRecentHitSlot = 0;
	State.RecentHits[0].Reset();
	State.RecentHits[1].Reset();
}
