#include "ProjectileRicochetTrait.h"
#include "Engine/World.h"
#include "Logging/StructuredLog.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "Math/RandomStream.h"
#include "Math/UnrealMathUtility.h"
#include "ProjectileLog.h"
#include "StructUtils/SharedStruct.h"

namespace UE::MassProjectile::Ricochet::Private
{
	static constexpr uint32 ChanceDomainSalt{0xA5B35705u};
	static constexpr uint32 DirectionDomainSalt{0x6C8E9CF5u};
	static constexpr double MinOutgoingNormalDot{1e-3};

	[[nodiscard]] static uint32 HashRicochetSubSeed(uint32 SpreadSeed, uint32 AttemptIndex, uint32 DomainSalt)
	{
		// MurmurHash3 32-bit finalizer gives full avalanche even for small sequential seeds (0, 1, 2, ...).
		uint32 Hash{SpreadSeed};
		Hash ^= (AttemptIndex + 1u) * 0x9E3779B9u;
		Hash ^= DomainSalt;
		Hash ^= Hash >> 16;
		Hash *= 0x85EBCA6Bu;
		Hash ^= Hash >> 13;
		Hash *= 0xC2B2AE35u;
		Hash ^= Hash >> 16;
		return Hash;
	}
}

void UProjectileRicochetTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOGFMT(LogMassProjectile, Error, "UProjectileRicochetTrait::BuildTemplate failed: UMassEntitySubsystem missing.");
		return;
	}

	FProjectileRicochetConfigSharedFragment BakedConfig{RicochetConfig};
	BakedConfig.MaxGrazingAngleDeg = FMath::Clamp(BakedConfig.MaxGrazingAngleDeg, 0.0f, 90.0f);
	BakedConfig.SpeedRetention = FMath::Clamp(BakedConfig.SpeedRetention, 0.0f, 1.0f);
	BakedConfig.RicochetChance = FMath::Clamp(BakedConfig.RicochetChance, 0.0f, 1.0f);
	BakedConfig.DirectionSpreadHalfAngleDeg = FMath::Clamp(BakedConfig.DirectionSpreadHalfAngleDeg, 0.0f, 90.0f);

	FProjectileRicochetSurfaceParams BaseSurfaceParams{};
	BaseSurfaceParams.MaxGrazingAngleDeg = BakedConfig.MaxGrazingAngleDeg;
	BaseSurfaceParams.SpeedRetention = BakedConfig.SpeedRetention;
	BaseSurfaceParams.RicochetChance = BakedConfig.RicochetChance;
	BaseSurfaceParams.DirectionSpreadHalfAngleDeg = BakedConfig.DirectionSpreadHalfAngleDeg;

	for (FProjectileRicochetSurfaceParams& Entry : BakedConfig.SurfaceParams)
	{
		Entry = BaseSurfaceParams;
	}

	for (const TPair<TEnumAsByte<EPhysicalSurface>, FProjectileRicochetSurfaceOverride>& Pair : SurfaceOverrides)
	{
		const int32 SurfaceIdx{static_cast<int32>(Pair.Key.GetValue())};
		if (SurfaceIdx >= 0 && SurfaceIdx < FProjectileRicochetConfigSharedFragment::NumSurfaceTypes)
		{
			FProjectileRicochetSurfaceParams& Entry{BakedConfig.SurfaceParams[SurfaceIdx]};
			const FProjectileRicochetSurfaceOverride& Override{Pair.Value};
			if (Override.bOverrideMaxGrazingAngle)
			{
				Entry.MaxGrazingAngleDeg = FMath::Clamp(Override.MaxGrazingAngleDeg, 0.0f, 90.0f);
			}
			if (Override.bOverrideSpeedRetention)
			{
				Entry.SpeedRetention = FMath::Clamp(Override.SpeedRetention, 0.0f, 1.0f);
			}
			if (Override.bOverrideRicochetChance)
			{
				Entry.RicochetChance = FMath::Clamp(Override.RicochetChance, 0.0f, 1.0f);
			}
			if (Override.bOverrideDirectionSpread)
			{
				Entry.DirectionSpreadHalfAngleDeg = FMath::Clamp(Override.DirectionSpreadHalfAngleDeg, 0.0f, 90.0f);
			}
		}
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(BakedConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);

	FProjectileRicochetStateFragment& State = BuildContext.AddFragment_GetRef<FProjectileRicochetStateFragment>();
	State.Seed = 0;
	State.AttemptCount = 0;
	State.RemainingBounces = BakedConfig.MaxBounces;
}

uint32 UProjectileRicochetTrait::ComputeDeterministicRicochetSeed(uint32 SpreadSeed, uint32 AttemptIndex)
{
	return UE::MassProjectile::Ricochet::Private::HashRicochetSubSeed(
		SpreadSeed,
		AttemptIndex,
		UE::MassProjectile::Ricochet::Private::ChanceDomainSalt);
}

bool UProjectileRicochetTrait::RollDeterministicRicochetChance(float RicochetChance, uint32 SpreadSeed, uint32 AttemptIndex)
{
	const float ClampedChance{FMath::Clamp(RicochetChance, 0.0f, 1.0f)};
	if (ClampedChance <= 0.0f)
	{
		return false;
	}
	if (ClampedChance >= 1.0f)
	{
		return true;
	}

	const uint32 ChanceSeed{ComputeDeterministicRicochetSeed(SpreadSeed, AttemptIndex)};
	const FRandomStream Stream{static_cast<int32>(ChanceSeed)};
	return Stream.GetFraction() < ClampedChance;
}

FVector UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(
	const FVector& ReflectedDirection,
	const FVector& SurfaceNormal,
	float SpreadHalfAngleDeg,
	uint32 SpreadSeed,
	uint32 AttemptIndex)
{
	const FVector SafeReflected{ReflectedDirection.GetSafeNormal()};
	if (SafeReflected.IsNearlyZero())
	{
		return FVector::ZeroVector;
	}

	const float ClampedHalfAngleDeg{FMath::Clamp(SpreadHalfAngleDeg, 0.0f, 90.0f)};
	if (ClampedHalfAngleDeg <= KINDA_SMALL_NUMBER)
	{
		return SafeReflected;
	}

	const uint32 DirSeed{UE::MassProjectile::Ricochet::Private::HashRicochetSubSeed(
		SpreadSeed,
		AttemptIndex,
		UE::MassProjectile::Ricochet::Private::DirectionDomainSalt)};
	const FRandomStream Stream{static_cast<int32>(DirSeed)};
	FVector PerturbedDir{Stream.VRandCone(SafeReflected, FMath::DegreesToRadians(ClampedHalfAngleDeg))};

	const FVector SafeNormal{SurfaceNormal.GetSafeNormal()};
	if (!SafeNormal.IsNearlyZero())
	{
		const double NormalDot{FVector::DotProduct(PerturbedDir, SafeNormal)};
		if (NormalDot < 0.0)
		{
			// Reflect back across the surface tangent plane so deflection stays outgoing and within SpreadHalfAngleDeg.
			PerturbedDir = (PerturbedDir - 2.0 * NormalDot * SafeNormal).GetSafeNormal(UE_SMALL_NUMBER, SafeNormal);
		}

		const double OutgoingDot{FVector::DotProduct(PerturbedDir, SafeNormal)};
		if (OutgoingDot < UE::MassProjectile::Ricochet::Private::MinOutgoingNormalDot)
		{
			PerturbedDir = (PerturbedDir + (UE::MassProjectile::Ricochet::Private::MinOutgoingNormalDot - OutgoingDot) * SafeNormal)
				.GetSafeNormal(UE_SMALL_NUMBER, SafeNormal);
		}
	}

	return PerturbedDir;
}
