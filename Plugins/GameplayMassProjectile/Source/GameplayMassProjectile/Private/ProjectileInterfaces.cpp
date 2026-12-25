#include "ProjectileInterfaces.h"
#include "Templates/Casts.h"
#include "UObject/Object.h"

void IProjectileImpactListener::OnProjectileImpactNative(const FProjectileImpactEvent& Event)
{
	if (UObject* Obj = Cast<UObject>(this))
	{
		IProjectileImpactListener::Execute_OnProjectileImpact(Obj, FProjectileImpactEventBP::FromNative(Event));
	}
}

void IProjectileImpactListener::OnProjectileDetonationNative(const FProjectileDetonationEvent& Event)
{
	if (UObject* Obj = Cast<UObject>(this))
	{
		IProjectileImpactListener::Execute_OnProjectileDetonation(Obj, FProjectileDetonationEventBP::FromNative(Event));
	}
}
