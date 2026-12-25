#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/Interface.h"
#include "ProjectileInterfaces.generated.h"

class AActor;
class UObject;

class UProjectileNetComponent;
struct FProjectileNetLaunch;

enum class [[nodiscard("Only Accept permits the launch. Defer leaves the decision pending.")]] EProjectileServerAuthDecision : uint8
{
	Accept,
	Reject,
	Defer
};

struct FProjectileAuthoritativeLaunchParams
{
	FProjectileLaunchRequest Request;
	float PelletSpreadHalfAngleDeg{ 0.0f };
	uint8 PelletCount{ 1 };
	bool bIdenticalRetry{ false };
};

// CONTRACT: Authorization is provisional. Only a completely reserved batch consumes a shot.
class IProjectileServerLaunchAuthorizer
{
public:
	virtual ~IProjectileServerLaunchAuthorizer() = default;
	virtual EProjectileServerAuthDecision AuthorizeServerLaunch(UProjectileNetComponent& Source, AActor* Shooter,
		const FProjectileNetLaunch& Launch, FProjectileAuthoritativeLaunchParams& OutParams, FString& OutReason) = 0;
	virtual void CommitServerLaunch(UProjectileNetComponent& Source, AActor* Shooter,
		const FProjectileNetLaunch& Launch, uint32 FirstNetworkId) = 0;
};

/**
 * Interface implemented by weapons, abilities, or SourceObjects that listen directly
 * for projectile impact and detonation events dispatched from their launches.
 */
UINTERFACE(MinimalAPI, Blueprintable)
class UProjectileImpactListener : public UInterface
{
	GENERATED_BODY()
};

class GAMEPLAYMASSPROJECTILE_API IProjectileImpactListener
{
	GENERATED_BODY()

public:
	/** Called on the game thread when a projectile associated with this listener hits, ricochets, penetrates, sticks, or expires. */
	UFUNCTION(BlueprintNativeEvent, Category="Projectile")
	void OnProjectileImpact(const FProjectileImpactEventBP& Event);

	/** Called on the game thread when a projectile associated with this listener detonates radially. */
	UFUNCTION(BlueprintNativeEvent, Category="Projectile")
	void OnProjectileDetonation(const FProjectileDetonationEventBP& Event);

	/** Native zero-copy fast path for C++ impact listeners. Default forwards to BlueprintNativeEvent Execute_OnProjectileImpact. */
	virtual void OnProjectileImpactNative(const FProjectileImpactEvent& Event);

	/** Native zero-copy fast path for C++ detonation listeners. Default forwards to BlueprintNativeEvent Execute_OnProjectileDetonation. */
	virtual void OnProjectileDetonationNative(const FProjectileDetonationEvent& Event);
};

/**
 * Server-side interface approving or rejecting projectile launch requests (ammo, cooldown, rate checks).
 */
UINTERFACE(MinimalAPI, Blueprintable)
class UProjectileLaunchValidator : public UInterface
{
	GENERATED_BODY()
};

class GAMEPLAYMASSPROJECTILE_API IProjectileLaunchValidator
{
	GENERATED_BODY()

public:
	/** Returns true if the requested launch is permitted; outputs a diagnostic reason on rejection. */
	UFUNCTION(BlueprintNativeEvent, Category="Projectile")
	[[nodiscard]] bool ValidateProjectileLaunch(const FProjectileLaunchRequest& Request, FString& OutRejectReason) const;
	[[nodiscard]] virtual bool ValidateProjectileLaunch_Implementation(const FProjectileLaunchRequest& Request, FString& OutRejectReason) const
	{
		return true;
	}
};

/**
 * Team/allegiance filter queried before applying gameplay damage or radial detonation results.
 * Does not alter physical collision traces.
 */
UINTERFACE(MinimalAPI, Blueprintable)
class UProjectileTargetFilter : public UInterface
{
	GENERATED_BODY()
};

class GAMEPLAYMASSPROJECTILE_API IProjectileTargetFilter
{
	GENERATED_BODY()

public:
	/** Returns true if TargetActor may be affected by Instigator/SourceObject's projectile impact or detonation. */
	UFUNCTION(BlueprintNativeEvent, Category="Projectile")
	[[nodiscard]] bool ShouldAffectTarget(AActor* Instigator, AActor* TargetActor, UObject* SourceObject) const;
	[[nodiscard]] virtual bool ShouldAffectTarget_Implementation(AActor* Instigator, AActor* TargetActor, UObject* SourceObject) const
	{
		return true;
	}
};

/**
 * Optional audio sink notified on the game thread for each batched surface impact FX entry.
 */
UINTERFACE(MinimalAPI, Blueprintable)
class UProjectileImpactAudioSink : public UInterface
{
	GENERATED_BODY()
};

class GAMEPLAYMASSPROJECTILE_API IProjectileImpactAudioSink
{
	GENERATED_BODY()

public:
	/** Dispatches impact audio metadata corresponding to a flushed impact FX event. */
	UFUNCTION(BlueprintNativeEvent, Category="Projectile|FX")
	void OnProjectileImpactAudio(const FVector& Location, const FVector& Normal, uint8 SurfaceVariant, uint8 ImpactCategory, float Scale, bool bAuthoritative);
};
