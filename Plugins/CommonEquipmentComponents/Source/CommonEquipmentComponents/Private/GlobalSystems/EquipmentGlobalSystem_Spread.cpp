#include "GlobalSystems/EquipmentGlobalSystem_Spread.h"

#include "EquipmentGameplayTags.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/PrimitiveComponent.h"
#include "GlobalSystems/EquipmentShotComponentBinding.h"
#include "CollisionQueryParams.h"
#include "Components/ActorComponent.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Components/SceneComponent.h"
#include "Containers/Set.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentShot.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Spread/EquipmentSpread.h"
#include "Spread/EquipmentSpreadMath.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "Templates/Casts.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Spread)

namespace UE::Equipment::Spread
{
	[[nodiscard]] static const UEquipmentSpreadProfile& GetProfile(const FEquipmentComponent_Spread& Component)
	{
		return Component.Profile ? *Component.Profile : *GetDefault<UEquipmentSpreadProfile>();
	}

	[[nodiscard]] static bool IsAiming(const APawn& Pawn, const FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return false;
		}
		if (const IGameplayTagAssetInterface* Tags{ Cast<IGameplayTagAssetInterface>(&Pawn) };
			Tags && Tags->HasMatchingGameplayTag(Tag))
		{
			return true;
		}
		for (const UActorComponent* Component : Pawn.GetComponents())
		{
			if (const IGameplayTagAssetInterface* Tags{ Cast<IGameplayTagAssetInterface>(Component) };
				Tags && Tags->HasMatchingGameplayTag(Tag))
			{
				return true;
			}
		}
		return false;
	}

	[[nodiscard]] static bool FindMuzzle(const AActor* Actor, const FName Socket, FVector& Location)
	{
		if (IsValid(Actor) && !Socket.IsNone())
		{
			const USceneComponent* NamedComponent{ nullptr };
			for (const UActorComponent* Component : Actor->GetComponents())
			{
				const USceneComponent* const Scene{ Cast<USceneComponent>(Component) };
				if (!IsValid(Scene) || !Scene->IsRegistered())
				{
					continue;
				}
				if (Scene->DoesSocketExist(Socket))
				{
					Location = Scene->GetSocketLocation(Socket);
					return true;
				}
				if (Scene->GetFName() == Socket)
				{
					NamedComponent = Scene;
				}
			}
			if (NamedComponent)
			{
				Location = NamedComponent->GetComponentLocation();
				return true;
			}
		}
		return false;
	}

	[[nodiscard]] static FVector SafeAnchor(const APawn& Pawn, float ProbeRadius)
	{
		const auto* Primitive{ Cast<UPrimitiveComponent>(Pawn.GetRootComponent()) };
		const FVector Eye{ Pawn.GetPawnViewLocation() };
		if (const auto* Capsule{ Cast<UCapsuleComponent>(Primitive) })
		{
			const FVector Axis{ Capsule->GetUpVector() };
			const FVector Center{ Capsule->GetComponentLocation() };
			const double Half{ Capsule->GetScaledCapsuleHalfHeight_WithoutHemisphere() };
			const FVector Nearest{ Center + Axis * FMath::Clamp((Eye - Center).Dot(Axis), -Half, Half) };
			return Nearest + (Eye - Nearest).GetClampedToMaxSize(FMath::Max(0.0f, Capsule->GetScaledCapsuleRadius() - ProbeRadius));
		}
		FVector Closest;
		return Primitive && Primitive->GetClosestPointOnCollision(Eye, Closest) == 0.0f ? Eye : Pawn.GetActorLocation();
	}

	[[nodiscard]] static bool TryPartSocket(const UEquipmentInstance& Node, FName Socket, FVector& Out)
	{
		const auto* Def{ Node.GetDefinition() };
		for (int32 Index{}; Def && Index < Def->GetNumComponents(); ++Index)
		{
			const auto* System{ Node.GetResolvedGlobalSystem(Index) };
			if (const auto* Provider{ System ? System->AsSocketProvider() : nullptr };
				Provider && Provider->TryGetSocketLocation(Node, Socket, Out))
			{
				return true;
			}
		}
		return false;
	}

	[[nodiscard]] static bool ResolveMuzzle(const UEquipmentInstance& Instance, FGameplayTag Channel, const AActor& Reference, FVector& Out)
	{
		for (const auto& Candidate : Instance.GetPartitionCandidates(FEquipmentComponent_Muzzle::StaticStruct()))
		{
			auto* Node{ Candidate.Source.Get() };
			const auto* Def{ Node ? Node->GetDefinition() : nullptr };
			const auto* Muzzle{ Def ? Def->GetComponentAt(Candidate.ComponentIndex).GetPtr<FEquipmentComponent_Muzzle>() : nullptr };
			if (!Muzzle || Muzzle->MuzzleChannelTag != Channel)
			{
				continue;
			}
			// Mesh streaming and cosmetic swaps do not change the partition. Sample the live socket now.
			if (TryPartSocket(*Node, Muzzle->SocketName, Out))
			{
				return true;
			}
			const FVector Local{ Node->GetAuthoredPositionInRootSpace(Muzzle->AuthoredRelativeTransform.GetLocation()) };
			Out = Reference.GetActorTransform().TransformPosition(Local);
			return true;
		}
		return false;
	}

}

void UEquipmentShotSolver_Common::ResolveShot(const UEquipmentInstance& Instance, const FEquipmentShotSettings& Settings,
	FEquipmentShotSolution& Shot) const
{
	using namespace UE::Equipment::Spread;
	APawn* const Pawn{ Instance.GetOwnerPawn() };
	UWorld* const World{ Instance.GetWorld() };
	if (!IsValid(Pawn) || !World || !FMath::IsFinite(Settings.TraceRange) || Settings.TraceRange <= 0.0f
		|| !FMath::IsFinite(Settings.ClearanceRadiusCm) || Settings.ClearanceRadiusCm < 0.0f
		|| !FMath::IsFinite(Settings.MinConvergenceDistCm) || Settings.MinConvergenceDistCm < 0.0f
		|| !(Settings.MaxDeflectionDegrees >= 0.0f && Settings.MaxDeflectionDegrees <= 89.0f))
	{
		return;
	}

	// The host owns the prediction history. A modifier can supply tuning or the only spread state.
	int32 Seed{};
	const UE::Equipment::TShotComponentBinding<FEquipmentComponent_Spread> Binding{ Instance };
	if (const auto* Component{ Binding.Tuning })
	{
		const auto* Rep{ Binding.StateOwner->GetReplicatedStateView(Binding.StateIndex).GetPtr<FComponentState_Spread>() };
		if (!Rep || !Rep->Seed)
		{
			return;
		}
		const double Now{ Instance.GetShotTime() };
		const auto& Profile{ GetProfile(*Component) };
		const auto State{ Effective(*Rep, Instance.GetShotState(), Instance.GetShotPrediction(), Profile, Now) };
		Seed = State.Seed;
		const float Base{ FMath::Max(0.0f, Instance.EvaluateStat(EquipmentTags::Stat_Spread_Base, Profile.BaseSpreadAngle)) };
		const float Max{ FMath::Max(Base, Instance.EvaluateStat(EquipmentTags::Stat_Spread_Max, Profile.MaxSpreadAngle)) };
		const float Range{ Max - Base };
		const float Bloom{ Angle(State, Profile, Now, false, false) - Profile.BaseSpreadAngle };
		const float Aim{ IsAiming(*Pawn, Component->AimingTag) ? Instance.EvaluateStat(EquipmentTags::Stat_Spread_ADS, Profile.ADSMultiplier) : 1.0f };
		const float Move{ Pawn->GetVelocity().SizeSquared2D() > 1.0 ? Profile.MovementMultiplier : 1.0f };
		Shot.SpreadAngle = FMath::Clamp((Base + FMath::Clamp(Bloom, 0.0f, Range)) * Aim * Move, 0.0f, MaxHalfAngleDegrees);
		Shot.NormalizedSpread = Range > UE_SMALL_NUMBER
			? FMath::Clamp((Shot.SpreadAngle - Base) / Range, 0.0f, 1.0f) : 0.0f;
	}

	FVector Eye{ Pawn->GetPawnViewLocation() };
	FRotator View{ Pawn->GetBaseAimRotation() };
	if (const APlayerController* Player{ Pawn->GetController<APlayerController>() }; Player && Player->GetViewTarget() == Pawn)
	{
		Player->GetPlayerViewPoint(Eye, View);
	}
	Shot.Origin = Eye;
	Shot.Direction = Shot.SpreadAngle > 0.0f ? Direction(View, Seed, Shot.ShotSequence, Shot.SpreadAngle) : View.Vector();
	Shot.EndPoint = Eye + Shot.Direction * FMath::Max(Settings.TraceRange, 1.0f);

	AActor* const Weapon{ Instance.GetRootInstance()->GetPrimaryVisualActor() };
	FCollisionQueryParams Query{ SCENE_QUERY_STAT(EquipmentSpread), false, Pawn };
	if (IsValid(Weapon))
	{
		Query.AddIgnoredActor(Weapon);
	}
	if (World->LineTraceSingleByChannel(Shot.Hit, Eye, Shot.EndPoint, Settings.TraceChannel, Query))
	{
		Shot.EndPoint = Shot.Hit.ImpactPoint;
	}
	Shot.bValid = true;

	FEquipmentProjectileTraceParams Projectile;
	const bool bProjectile{ Instance.QueryProjectileTraceParams(Projectile) };
	Shot.EffectiveSweepRadiusCm = FMath::Max(Settings.ClearanceRadiusCm, Projectile.ProbeRadiusCm);
	Shot.EffectiveTraceChannel = bProjectile ? Projectile.TraceChannel : Settings.TraceChannel.GetValue();
	Shot.SafeAnchor = SafeAnchor(*Pawn, Shot.EffectiveSweepRadiusCm);
	FVector Muzzle;
	Shot.bHasMuzzle = ResolveMuzzle(Instance, Settings.MuzzleChannelTag, IsValid(Weapon) ? *Weapon : *Pawn, Muzzle)
		|| FindMuzzle(Weapon, Settings.MuzzleSocket, Muzzle) || FindMuzzle(Pawn, Settings.MuzzleSocket, Muzzle);
	if (!Shot.bHasMuzzle && !bProjectile)
	{
		return;
	}
	const auto Sweep{ [&](FHitResult& Hit, const FVector& Start, const FVector& End)
	{
		return Shot.EffectiveSweepRadiusCm > UE_SMALL_NUMBER
			? World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Shot.EffectiveTraceChannel,
				FCollisionShape::MakeSphere(Shot.EffectiveSweepRadiusCm), Query)
			: World->LineTraceSingleByChannel(Hit, Start, End, Shot.EffectiveTraceChannel, Query);
	} };
	const FVector AimPoint{ Shot.EndPoint };
	const FVector Spread{ Shot.Direction };
	Shot.Origin = Shot.bHasMuzzle ? Muzzle : Shot.SafeAnchor;
	FHitResult Clearance;
	if (Sweep(Clearance, Shot.SafeAnchor, Shot.Origin))
	{
		Shot.bWasPulledBackFromObstruction = true;
		Shot.bIsMuzzleObstructed = true;
		if (Clearance.bStartPenetrating)
		{
			Shot.Hit = Clearance;
			Shot.EndPoint = Shot.Origin = Shot.SafeAnchor;
			Shot.bValid = false;
			return;
		}
		Shot.Origin = Shot.SafeAnchor + (Shot.Origin - Shot.SafeAnchor).GetSafeNormal() * FMath::Max(0.0f, Clearance.Distance - 1.0f);
	}
	const FVector Delta{ AimPoint - Shot.Origin };
	if (Delta.Dot(Spread) <= 0.0 || Delta.Size() < Settings.MinConvergenceDistCm)
	{
		Shot.Origin = Shot.SafeAnchor;
		Shot.bIsMuzzleObstructed = true;
		Shot.bWasPulledBackFromObstruction = true;
	}
	else
	{
		const auto Desired{ Delta.GetSafeNormal() };
		const double Limit{ FMath::DegreesToRadians(static_cast<double>(Settings.MaxDeflectionDegrees)) };
		const double AngleRad{ FMath::Acos(FMath::Clamp(Desired.Dot(Spread), -1.0, 1.0)) };
		Shot.Direction = AngleRad > Limit ? Spread.RotateAngleAxisRad(Limit, Spread.Cross(Desired).GetSafeNormal()) : Desired;
	}
	const double Distance{ FMath::Max((AimPoint - Shot.Origin).Size() + 1.0, static_cast<double>(Settings.TraceRange)) };
	Shot.EndPoint = Shot.Origin + Shot.Direction * Distance;
	Shot.Hit = {};
	if (Sweep(Shot.Hit, Shot.Origin, Shot.EndPoint))
	{
		Shot.bIsMuzzleObstructed |= Shot.Hit.bStartPenetrating
			|| (Shot.Hit.Distance + Shot.EffectiveSweepRadiusCm + 1.0 < (AimPoint - Shot.Origin).Size());
		Shot.EndPoint = Shot.Hit.ImpactPoint;
		Shot.bValid = !Shot.Hit.bStartPenetrating;
	}
}

void UEquipmentGlobalSystem_Spread::OnShotExecuted(UEquipmentInstance& Host, const double Now) const
{
	if (!Host.HasAuthority())
	{
		return;
	}
	const UE::Equipment::TShotComponentBinding<FEquipmentComponent_Spread> Binding{ Host };
	if (!Binding.Tuning)
	{
		return;
	}
	const auto Context{ BindForUpdate(*Binding.StateOwner, Binding.StateIndex, FEquipmentComponent_Spread::StaticStruct()) };
	if (auto* Rep{ Context.EditReplicatedState<FComponentState_Spread>() })
	{
		UE::Equipment::Spread::Advance(*Rep, UE::Equipment::Spread::GetProfile(*Binding.Tuning), Now);
		Context.MarkReplicatedStateDirty();
	}
}

const UScriptStruct* UEquipmentGlobalSystem_Spread::GetTargetComponentType() const
{
	return FEquipmentComponent_Spread::StaticStruct();
}

void UEquipmentGlobalSystem_Spread::OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	if (auto* Rep{ Context.EditReplicatedState<FComponentState_Spread>() }; Rep && !Rep->Seed)
	{
		Rep->Seed = FMath::Max(1, FMath::Rand());
		Context.MarkReplicatedStateDirty();
	}
}

#if WITH_EDITOR
void UEquipmentGlobalSystem_Spread::ValidateBinding(const UEquipmentDefinition& Owner, const int32 Index, FDataValidationContext& Context) const
{
	const auto& Profile{ Owner.Components[Index].Get<FEquipmentComponent_Spread>().Profile };
	if (Profile && Profile->BaseSpreadAngle > Profile->MaxSpreadAngle)
	{
		Context.AddError(NSLOCTEXT("CommonEquipmentComponents", "SpreadBounds", "Base Spread Angle cannot exceed Max Spread Angle."));
	}
}
#endif
