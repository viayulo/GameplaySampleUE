#include "SimpleProjectileLauncherActor.h"

#include "Engine/World.h"
#include "Logging/StructuredLog.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileLog.h"
#include "TimerManager.h"
#include "UObject/Class.h"

ASimpleProjectileLauncherActor::ASimpleProjectileLauncherActor()
{
	PrimaryActorTick.bCanEverTick = false;

	LauncherComponent = CreateDefaultSubobject<UProjectileLauncherComponent>(TEXT("LauncherComponent"));
	SetRootComponent(LauncherComponent);
}

void ASimpleProjectileLauncherActor::BeginPlay()
{
	Super::BeginPlay();

	if (LauncherComponent)
	{
		ImpactDelegateHandle = LauncherComponent->OnProjectileImpactNative.AddUObject(
			this,
			&ThisClass::HandleProjectileImpact);
	}

	if (bFireOnBeginPlay)
	{
		(void)FireOnce();

		if (FireInterval > 0.0f)
		{
			GetWorldTimerManager().SetTimer(
				FireTimerHandle,
				this,
				&ThisClass::HandleFireTimer,
				FireInterval,
				true);
		}
	}
}

void ASimpleProjectileLauncherActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(FireTimerHandle);

	if (LauncherComponent && ImpactDelegateHandle.IsValid())
	{
		LauncherComponent->OnProjectileImpactNative.Remove(ImpactDelegateHandle);
		ImpactDelegateHandle.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

FProjectileHandle ASimpleProjectileLauncherActor::FireOnce()
{
	if (!LauncherComponent || !LauncherComponent->DefaultConfig)
	{
		UE_LOGFMT(
			LogMassProjectile,
			Warning,
			"{Actor}: Assign LauncherComponent->DefaultConfig before firing.",
			GetName());
		return FProjectileHandle{};
	}

	return LauncherComponent->LaunchProjectile();
}

FProjectileHandle ASimpleProjectileLauncherActor::FireAtLocation(FVector TargetLocation)
{
	if (!LauncherComponent || !LauncherComponent->DefaultConfig)
	{
		UE_LOGFMT(
			LogMassProjectile,
			Warning,
			"{Actor}: Assign LauncherComponent->DefaultConfig before firing.",
			GetName());
		return FProjectileHandle{};
	}

	return LauncherComponent->LaunchTowardLocation(TargetLocation);
}

void ASimpleProjectileLauncherActor::HandleFireTimer()
{
	(void)FireOnce();
}

void ASimpleProjectileLauncherActor::HandleProjectileImpact(const FProjectileImpactEvent& Event)
{
	const AActor* HitActor = Event.Hit.GetActor();
	const FString HitName = HitActor ? HitActor->GetName() : TEXT("None");
	const FString ImpactTypeName = UEnum::GetValueAsString(Event.ImpactType);

	UE_LOGFMT(
		LogMassProjectile,
		Log,
		"{Actor}: Projectile {Handle} impact ({ImpactType}) on {HitActor} at {Location}",
		GetName(),
		Event.Handle.ToString(),
		ImpactTypeName,
		HitName,
		Event.Hit.ImpactPoint.ToString());
}
