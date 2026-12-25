#include "ProjectileStickyTrait.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

void UProjectileStickyTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileStickyTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(StickyConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);
	BuildContext.AddFragment<FProjectileAttachmentFragment>();
}
