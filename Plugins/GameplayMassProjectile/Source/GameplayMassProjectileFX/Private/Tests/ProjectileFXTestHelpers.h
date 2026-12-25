#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "Math/Vector.h"
#include "ProjectileInterfaces.h"
#include "ProjectileTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileFXTestHelpers.generated.h"

class UObject;
class UProjectileLauncherComponent;

/**
 * Hidden transient test actor implementing impact listener, target filter, and audio sink interfaces for FX automation tests.
 */
UCLASS(Transient, Hidden, NotPlaceable)
class AProjectileFXTestListenerActor : public AActor,
	public IProjectileImpactListener,
	public IProjectileTargetFilter,
	public IProjectileImpactAudioSink
{
	GENERATED_BODY()

public:
	AProjectileFXTestListenerActor();

	UPROPERTY()
	TObjectPtr<UProjectileLauncherComponent> LauncherComp{nullptr};

	TArray<EProjectileImpactType> ListenerImpacts;
	TArray<int32> DetonationTargetCounts;
	TArray<FString> DispatchOrderLog;
	TSet<TObjectKey<AActor>> BlockedTargets;
	int32 AudioCallCount{0};
	uint8 LastAudioSurfaceVariant{0};
	uint8 LastAudioCategory{0};

	virtual void OnProjectileImpactNative(const FProjectileImpactEvent& Event) override;
	virtual void OnProjectileDetonationNative(const FProjectileDetonationEvent& Event) override;
	virtual bool ShouldAffectTarget_Implementation(AActor* InstigatorActor, AActor* TargetActor, UObject* SourceObject) const override;
	virtual void OnProjectileImpactAudio_Implementation(const FVector& Location, const FVector& Normal, uint8 SurfaceVariant, uint8 ImpactCategory, float Scale, bool bAuthoritative) override;
};
