#include "ProjectileLauncherComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Math/RandomStream.h"
#include "Math/UnrealMathUtility.h"
#include "MassEntityConfigAsset.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileBeam.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/Casts.h"

UProjectileLauncherComponent::UProjectileLauncherComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UProjectileLauncherComponent::ResolveBeamAim(FVector& Origin, FVector& Direction) const
{
	if (!IsRegistered() || !IsValid(GetOwner()) || GetOwner()->IsActorBeingDestroyed()) return false;
	Origin = GetComponentLocation();
	Direction = GetForwardVector();
	return true;
}

AProjectileBeam* UProjectileLauncherComponent::StartBeam()
{
	return StartBeamWithPayload({});
}

AProjectileBeam* UProjectileLauncherComponent::StartBeamWithPayload(const FInstancedStruct& CustomPayload)
{
	if (auto* Beam{ ActiveBeam.Get() }; Beam && Beam->IsEmitting() && !Beam->IsActorBeingDestroyed()) return Beam;
	FProjectileLaunchRequest Request;
	if (!ResolveBeamAim(Request.Origin, Request.Direction) || !(BeamPulseInterval >= 0.01f)) return nullptr;
	Request.Config = DefaultConfig;
	if (DefaultConfig && SpeedMultiplier > 0.f && !FMath::IsNearlyEqual(SpeedMultiplier, 1.f))
	{
		if (const auto* Core{ Cast<UProjectileCoreTrait>(DefaultConfig->FindTrait(UProjectileCoreTrait::StaticClass())) })
		{
			Request.SpeedOverride = Core->CoreConfig.InitialSpeed * SpeedMultiplier;
		}
	}
	Request.Instigator = GetOwner();
	Request.SourceObject = GetOwner();
	Request.Launcher = this;
	Request.CustomPayload = CustomPayload;
	if (bAutoIgnoreOwner) Request.ActorsToIgnore.Add(GetOwner());
	auto* Beam{ AProjectileBeam::Create(Request, BeamClass, BeamPulseInterval,
		FProjectileBeamAim::CreateUObject(this, &UProjectileLauncherComponent::ResolveBeamAim)) };
	ActiveBeam = Beam;
	if (Beam && !Beam->FirePulse(Request.Origin, Request.Direction, Request.CustomPayload)) Beam->StopBeam();
	return ActiveBeam.Get();
}

AProjectileAreaEffect* UProjectileLauncherComponent::SpawnAreaEffect(FVector Origin)
{
	if (!IsRegistered() || !IsValid(GetOwner()) || !GetOwner()->HasAuthority() || !IsValid(DefaultConfig)) return nullptr;
	const auto* Trait{ Cast<UProjectileAreaEffectTrait>(DefaultConfig->FindTrait(UProjectileAreaEffectTrait::StaticClass())) };
	if (!Trait) return nullptr;
	FProjectileLaunchRequest Request;
	Request.Config = DefaultConfig;
	Request.Origin = Origin;
	Request.Instigator = GetOwner();
	Request.SourceObject = GetOwner();
	Request.Launcher = this;
	return AProjectileAreaEffect::Create(*GetWorld(), Request, Trait->AreaConfig);
}

void UProjectileLauncherComponent::StopBeam()
{
	auto* Beam{ ActiveBeam.Get() };
	ActiveBeam.Reset();
	if (Beam) Beam->StopBeam();
}

void UProjectileLauncherComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopBeam();
	Super::EndPlay(EndPlayReason);
}

FVector UProjectileLauncherComponent::ApplyDeterministicSpread(
	const FVector& BaseDirection,
	float HalfAngleDeg,
	uint32 Seed,
	int32 PelletIndex)
{
	const FVector SafeDir = BaseDirection.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	if (HalfAngleDeg <= KINDA_SMALL_NUMBER)
	{
		return SafeDir;
	}

	const uint32 MixedSeed = Seed ^ (static_cast<uint32>(PelletIndex + 1) * 0x9E3779B9u);
	const FRandomStream Stream(static_cast<int32>(MixedSeed));
	return Stream.VRandCone(SafeDir, FMath::DegreesToRadians(HalfAngleDeg));
}

FProjectileHandle UProjectileLauncherComponent::LaunchProjectile(int32 SpreadSeed)
{
	const TArray<FProjectileHandle> Handles = LaunchBurst(GetForwardVector(), FInstancedStruct{}, SpreadSeed);
	return Handles.IsEmpty() ? FProjectileHandle{} : Handles[0];
}

FProjectileHandle UProjectileLauncherComponent::LaunchTowardLocation(FVector TargetLocation, int32 SpreadSeed)
{
	const FVector AimDir = (TargetLocation - GetComponentLocation()).GetSafeNormal(UE_SMALL_NUMBER, GetForwardVector());
	const TArray<FProjectileHandle> Handles = LaunchBurst(AimDir, FInstancedStruct{}, SpreadSeed);
	return Handles.IsEmpty() ? FProjectileHandle{} : Handles[0];
}

FProjectileHandle UProjectileLauncherComponent::LaunchWithPayload(const FInstancedStruct& CustomPayload, int32 SpreadSeed)
{
	const TArray<FProjectileHandle> Handles = LaunchBurst(GetForwardVector(), CustomPayload, SpreadSeed);
	return Handles.IsEmpty() ? FProjectileHandle{} : Handles[0];
}

TArray<FProjectileHandle> UProjectileLauncherComponent::LaunchBurst(
	FVector AimDirection,
	const FInstancedStruct& CustomPayload,
	int32 SpreadSeed)
{
	TArray<FProjectileHandle> OutHandles;

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem || !DefaultConfig)
	{
		return OutHandles;
	}

	uint32 EffectiveSeed{static_cast<uint32>(SpreadSeed)};
	if (EffectiveSeed == 0)
	{
		EffectiveSeed = NextAutoSeed++;
		if (NextAutoSeed == 0)
		{
			NextAutoSeed = 1;
		}
	}
	const int32 Count = FMath::Max(1, BurstCount);
	OutHandles.Reserve(Count);

	float ComputedSpeedOverride = 0.0f;
	if (SpeedMultiplier > 0.0f && !FMath::IsNearlyEqual(SpeedMultiplier, 1.0f))
	{
		if (const UProjectileCoreTrait* CoreTrait = Cast<UProjectileCoreTrait>(DefaultConfig->FindTrait(UProjectileCoreTrait::StaticClass())))
		{
			ComputedSpeedOverride = CoreTrait->CoreConfig.InitialSpeed * SpeedMultiplier;
		}
	}

	AActor* OwnerActor = GetOwner();
	const FVector Origin = GetComponentLocation();
	const FVector SafeAimDir = AimDirection.GetSafeNormal(UE_SMALL_NUMBER, GetForwardVector());

	bool bUseClientPrediction = false;
	if (Subsystem->IsClientWorld())
	{
		if (OwnerActor)
		{
			if (OwnerActor->GetLocalRole() == ROLE_AutonomousProxy)
			{
				bUseClientPrediction = true;
			}
			else if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
			{
				bUseClientPrediction = OwnerPawn->IsLocallyControlled();
			}
			else if (const APlayerController* OwnerPC = Cast<APlayerController>(OwnerActor))
			{
				bUseClientPrediction = OwnerPC->IsLocalController();
			}
			else if (Subsystem->FindLocalNetComponent(OwnerActor) != nullptr)
			{
				bUseClientPrediction = true;
			}
		}
		else if (Subsystem->FindLocalNetComponent(nullptr) != nullptr)
		{
			bUseClientPrediction = true;
		}
	}

	for (int32 Pellet = 0; Pellet < Count; ++Pellet)
	{
		uint32 PelletSeed{EffectiveSeed};
		if (Pellet > 0)
		{
			PelletSeed = EffectiveSeed ^ (static_cast<uint32>(Pellet) * 0x9E3779B9u);
			if (PelletSeed == 0)
			{
				PelletSeed = 1u;
			}
		}

		FProjectileLaunchRequest Req;
		Req.Config = DefaultConfig;
		Req.Origin = Origin;
		Req.Direction = ApplyDeterministicSpread(SafeAimDir, SpreadHalfAngleDeg, EffectiveSeed, Pellet);
		Req.SpeedOverride = ComputedSpeedOverride;
		Req.Instigator = OwnerActor;
		Req.SourceObject = OwnerActor;
		Req.Launcher = this;
		Req.CustomPayload = CustomPayload;
		Req.GroupTag = GroupTag;
		Req.SpreadSeed = PelletSeed;
		if (bAutoIgnoreOwner && OwnerActor)
		{
			Req.ActorsToIgnore.Add(OwnerActor);
		}

		const FProjectileHandle Handle = bUseClientPrediction
			? Subsystem->LaunchPredictedProjectile(Req)
			: Subsystem->LaunchProjectile(Req);
		if (Handle.IsValid())
		{
			OutHandles.Add(Handle);
		}
	}

	return OutHandles;
}

void UProjectileLauncherComponent::NotifyProjectileImpact(const FProjectileImpactEvent& Event)
{
	if (OnProjectileImpactNative.IsBound())
	{
		OnProjectileImpactNative.Broadcast(Event);
	}
	if (OnProjectileImpact.IsBound())
	{
		OnProjectileImpact.Broadcast(FProjectileImpactEventBP::FromNative(Event));
	}
}

void UProjectileLauncherComponent::NotifyProjectileDetonation(const FProjectileDetonationEvent& Event)
{
	if (OnProjectileDetonationNative.IsBound())
	{
		OnProjectileDetonationNative.Broadcast(Event);
	}
	if (OnProjectileDetonation.IsBound())
	{
		OnProjectileDetonation.Broadcast(FProjectileDetonationEventBP::FromNative(Event));
	}
}
