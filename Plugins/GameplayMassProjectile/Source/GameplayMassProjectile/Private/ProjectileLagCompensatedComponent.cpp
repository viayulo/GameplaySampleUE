#include "ProjectileLagCompensatedComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/SphereElem.h"
#include "PhysicsEngine/SphylElem.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/Casts.h"

UProjectileLagCompensatedComponent::UProjectileLagCompensatedComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UProjectileLagCompensatedComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bAutoPopulateFromPhysicsAsset && Hitboxes.IsEmpty())
	{
		PopulateHitboxesFromPhysicsAsset(nullptr);
	}

	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->RegisterLagCompComponent(this);
		}
	}
}

void UProjectileLagCompensatedComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->UnregisterLagCompComponent(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

USceneComponent* UProjectileLagCompensatedComponent::ResolveTargetComponent() const
{
	if (TargetMeshOverride)
	{
		return TargetMeshOverride;
	}

	if (const AActor* OwnerActor = GetOwner())
	{
		if (USkeletalMeshComponent* SkelMesh = OwnerActor->FindComponentByClass<USkeletalMeshComponent>())
		{
			return SkelMesh;
		}
		return OwnerActor->GetRootComponent();
	}

	return nullptr;
}

UPrimitiveComponent* UProjectileLagCompensatedComponent::ResolveTargetPrimitiveComponent() const
{
	return Cast<UPrimitiveComponent>(ResolveTargetComponent());
}

int32 UProjectileLagCompensatedComponent::PopulateHitboxesFromPhysicsAsset(const UPhysicsAsset* PhysicsAsset)
{
	const UPhysicsAsset* AssetToUse = PhysicsAsset;
	if (!AssetToUse)
	{
		if (const USkeletalMeshComponent* SkelMesh = Cast<USkeletalMeshComponent>(ResolveTargetComponent()))
		{
			AssetToUse = SkelMesh->GetPhysicsAsset();
		}
	}

	if (!AssetToUse)
	{
		return 0;
	}

	Hitboxes.Reset();

	for (const TObjectPtr<USkeletalBodySetup>& BodySetupPtr : AssetToUse->SkeletalBodySetups)
	{
		const USkeletalBodySetup* BodySetup = BodySetupPtr.Get();
		if (!BodySetup)
		{
			continue;
		}

		const FKAggregateGeom& AggGeom = BodySetup->AggGeom;

		for (const FKSphereElem& Sphere : AggGeom.SphereElems)
		{
			FProjectileHitboxDesc& Desc = Hitboxes.AddDefaulted_GetRef();
			Desc.Shape = EProjectileHitboxShape::Sphere;
			Desc.BoneName = BodySetup->BoneName;
			Desc.LocalOffset = Sphere.Center;
			Desc.LocalRotation = FRotator::ZeroRotator;
			Desc.Radius = FMath::Max(0.1f, Sphere.Radius);
		}

		for (const FKSphylElem& Sphyl : AggGeom.SphylElems)
		{
			FProjectileHitboxDesc& Desc = Hitboxes.AddDefaulted_GetRef();
			Desc.Shape = EProjectileHitboxShape::Capsule;
			Desc.BoneName = BodySetup->BoneName;
			Desc.LocalOffset = Sphyl.Center;
			Desc.LocalRotation = Sphyl.Rotation;
			Desc.Radius = FMath::Max(0.1f, Sphyl.Radius);
			Desc.HalfLength = FMath::Max(0.0f, Sphyl.Length * 0.5f);
		}

		for (const FKBoxElem& Box : AggGeom.BoxElems)
		{
			FProjectileHitboxDesc& Desc = Hitboxes.AddDefaulted_GetRef();
			Desc.Shape = EProjectileHitboxShape::Box;
			Desc.BoneName = BodySetup->BoneName;
			Desc.LocalOffset = Box.Center;
			Desc.LocalRotation = Box.Rotation;
			Desc.HalfExtents = FVector(
				FMath::Max(0.1f, Box.X * 0.5f),
				FMath::Max(0.1f, Box.Y * 0.5f),
				FMath::Max(0.1f, Box.Z * 0.5f));
		}
	}

	return Hitboxes.Num();
}
