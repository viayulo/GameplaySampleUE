#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Engine/EngineTypes.h"
#include "Engine/TimerHandle.h"
#include "GameFramework/Actor.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/ObjectPtr.h"
#include "SimpleProjectileLauncherActor.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class UProjectileLauncherComponent;

/*
 * USAGE: Launching a Simple Projectile with GameplayMassProjectile
 *
 * 1. Using this Actor (ASimpleProjectileLauncherActor)
 *    - Place ASimpleProjectileLauncherActor (or a Blueprint subclass) in a level.
 *    - Select LauncherComponent -> Details -> Projectile -> Launcher -> Default Config
 *      and assign a UMassEntityConfigAsset that contains at least UProjectileCoreTrait
 *      (e.g. /GameplayMassProjectile/Samples/Configs/P_Simple; enable
 *      "Show Plugin Content" in the Content Browser picker if hidden).
 *    - Adjust bFireOnBeginPlay (default true) and FireInterval (default 1.0s; 0 = single shot),
 *      or call FireOnce() / FireAtLocation(TargetLocation) from Blueprint or C++.
 *    - If your config asset has no UProjectileFXTrait, run `mp.Debug.Draw 1` in the console
 *      during PIE to draw projectile flight segments. Impact logs appear under LogMassProjectile.
 *
 * 2. Blueprint Alternative (Blank Actor + UProjectileLauncherComponent)
 *    - Open any blank Actor Blueprint -> Components panel -> + Add -> "Projectile Launcher"
 *      (UProjectileLauncherComponent). It fires along its Forward (+X) vector.
 *    - Select the component -> Details -> Projectile -> Launcher -> Default Config
 *      and assign your UMassEntityConfigAsset (e.g. P_Simple).
 *      Optionally tune BurstCount, SpreadHalfAngleDeg, SpeedMultiplier, and bAutoIgnoreOwner.
 *    - In the Event Graph, drag off the Projectile Launcher component and call
 *      "Launch Projectile" (Category: Projectile | Launcher), "Launch Toward Location",
 *      or "Launch Burst".
 *    - (Optional) Handle impacts via Details -> Events -> + On Projectile Impact
 *      (FProjectileImpactEventBP), or by implementing IProjectileImpactListener on the Actor.
 *
 * 3. Direct Subsystem Call (No UProjectileLauncherComponent Needed)
 *    - Blueprint:
 *      Get "Projectile World Subsystem" -> call "Launch Projectile" (FProjectileLaunchRequest)
 *      with Config, Origin, Direction, and Instigator set.
 *    - C++ (include "ProjectileWorldSubsystem.h"):
 *      if (UProjectileWorldSubsystem* Subsys = GetWorld()->GetSubsystem<UProjectileWorldSubsystem>())
 *      {
 *          FProjectileLaunchRequest Request{};
 *          Request.Config = MyProjectileConfig; // UMassEntityConfigAsset*
 *          Request.Origin = GetActorLocation();
 *          Request.Direction = GetActorForwardVector();
 *          Request.Instigator = this;
 *          Request.ActorsToIgnore.Add(this);
 *          Subsys->LaunchProjectile(Request);
 *      }
 *
 * 4. Multiplayer Note
 *    - For networked launches with client prediction and server validation, register your
 *      UMassEntityConfigAsset in Project Settings -> Projectile Net Config Registry
 *      (UProjectileNetConfigRegistry) or run `mp.Editor.RegenerateNetRegistry` in the Editor.
 */

/**
 * Minimal example Actor demonstrating how to launch Mass projectiles using
 * UProjectileLauncherComponent and listen for native impact events.
 */
UCLASS()
class UE_API ASimpleProjectileLauncherActor : public AActor
{
	GENERATED_BODY()

public:
	ASimpleProjectileLauncherActor();

	/** Launcher component serving as the muzzle origin and forward (+X) aim direction. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Projectile|Example")
	TObjectPtr<UProjectileLauncherComponent> LauncherComponent = nullptr;

	/** Fires a projectile on BeginPlay and repeats on FireInterval when > 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Example")
	bool bFireOnBeginPlay = true;

	/** Interval in seconds between automatic shots when bFireOnBeginPlay is enabled (0 = single shot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Example", meta=(ClampMin="0.0", Units="s"))
	float FireInterval = 1.0f;

	/** Launches a single projectile burst along LauncherComponent's forward direction. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Example")
	FProjectileHandle FireOnce();

	/** Launches a single projectile burst aimed toward TargetLocation. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Example")
	FProjectileHandle FireAtLocation(FVector TargetLocation);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandleFireTimer();
	void HandleProjectileImpact(const FProjectileImpactEvent& Event);

	FTimerHandle FireTimerHandle{};
	FDelegateHandle ImpactDelegateHandle{};
};

#undef UE_API
