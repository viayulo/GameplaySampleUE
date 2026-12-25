#include "ProjectileDetonationTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectileDetonationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileDetonationTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(DetonationConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);
}
