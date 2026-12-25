#include "CommonEquipmentProjectileWorldSubsystem.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentGlobalSystem_Projectile.h"
#include "EquipmentInstance.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "MassEntityConfigAsset.h"
#include "Math/UnrealMathUtility.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "Subsystems/SubsystemCollection.h"
#include "Templates/Casts.h"

namespace
{
	constexpr double FallbackSeconds{ .25 };
	constexpr double RecordRetentionTTL{ 1.5 };

	[[nodiscard]] AController* ControllerFor(AActor* Shooter)
	{
		const auto* Pawn{ Cast<APawn>(Shooter) };
		return Pawn ? Pawn->GetController() : nullptr;
	}

	[[nodiscard]] bool SameActivation(const FProjectileLaunchToken& A, const FProjectileLaunchToken& B)
	{
		return A.IssuerId == B.IssuerId && A.ActivationId == B.ActivationId;
	}
}

void UCommonEquipmentProjectileWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (auto* Projectiles{ Collection.InitializeDependency<UProjectileWorldSubsystem>() })
	{
		Projectiles->SetServerLaunchAuthorizer(this);
	}
}

void UCommonEquipmentProjectileWorldSubsystem::Deinitialize()
{
	if (auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
		Projectiles && Projectiles->GetServerLaunchAuthorizer() == this)
	{
		Projectiles->SetServerLaunchAuthorizer(nullptr);
	}
	AuthorizedRecords.Reset();
	FailedAttempts.Reset();
	ClosedActivations.Reset();
	Super::Deinitialize();
}

TStatId UCommonEquipmentProjectileWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCommonEquipmentProjectileWorldSubsystem, STATGROUP_Tickables);
}

const FAuthorizedShotRecord* UCommonEquipmentProjectileWorldSubsystem::FindRecord(AActor* Shooter, const FProjectileLaunchToken& Key) const
{
	return AuthorizedRecords.FindByPredicate([&](const FAuthorizedShotRecord& Record)
	{
		const auto& Token{ Record.Request.Token };
		return Record.Request.Instigator.Get() == Shooter && SameActivation(Token, Key) && Key.AttemptIndex == Token.AttemptIndex;
	});
}

void UCommonEquipmentProjectileWorldSubsystem::ResolveDeferred(AActor* Shooter, const FProjectileLaunchToken& Token)
{
	auto* Owner{ ControllerFor(Shooter) };
	AActor* Source{ Owner ? Owner : Shooter };
	if (Source)
	{
		if (auto* Net{ Source->FindComponentByClass<UProjectileNetComponent>() }) Net->ResolveDeferredLaunchesForShot(Shooter, Token);
	}
}

void UCommonEquipmentProjectileWorldSubsystem::ObserveHost(UEquipmentInstance& Host)
{
	if (Host.GetWorld() == GetWorld() && !Host.OnShotAttemptsResolved.IsBoundToObject(this))
	{
		Host.OnShotAttemptsResolved.AddUObject(this, &ThisClass::AttemptsResolved);
	}
}

bool UCommonEquipmentProjectileWorldSubsystem::CanRegisterShot(AActor* Shooter, const FProjectileLaunchToken& Token,
	const FEquipmentComponent_Projectile& Component) const
{
	const auto* Registry{ UProjectileNetConfigRegistry::GetDefaultRegistry() };
	return Shooter && Shooter->GetWorld() == GetWorld() && Shooter->HasAuthority() && Token.IsValid()
		&& Token.PelletCount == Component.PelletCount && UEquipmentGlobalSystem_Projectile::GetValidatedCore(Component)
		&& !FindRecord(Shooter, Token) && Registry
		&& Registry->FindConfigIndex(Component.Config) != UProjectileNetConfigRegistry::InvalidConfigIndex;
}

bool UCommonEquipmentProjectileWorldSubsystem::RegisterShot(const FProjectileLaunchRequest& Request,
	const FEquipmentShotSolution& Shot, const FEquipmentComponent_Projectile& Component)
{
	auto* Shooter{ Request.Instigator.Get() };
	if (Component.Config != Request.Config || !CanRegisterShot(Shooter, Request.Token, Component)) return false;
	const uint16 Index{ UProjectileNetConfigRegistry::GetDefaultRegistry()->FindConfigIndex(Request.Config) };
	auto& Record{ AuthorizedRecords.AddDefaulted_GetRef() };
	Record.Controller = ControllerFor(Shooter);
	Record.Request = Request;
	Record.CreatedServerTime = GetWorld()->GetTimeSeconds();
	Record.ExpectedConfigIndex = Index;
	Record.ExpectedPelletCount = Component.PelletCount;
	Record.SpreadDeg = Component.PelletCount > 1 ? Component.PelletSpreadHalfAngleDeg : 0.f;
	Record.SafeAnchor = Shot.SafeAnchor;
	Record.Radius = Shot.EffectiveSweepRadiusCm;
	Record.Channel = Shot.EffectiveTraceChannel;
	Record.OriginTolerance = Component.MaxPoseOriginToleranceCm;
	Record.AimTolerance = Component.MaxAimDirectionToleranceDeg;
	ResolveDeferred(Shooter, Request.Token);
	return true;
}

void UCommonEquipmentProjectileWorldSubsystem::AttemptsResolved(UEquipmentInstance& Host, FEquipmentResourceOperation Through)
{
	auto* Shooter{ Host.GetOwnerPawn() };
	if (!Shooter || !Shooter->HasAuthority() || !Through.ActivationId) return;
	FProjectileLaunchToken Key{ static_cast<uint32>(Host.GetInstanceSerialId()), static_cast<uint32>(Through.ActivationId),
		static_cast<uint16>(Through.Attempt) };
	uint16 Highest{};
	for (const auto& Record : AuthorizedRecords)
	{
		if (Record.Request.Instigator.Get() == Shooter && SameActivation(Record.Request.Token, Key))
		{
			Highest = FMath::Max(Highest, Record.Request.Token.AttemptIndex);
		}
	}
	auto& Settled{ Through.Attempt ? FailedAttempts : ClosedActivations };
	Settled.Add(FSettlement{ Shooter, Shooter->GetController(), Key, GetWorld()->GetTimeSeconds(), Highest });
	ResolveDeferred(Shooter, Key);
}

EProjectileServerAuthDecision UCommonEquipmentProjectileWorldSubsystem::AuthorizeServerLaunch(UProjectileNetComponent& Source,
	AActor* Shooter, const FProjectileNetLaunch& Launch, FProjectileAuthoritativeLaunchParams& Out, FString& Reason)
{
	using EDecision = EProjectileServerAuthDecision;
	const auto& Token{ Launch.Token };
	const auto* Found{ FindRecord(Shooter, Token) };
	if (!Shooter || !Token.IsValid() || !FProjectileLaunchToken::IsValidBlock(Launch.PredictionId, Token.PelletCount)) return EDecision::Reject;
	auto* Owner{ ControllerFor(Shooter) };
	if (Source.GetOwner() != Shooter && Source.GetOwner() != Owner) return EDecision::Reject;
	if (!Found)
	{
		// Paid ordinals were looked up first. Missing ordinals below a failure watermark are holes.
		const auto Matches{ [&](const FSettlement& Item)
		{
			return Item.Shooter.Get() == Shooter && Item.Controller.Get() == Owner && SameActivation(Item.Key, Token)
				&& (!Item.Key.AttemptIndex || Item.Key.AttemptIndex >= Token.AttemptIndex);
		} };
		return ClosedActivations.ContainsByPredicate(Matches) || FailedAttempts.ContainsByPredicate(Matches)
			? EDecision::Reject : EDecision::Defer;
	}
	if (Found->Controller.Get() != Owner || Found->ExpectedConfigIndex != Launch.ConfigIndex
		|| Found->ExpectedPelletCount != Token.PelletCount || Found->Request.GuidanceChannelId != Launch.GuidanceChannelId)
	{
		Reason = TEXT("Shot does not match paid configuration");
		return EDecision::Reject;
	}
	if (Found->State == EAuthorizedShotState::ConsumedByClientRpc && Found->ConsumedFirstPredictionId == Launch.PredictionId)
	{
		Out.bIdenticalRetry = true;
		return EDecision::Accept;
	}
	if (Found->State != EAuthorizedShotState::PendingClientLaunch) return EDecision::Reject;
	if (GetWorld()->GetTimeSeconds() - Found->CreatedServerTime >= FallbackSeconds)
	{
		SpawnFallback(*const_cast<FAuthorizedShotRecord*>(Found));
		return EDecision::Reject;
	}
	Out.Request = Found->Request;
	Out.PelletCount = Found->ExpectedPelletCount;
	Out.PelletSpreadHalfAngleDeg = Found->SpreadDeg;
	const FVector Origin{ Launch.Origin };
	FVector Direction{ Launch.Direction };
	if (!Origin.ContainsNaN() && !Direction.ContainsNaN() && Direction.Normalize()
		&& FVector::Dist(Origin, Found->Request.Origin) <= Found->OriginTolerance
		&& Direction.Dot(Found->Request.Direction) >= FMath::Cos(FMath::DegreesToRadians(Found->AimTolerance)))
	{
		FCollisionQueryParams Query;
		Query.AddIgnoredActor(Shooter);
		for (const auto& Actor : Found->Request.ActorsToIgnore) if (Actor.IsValid()) Query.AddIgnoredActor(Actor.Get());
		const bool bBlocked{ Found->Radius > UE_SMALL_NUMBER
			? GetWorld()->SweepTestByChannel(Found->SafeAnchor, Origin, FQuat::Identity, Found->Channel,
				FCollisionShape::MakeSphere(Found->Radius), Query)
			: GetWorld()->LineTraceTestByChannel(Found->SafeAnchor, Origin, Found->Channel, Query) };
		if (!bBlocked)
		{
			Out.Request.Origin = Origin;
			Out.Request.Direction = Direction;
		}
	}
	return EDecision::Accept;
}

void UCommonEquipmentProjectileWorldSubsystem::CommitServerLaunch(UProjectileNetComponent&, AActor* Shooter,
	const FProjectileNetLaunch& Launch, uint32 FirstNetworkId)
{
	auto* Record{ const_cast<FAuthorizedShotRecord*>(FindRecord(Shooter, Launch.Token)) };
	if (!Record || Record->State != EAuthorizedShotState::PendingClientLaunch || !FirstNetworkId) return;
	Record->ConsumedFirstPredictionId = Launch.PredictionId;
	Record->ConsumedFirstNetworkId = FirstNetworkId;
	Record->State = EAuthorizedShotState::ConsumedByClientRpc;
}

bool UCommonEquipmentProjectileWorldSubsystem::SpawnFallback(FAuthorizedShotRecord& Record)
{
	auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || Record.State != EAuthorizedShotState::PendingClientLaunch) return false;
	const auto First{ Projectiles->LaunchProjectileBatchTransactional(Record.Request, Record.ExpectedPelletCount, Record.SpreadDeg) };
	if (!First.IsValid()) return false;
	Record.ConsumedFirstNetworkId = First.NetworkId;
	Record.State = EAuthorizedShotState::SpawnedByServerFallback;
	return true;
}

void UCommonEquipmentProjectileWorldSubsystem::Tick(float)
{
	const double Now{ GetWorld()->GetTimeSeconds() };
	for (int32 I{ AuthorizedRecords.Num() - 1 }; I >= 0; --I)
	{
		auto& Record{ AuthorizedRecords[I] };
		const double Age{ Now - Record.CreatedServerTime };
		const bool bHandoff{ !Record.Request.Instigator.IsValid() || Record.Controller.IsStale()
			|| ControllerFor(Record.Request.Instigator.Get()) != Record.Controller.Get() };
		if (Record.State == EAuthorizedShotState::PendingClientLaunch && (bHandoff || Age >= FallbackSeconds))
		{
			if (!SpawnFallback(Record)) continue;
		}
		if (bHandoff || Age >= RecordRetentionTTL) AuthorizedRecords.RemoveAtSwap(I);
	}
	const auto Expired{ [Now](const FSettlement& Item)
	{
		return Now - Item.CreatedServerTime >= 1. || !Item.Shooter.IsValid() || Item.Controller.IsStale()
			|| ControllerFor(Item.Shooter.Get()) != Item.Controller.Get();
	} };
	FailedAttempts.RemoveAllSwap(Expired);
	ClosedActivations.RemoveAllSwap(Expired);
}
