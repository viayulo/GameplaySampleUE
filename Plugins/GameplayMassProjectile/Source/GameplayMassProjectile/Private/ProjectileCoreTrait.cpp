#include "ProjectileCoreTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectileCoreTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileCoreTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct CoreConfigShared = EntityManager.GetOrCreateConstSharedFragment(CoreConfig);

	BuildContext.AddConstSharedFragment(CoreConfigShared);
	BuildContext.AddFragment<FProjectileKinematicsFragment>();
	BuildContext.AddFragment<FProjectileLifecycleFragment>();
	BuildContext.AddTag<FProjectileFlyingTag>();
}
