#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GameFramework/Actor.h"
#include "Math/Vector.h"
#include "ProjectileInterfaces.h"
#include "ProjectileTypes.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileNetTestHelpers.generated.h"

class UProjectileLauncherComponent;

/**
 * Helper actor implementing IProjectileLaunchValidator and IProjectileImpactAudioSink
 * for networking automation and multi-world simulation tests.
 */
UCLASS(NotPlaceable)
class AProjectileNetTestActor : public AActor, public IProjectileLaunchValidator, public IProjectileImpactAudioSink
{
	GENERATED_BODY()

public:
	AProjectileNetTestActor();

	UPROPERTY()
	TObjectPtr<UProjectileLauncherComponent> LauncherComp{nullptr};

	UPROPERTY()
	bool bAllowLaunches{true};

	UPROPERTY()
	FString RejectReason{TEXT("ValidatorRejected")};

	TArray<FVector> RecordedAudioLocations;
	int32 AudioCallCount{0};

	virtual bool ValidateProjectileLaunch_Implementation(const FProjectileLaunchRequest& Request, FString& OutRejectReason) const override;
	virtual void OnProjectileImpactAudio_Implementation(
		const FVector& Location,
		const FVector& Normal,
		uint8 SurfaceVariant,
		uint8 ImpactCategory,
		float Scale,
		bool bAuthoritative) override;
};
