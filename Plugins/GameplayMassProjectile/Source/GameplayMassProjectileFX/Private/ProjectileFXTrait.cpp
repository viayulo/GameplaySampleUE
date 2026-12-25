#include "ProjectileFXTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "ProjectileFXFragments.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectileFXTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileFXTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FProjectileFXRoutingSharedFragment RoutingConfig;
	RoutingConfig.BodyMode = BodyMode;
	RoutingConfig.ImpactCategory = ImpactCategory;
	RoutingConfig.MaxFXDistance = MaxFXDistance;
	RoutingConfig.TrailPointsPerFrameMax = TrailPointsPerFrameMax;
	RoutingConfig.TrailStepDistanceCm = TrailStepDistanceCm;
	RoutingConfig.BodyScale = BodyScale;
	RoutingConfig.ImpactScale = ImpactScale;

	for (const TPair<TEnumAsByte<EPhysicalSurface>, uint8>& Pair : SurfaceVariantMap)
	{
		const int32 SurfaceIdx = FMath::Clamp(static_cast<int32>(Pair.Key.GetValue()), 0, 62);
		RoutingConfig.SurfaceVariant[SurfaceIdx] = Pair.Value;
	}

	if (UProjectileFXRegistry* FXRegistry = UWorld::GetSubsystem<UProjectileFXRegistry>(&World))
	{
		RoutingConfig.BodyChannel = FXRegistry->RegisterChannel(BodyNDC, EProjectileNDCChannelKind::Body, MaxBodyEntriesPerFrame);
		RoutingConfig.TrailChannel = FXRegistry->RegisterChannel(TrailNDC, EProjectileNDCChannelKind::Trail, MaxTrailEntriesPerFrame);
		RoutingConfig.ImpactChannel = FXRegistry->RegisterChannel(ImpactNDC, EProjectileNDCChannelKind::Impact, MaxImpactEntriesPerFrame);

		if (BodyMode == EProjectileBodyMode::NDCParticle)
		{
			FXRegistry->RegisterGlobalSystem(RoutingConfig.BodyChannel, BodyNDCSystem);
		}
		if (TrailPointsPerFrameMax > 0)
		{
			FXRegistry->RegisterGlobalSystem(RoutingConfig.TrailChannel, TrailNDCSystem);
		}
	}

	FProjectileFXAssetConfigSharedFragment AssetConfig;
	AssetConfig.BodyNDC = BodyNDC;
	AssetConfig.TrailNDC = TrailNDC;
	AssetConfig.ImpactNDC = ImpactNDC;
	AssetConfig.BodyMesh = BodyMesh;
	AssetConfig.MaterialOverrides = MaterialOverrides;
	AssetConfig.MeshScale = MeshScale;
	AssetConfig.OrientationMode = OrientationMode;
	AssetConfig.MaxBodyEntriesPerFrame = MaxBodyEntriesPerFrame;
	AssetConfig.MaxTrailEntriesPerFrame = MaxTrailEntriesPerFrame;
	AssetConfig.MaxImpactEntriesPerFrame = MaxImpactEntriesPerFrame;

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct RoutingShared = EntityManager.GetOrCreateConstSharedFragment(RoutingConfig);
	const FConstSharedStruct AssetShared = EntityManager.GetOrCreateConstSharedFragment(AssetConfig);

	BuildContext.AddConstSharedFragment(RoutingShared);
	BuildContext.AddConstSharedFragment(AssetShared);
}
