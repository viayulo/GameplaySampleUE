#include "GameplayAbility_EquipmentTriggerProjectile.h"

#include "AbilitySystemComponent.h"
#include "CommonEquipmentProjectileWorldSubsystem.h"
#include "Engine/World.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentGlobalSystem_Projectile.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "MassEntityConfigAsset.h"
#include "ProjectileBeam.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileGASEffectTrait.h"
#include "Templates/Casts.h"
#include "ProjectileGASTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/TypeHash.h"
#include "UObject/Class.h"

namespace
{
	[[nodiscard]] bool NeedsPrediction(const APawn& Pawn)
	{
		return Pawn.IsPlayerControlled() && (!Pawn.HasAuthority() || !Pawn.IsLocallyControlled());
	}

	[[nodiscard]] const FEquipmentComponent_Projectile* ResolveProjectile(const FEquipmentTriggerParams& Params)
	{
		const auto* Host{ Params.Instance.Get() };
		auto* Pawn{ Host ? Host->GetOwnerPawn() : nullptr };
		if (!Pawn || !Params.Shot.bValid || Params.Shot.Origin.ContainsNaN() || Params.Shot.Direction.ContainsNaN()
			|| Params.Shot.Direction.IsNearlyZero() || Host->GetShotState().HasResolved(Params.ShotOperation)
			|| (!Pawn->HasAuthority() && !Pawn->IsLocallyControlled())) return nullptr;
		const auto* Component{ Host->FindEffectiveComponentInPartition<FEquipmentComponent_Projectile>() };
		if (!Component || !UEquipmentGlobalSystem_Projectile::GetValidatedCore(*Component) || (Params.Shot.bIsMuzzleObstructed
			&& Component->ObstructionPolicy == EEquipmentProjectileObstructionPolicy::BlockTrigger)) return nullptr;
		return Component;
	}

	void SetSource(FProjectileLaunchRequest& Request, const FEquipmentTriggerParams& Params, const FEquipmentComponent_Projectile& Component)
	{
		auto* Host{ Params.Instance.Get() };
		auto* Pawn{ Host->GetOwnerPawn() };
		Request.Config = Component.Config;
		Request.Instigator = Pawn;
		Request.SourceObject = Host;
		Request.NetworkSourceObject = Host->GetRootInstance();
		Request.ActorsToIgnore.Add(Pawn);
		if (auto* Weapon{ Host->GetRootInstance()->GetPrimaryVisualActor() }) Request.ActorsToIgnore.Add(Weapon);
		Request.Origin = Params.Shot.Origin;
		Request.Direction = Params.Shot.Direction;
	}

	void BuildEffects(FProjectileLaunchRequest& Request, UEquipmentInstance* Host,
		UAbilitySystemComponent* ASC, int32 AbilityLevel, bool bIncludeDetonation)
	{
		if (const auto* Effects{ Host->FindEffectiveComponentInPartition<FEquipmentComponent_ProjectileGAS>() })
		{
			const float Damage{ Host->EvaluateStat(EquipmentTags::Stat_Projectile_Damage, Effects->BaseDamageMagnitude) };
			const auto* Trait{ Cast<UProjectileGASEffectTrait>(Request.Config->FindTrait(UProjectileGASEffectTrait::StaticClass())) };
			auto BuildSpec{ [&](TSubclassOf<UGameplayEffect> Effect, float Level)
			{
				if (!Effect || !ASC) return FGameplayEffectSpecHandle{};
				auto Context{ ASC->MakeEffectContext() };
				Context.AddSourceObject(Host->GetRootInstance());
				auto Spec{ ASC->MakeOutgoingSpec(Effect, Level, Context) };
				if (Spec.IsValid() && Effects->DamageSetByCallerTag.IsValid())
				{
					Spec.Data->SetSetByCallerMagnitude(Effects->DamageSetByCallerTag, Damage);
				}
				return Spec;
			} };
			auto& Payload{ Request.CustomPayload.InitializeAs<FProjectileGASPayload>() };
			if (Effects->ImpactEffectOverride) Payload.ImpactEffectSpec = BuildSpec(Effects->ImpactEffectOverride, AbilityLevel);
			else if (Trait) Payload.ImpactEffectSpec = BuildSpec(Trait->EffectConfig.ImpactEffectClass, Trait->EffectConfig.EffectLevel);
			if (!bIncludeDetonation)
			{
				Payload.SprayMagnitudeTag = Effects->DamageSetByCallerTag;
				return;
			}
			if (Effects->DetonationEffectOverride) Payload.DetonationEffectSpec = BuildSpec(Effects->DetonationEffectOverride, AbilityLevel);
			else if (Trait) Payload.DetonationEffectSpec = BuildSpec(Trait->EffectConfig.DetonationEffectClass, Trait->EffectConfig.EffectLevel);
			if (Trait && Trait->EffectConfig.AreaPulseEffectClass)
			{
				Payload.AreaPulseSpec = BuildSpec(Trait->EffectConfig.AreaPulseEffectClass, Trait->EffectConfig.EffectLevel);
				Payload.AreaMagnitudeTag = Effects->DamageSetByCallerTag;
			}
		}
	}
}

bool UGameplayAbility_EquipmentTriggerProjectile::CanExecuteResolvedShot(const FEquipmentTriggerParams& Params) const
{
	const auto* Component{ ResolveProjectile(Params) };
	if (!Component) return false;
	const auto* Host{ Params.Instance.Get() };
	auto* Pawn{ Host->GetOwnerPawn() };
	auto* World{ Pawn->GetWorld() };
	auto* Projectiles{ World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr };
	if (!Projectiles || !Projectiles->CanLaunchPredictedProjectile(Component->Config, Pawn)) return false;
	if (!NeedsPrediction(*Pawn)) return true;
	if (!Host->GetInstanceSerialId() || !Params.ShotOperation.IsAttempt() || Params.ShotOperation.Attempt > MAX_uint16) return false;
	const auto* Service{ World->GetSubsystem<UCommonEquipmentProjectileWorldSubsystem>() };
	const FProjectileLaunchToken Token{ static_cast<uint32>(Host->GetInstanceSerialId()),
		static_cast<uint32>(Params.ShotOperation.ActivationId), static_cast<uint16>(Params.ShotOperation.Attempt), Component->PelletCount };
	return Service && Token.IsValid() && (!Pawn->HasAuthority() || (Projectiles->GetServerLaunchAuthorizer() == Service
		&& Service->CanRegisterShot(Pawn, Token, *Component)));
}

bool UGameplayAbility_EquipmentTriggerProjectile::TryExecuteCommittedShot(const FEquipmentTriggerParams& Params)
{
	if (!CanExecuteResolvedShot(Params)) return false;
	auto* Host{ Params.Instance.Get() };
	auto* Pawn{ Host ? Host->GetOwnerPawn() : nullptr };
	if (!Pawn) return false;
	auto* World{ Pawn->GetWorld() };
	auto* Projectiles{ World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr };
	const auto* Component{ Host->FindEffectiveComponentInPartition<FEquipmentComponent_Projectile>() };
	const auto* Core{ Component ? UEquipmentGlobalSystem_Projectile::GetValidatedCore(*Component) : nullptr };
	if (!Projectiles || !Core) return false;
	FProjectileLaunchRequest Request;
	SetSource(Request, Params, *Component);
	Request.GroupTag = Component->GroupTag;
	Request.SpeedOverride = Host->EvaluateStat(EquipmentTags::Stat_Projectile_Speed, Core->CoreConfig.InitialSpeed);
	const auto& Op{ Params.ShotOperation };
	Request.Token = { static_cast<uint32>(Host->GetInstanceSerialId()), static_cast<uint32>(Op.ActivationId),
		static_cast<uint16>(Op.Attempt), Component->PelletCount };
	Request.SpreadSeed = HashCombineFast(Request.Token.IssuerId, HashCombineFast(Request.Token.ActivationId,
		static_cast<uint32>(Params.Shot.ShotSequence))) | 1u;

	if (Pawn->HasAuthority())
	{
		BuildEffects(Request, Host, GetAbilitySystemComponentFromActorInfo(), GetAbilityLevel(), true);
		if (NeedsPrediction(*Pawn))
		{
			auto* Service{ World->GetSubsystem<UCommonEquipmentProjectileWorldSubsystem>() };
			return Service && Service->RegisterShot(Request, Params.Shot, *Component)
				&& Super::TryExecuteCommittedShot(Params);
		}
	}
	const float Cone{ Component->PelletCount > 1 ? Component->PelletSpreadHalfAngleDeg : 0.f };
	return Projectiles->LaunchProjectileBatchTransactional(Request, Component->PelletCount, Cone).IsValid()
		&& Super::TryExecuteCommittedShot(Params);
}

bool UGameplayAbility_EquipmentTriggerBeam::CanExecuteResolvedShot(const FEquipmentTriggerParams& Params) const
{
	const auto* Component{ ResolveProjectile(Params) };
	if (!Component || Component->PelletCount != 1 || !AProjectileBeam::IsValidConfig(Component->Config, BeamClass)) return false;
	if (const auto* Beam{ ActiveBeam.Get() }; Beam && Beam->IsEmitting() && !Beam->CanEmitPulse()) return false;
	const auto* World{ Params.Instance->GetWorld() };
	return World && World->GetSubsystem<UProjectileWorldSubsystem>();
}

bool UGameplayAbility_EquipmentTriggerBeam::ResolveBeamAim(FVector& Origin, FVector& Direction) const
{
	auto* Host{ IsActive() ? GetExecutionHostInstance() : nullptr };
	auto* Beam{ ActiveBeam.Get() };
	if (!IsValid(Host) || !Beam || Host->GetOwnerPawn() != Beam->GetOwner()) return false;
	const auto* Component{ Host->FindEffectiveComponentInPartition<FEquipmentComponent_Projectile>() };
	FEquipmentShotSolution Shot;
	if (!Component || !Beam->MatchesSource(Host, Component->Config)
		|| !Host->QueryShotWithSettings(ShotSettings, Shot) || !Shot.bValid
		|| (Shot.bIsMuzzleObstructed && Component->ObstructionPolicy == EEquipmentProjectileObstructionPolicy::BlockTrigger)) return false;
	Origin = Shot.Origin;
	Direction = Shot.Direction;
	return true;
}

bool UGameplayAbility_EquipmentTriggerBeam::TryExecuteCommittedShot(const FEquipmentTriggerParams& Params)
{
	if (!CanExecuteResolvedShot(Params)) return false;
	auto* Host{ Params.Instance.Get() };
	if (Host->GetOwnerPawn()->HasAuthority())
	{
		const auto* Component{ Host->FindEffectiveComponentInPartition<FEquipmentComponent_Projectile>() };
		FProjectileLaunchRequest Request;
		SetSource(Request, Params, *Component);
		const auto* Core{ UEquipmentGlobalSystem_Projectile::GetValidatedCore(*Component) };
		Request.SpeedOverride = Host->EvaluateStat(EquipmentTags::Stat_Projectile_Speed, Core->CoreConfig.InitialSpeed);
		BuildEffects(Request, Host, GetAbilitySystemComponentFromActorInfo(), GetAbilityLevel(), false);

		auto* Beam{ ActiveBeam.Get() };
		if (Beam && (!Beam->IsEmitting() || !Beam->MatchesSource(Host, Component->Config)))
		{
			Beam->StopBeam();
			Beam = nullptr;
		}
		if (!Beam)
		{
			Beam = AProjectileBeam::Create(Request, BeamClass, 0.f,
				FProjectileBeamAim::CreateUObject(this, &UGameplayAbility_EquipmentTriggerBeam::ResolveBeamAim));
			ActiveBeam = Beam;
		}
		if (!Beam || !Beam->FirePulse(Request.Origin, Request.Direction, Request.CustomPayload)) return false;
	}
	return Super::TryExecuteCommittedShot(Params);
}

void UGameplayAbility_EquipmentTriggerBeam::EndAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	auto* Beam{ ActiveBeam.Get() };
	ActiveBeam.Reset();
	if (Beam) Beam->StopBeam();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
