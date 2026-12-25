#include "ProjectileGuidanceTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectileGuidanceTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileGuidanceTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(GuidanceConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);
	BuildContext.AddFragment<FProjectileGuidanceStateFragment>();
	BuildContext.AddFragment<FProjectileGuidanceTargetRefFragment>();
}
