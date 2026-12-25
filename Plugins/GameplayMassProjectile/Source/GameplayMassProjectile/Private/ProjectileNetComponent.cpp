#include "ProjectileNetComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MassEntityConfigAsset.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileCommands.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileInterfaces.h"
#include "ProjectileLog.h"
#include "ProjectileNetClock.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"

namespace UE::MassProjectile::NetComp::Private
{
	static constexpr double EarlyCommandMaxAgeSeconds{2.0};
	static constexpr int32 MaxEarlyCommandsPerPrediction{16};
	static constexpr int32 MaxEarlyPredictions{128};
}

UProjectileNetComponent::UProjectileNetComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = false;
}

void UProjectileNetComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->RegisterNetComponent(this);
		}
	}
}

void UProjectileNetComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->UnregisterNetComponent(this);
		}
	}

	ResetNetState();
	Super::EndPlay(EndPlayReason);
}

void UProjectileNetComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UProjectileNetComponent, OwnerPlayerIndex, COND_OwnerOnly);
}

void UProjectileNetComponent::QueuePredictedLaunch(const FProjectileNetLaunch& Launch)
{
	PendingClientLaunches.Add(Launch);
}

void UProjectileNetComponent::SendClientCommand(const FProjectileNetCommand& Command)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendServerCommand(this, Command);
	}
	else
	{
		Server_ProjectileCommand(Command);
	}
}

void UProjectileNetComponent::FlushPendingClientLaunches()
{
	if (PendingClientLaunches.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		PendingClientLaunches.Reset();
		return;
	}

	TArray<FProjectileNetLaunch> BatchToSend;
	Swap(BatchToSend, PendingClientLaunches);

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendServerLaunches(this, BatchToSend);
	}
	else
	{
		Server_LaunchProjectiles(BatchToSend);
	}
}

void UProjectileNetComponent::FlushPendingServerAcks()
{
	if (GetWorld()) PruneDeferred(GetWorld()->GetTimeSeconds());
	if (!EarlyCommandBuffer.IsEmpty() && GetWorld())
	{
		PruneExpiredEarlyCommands(GetWorld()->GetTimeSeconds());
	}
	if (PendingServerAcks.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		PendingServerAcks.Reset();
		return;
	}

	TArray<FProjectilePredictionAck> AcksToSend;
	Swap(AcksToSend, PendingServerAcks);

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendClientAcks(this, AcksToSend);
	}
	else
	{
		Client_ConfirmLaunches(AcksToSend);
	}
}

void UProjectileNetComponent::ResetNetState()
{
	PendingClientLaunches.Reset();
	PendingServerAcks.Reset();
	PendingDeferredLaunches.Reset();
	AcceptedPredictionBlocks.Reset();
	ReceivedShots = RejectedShots = 0;
	FireRateBuckets.Reset();
	PlayerPredictionToNetworkId.Reset();
	EarlyCommandBuffer.Reset();
}

FProjectileHandle UProjectileNetComponent::GetOwnedProjectile(uint32 PredictionId) const
{
	const auto* Subsystem{UWorld::GetSubsystem<UProjectileWorldSubsystem>(GetWorld())};
	const uint32* NetworkId{PlayerPredictionToNetworkId.Find(PredictionId)};
	if (!Subsystem || !NetworkId || !Subsystem->OwnsNetworkProjectile(*NetworkId, *this))
	{
		return {};
	}
	FProjectileHandle Handle{Subsystem->GetHandleByNetworkIdUInt(*NetworkId)};
	Handle.PredictionId = PredictionId;
	return Handle;
}

void UProjectileNetComponent::ForgetPrediction(uint32 PredictionId, uint32 NetworkId)
{
	if (PlayerPredictionToNetworkId.FindRef(PredictionId) == NetworkId)
	{
		PlayerPredictionToNetworkId.Remove(PredictionId);
	}
}

void UProjectileNetComponent::Server_LaunchProjectiles_Implementation(const TArray<FProjectileNetLaunch>& Launches)
{
	HandleServerLaunchProjectiles(Launches);
}

void UProjectileNetComponent::Server_ProjectileCommand_Implementation(const FProjectileNetCommand& Command)
{
	HandleServerProjectileCommand(Command);
}

void UProjectileNetComponent::Client_ConfirmLaunches_Implementation(const TArray<FProjectilePredictionAck>& Acks)
{
	HandleClientConfirmLaunches(Acks);
}

void UProjectileNetComponent::RejectPrediction(uint32 Id)
{
	if (PlayerPredictionToNetworkId.Contains(Id)) return;
	EarlyCommandBuffer.Remove(Id);
	constexpr int32 MaxRejectedLaunchesPerSecond{ 64 };
	if (RejectedShots >= MaxRejectedLaunchesPerSecond) return;
	++RejectedShots;
	auto& Ack{ PendingServerAcks.AddDefaulted_GetRef() };
	Ack.PredictionId = Id;
}

void UProjectileNetComponent::PruneDeferred(double Now)
{
	if (Now - FloodWindow >= 1. || Now < FloodWindow)
	{
		FloodWindow = Now;
		ReceivedShots = RejectedShots = 0;
	}
	for (int32 I{ PendingDeferredLaunches.Num() - 1 }; I >= 0; --I)
	{
		const auto& Pending{ PendingDeferredLaunches[I] };
		if (Now - Pending.Received >= .25 || !Pending.Shooter.IsValid())
		{
			RejectPrediction(Pending.Launch.PredictionId);
			PendingDeferredLaunches.RemoveAt(I);
		}
	}
	for (auto It{ AcceptedPredictionBlocks.CreateIterator() }; It; ++It)
	{
		bool bLive{};
		for (uint32 I{}; !bLive && I < It.Value(); ++I) bLive = PlayerPredictionToNetworkId.Contains(It.Key() + I);
		if (!bLive) It.RemoveCurrent();
	}
}

bool UProjectileNetComponent::OverlapsAccepted(uint32 First, uint8 Count) const
{
	for (const auto& Pair : AcceptedPredictionBlocks)
	{
		if (uint64(First) + Count > Pair.Key && uint64(Pair.Key) + Pair.Value > First) return true;
	}
	for (uint32 I{}; I < Count; ++I) if (PlayerPredictionToNetworkId.Contains(First + I)) return true;
	return false;
}

void UProjectileNetComponent::ResolveDeferredLaunchesForShot(AActor* Shooter, const FProjectileLaunchToken& Token)
{
	PruneDeferred(GetWorld()->GetTimeSeconds());
	TArray<FProjectileNetLaunch> Matching;
	PendingDeferredLaunches.RemoveAll([&](const FDeferredShot& Item)
	{
		const auto& Key{ Item.Launch.Token };
		if (Item.Shooter.Get() != Shooter || Key.IssuerId != Token.IssuerId || Key.ActivationId != Token.ActivationId
			|| (Token.AttemptIndex && Key.AttemptIndex > Token.AttemptIndex)) return false;
		Matching.Add(Item.Launch);
		return true;
	});
	if (Matching.IsEmpty()) return;
	TGuardValue<bool> Guard(bResolvingDeferred, true);
	HandleServerLaunchProjectiles(Matching);
}

void UProjectileNetComponent::HandleServerLaunchProjectiles(TConstArrayView<FProjectileNetLaunch> Launches)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!World || !Subsystem || !Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	Subsystem->GetOrSpawnNetManager();

	const UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetDefaultRegistry();
	const IProjectileNetClock& NetClock = Subsystem->GetNetClock();
	const double ServerNow = NetClock.GetServerTimeSeconds(World);
	PruneDeferred(World->GetTimeSeconds());
	PruneExpiredEarlyCommands(World->GetTimeSeconds());

	APlayerController* OwningPC = Cast<APlayerController>(GetOwner());
	AActor* PawnActor = OwningPC ? OwningPC->GetPawn() : nullptr;
	AActor* ShooterActor = PawnActor ? PawnActor : GetOwner();
	const float PlayerRttSeconds = FMath::Max(0.0f, NetClock.GetPlayerRttSeconds(OwningPC));
	const float RejectRate = UE::MassProjectile::GetNetSimulatedRejectRate();

	for (const FProjectileNetLaunch& Launch : Launches)
	{
		FProjectilePredictionAck Ack;
		Ack.PredictionId = Launch.PredictionId;
		Ack.NetworkId = 0;
		Ack.bAccepted = false;

		if (Launch.PredictionId != 0 && PlayerPredictionToNetworkId.Contains(Launch.PredictionId))
		{
			// Reliable retries must never replace the first live shot or revoke its confirmation.
			continue;
		}

		if (Launch.Token.IsBound() && !bResolvingDeferred)
		{
			if (ReceivedShots >= 256) continue;
			++ReceivedShots;
		}
		if (Launch.NetworkId || Launch.PelletCount != 1 || Launch.PelletSpreadHalfAngleQ
			|| (Launch.Token.IsBound() && (!Launch.Token.IsValid()
				|| !FProjectileLaunchToken::IsValidBlock(Launch.PredictionId, Launch.Token.PelletCount))))
		{
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		if (Launch.GuidanceChannelId != 0 && !Subsystem->IsGuidanceChannelActive(Launch.GuidanceChannelId))
		{
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		if (RejectRate >= 1.0f || (RejectRate > 0.0f && FMath::FRand() < RejectRate))
		{
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		UMassEntityConfigAsset* Config = Registry ? Registry->ResolveConfig(Launch.ConfigIndex) : nullptr;
		const UProjectileCoreTrait* CoreTrait = Config
			? Cast<UProjectileCoreTrait>(Config->FindTrait(UProjectileCoreTrait::StaticClass()))
			: nullptr;
		if (!Config || !CoreTrait)
		{
			UE_LOG(LogMassProjectile, Verbose, TEXT("Server rejected projectile launch: invalid ConfigIndex %u."), Launch.ConfigIndex);
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		const FProjectileNetConfigSharedFragment& NetConfig = CoreTrait->NetConfig;

		if (NetConfig.bRequireExternalAuthorization || Launch.Token.IsBound())
		{
			auto* Service{ Subsystem->GetServerLaunchAuthorizer() };
			const uint8 Count{ Launch.Token.PelletCount };
			if (!Service || !NetConfig.bRequireExternalAuthorization || !Launch.Token.IsValid()
				|| !OwnerPlayerIndex || Count > NetConfig.MaxPelletsPerShot || OverlapsAccepted(Launch.PredictionId, Count)
				|| !FMath::IsFinite(Launch.FireServerTime))
			{
				RejectPrediction(Launch.PredictionId);
				continue;
			}
			FProjectileAuthoritativeLaunchParams Auth;
			FString Reason;
			const auto Decision{ Service->AuthorizeServerLaunch(*this, ShooterActor, Launch, Auth, Reason) };
			if (Auth.bIdenticalRetry) continue;
			if (Decision == EProjectileServerAuthDecision::Defer && !bResolvingDeferred)
			{
				if (PendingDeferredLaunches.ContainsByPredicate([&](const FDeferredShot& Entry)
				{
					return Entry.Launch.PredictionId == Launch.PredictionId && Entry.Shooter.Get() == ShooterActor;
				})) continue;
				if (PendingDeferredLaunches.Num() >= 128)
				{
					RejectPrediction(PendingDeferredLaunches[0].Launch.PredictionId);
					PendingDeferredLaunches.RemoveAt(0);
				}
				PendingDeferredLaunches.Add(FDeferredShot{ Launch, ShooterActor, World->GetTimeSeconds() });
				continue;
			}
			if (Decision != EProjectileServerAuthDecision::Accept || Auth.PelletCount != Count || Auth.Request.Config != Config)
			{
				RejectPrediction(Launch.PredictionId);
				continue;
			}
			const float CatchUp{ FMath::Clamp(static_cast<float>(ServerNow - Launch.FireServerTime), 0.f, NetConfig.MaxCatchUp) };
			const float Rewind{ FMath::Clamp(PlayerRttSeconds + NetConfig.ProxyInterpDelay, 0.f, NetConfig.MaxRewind) * 1000.f };
			const auto First{ Subsystem->LaunchProjectileBatchTransactional(Auth.Request, Count,
				Auth.PelletSpreadHalfAngleDeg, this, Launch.PredictionId, CatchUp, Rewind) };
			if (!First.IsValid())
			{
				RejectPrediction(Launch.PredictionId);
				continue;
			}
			Service->CommitServerLaunch(*this, ShooterActor, Launch, First.NetworkId);
			AcceptedPredictionBlocks.Add(Launch.PredictionId, Count);
			for (uint32 I{}; I < Count; ++I)
			{
				const uint32 Id{ Launch.PredictionId + I };
				PlayerPredictionToNetworkId.Add(Id, First.NetworkId + I);
				TArray<FBufferedEarlyCommand> Early;
				EarlyCommandBuffer.RemoveAndCopyValue(Id, Early);
				for (const auto& Buffered : Early) ExecuteValidatedServerCommand(First.NetworkId + I, Buffered.Command);
			}
			Ack.bAccepted = true;
			Ack.NetworkId = First.NetworkId;
			Ack.ServerOrigin = Auth.Request.Origin;
			Ack.ServerDirection = Auth.Request.Direction;
			Ack.ServerSpeedOverrideQ = FProjectileNetLaunch::QuantizeSpeedOverride(Auth.Request.SpeedOverride);
			Ack.ServerSpreadSeed = Auth.Request.SpreadSeed;
			Ack.PelletCount = Count;
			Ack.ServerPelletSpreadHalfAngleQ = static_cast<uint16>(FMath::RoundToInt(Auth.PelletSpreadHalfAngleDeg * 100.f));
			PendingServerAcks.Add(Ack);
			continue;
		}

		// 1. Per-player rate limit & burst budget validation.
		{
			const float MaxBurst = static_cast<float>(FMath::Max(1, NetConfig.BurstBudget));
			FFireRateBucket& Bucket = FireRateBuckets.FindOrAdd(Launch.ConfigIndex);
			if (!Bucket.bInitialized)
			{
				Bucket.Tokens = MaxBurst;
				Bucket.LastRefillServerTime = ServerNow;
				Bucket.bInitialized = true;
			}
			else if (NetConfig.MinFireInterval > KINDA_SMALL_NUMBER)
			{
				const double Elapsed = FMath::Max(0.0, ServerNow - Bucket.LastRefillServerTime);
				Bucket.Tokens = FMath::Min(MaxBurst, Bucket.Tokens + static_cast<float>(Elapsed / static_cast<double>(NetConfig.MinFireInterval)));
				Bucket.LastRefillServerTime = ServerNow;
			}
			else
			{
				Bucket.Tokens = MaxBurst;
				Bucket.LastRefillServerTime = ServerNow;
			}

			if (Bucket.Tokens < 1.0f)
			{
				UE_LOG(LogMassProjectile, Verbose, TEXT("Server rejected projectile launch: fire rate/burst limit exceeded (Player %u)."), OwnerPlayerIndex);
				EarlyCommandBuffer.Remove(Launch.PredictionId);
				PendingServerAcks.Add(Ack);
				continue;
			}
			Bucket.Tokens -= 1.0f;
		}

		// 2. Direction normalization & finiteness check.
		FVector LaunchDir(Launch.Direction);
		if (LaunchDir.ContainsNaN() || !LaunchDir.Normalize())
		{
			UE_LOG(LogMassProjectile, Verbose, TEXT("Server rejected projectile launch: invalid direction."));
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		// 3. Origin error check against shooter location.
		const FVector LaunchOrigin(Launch.Origin);
		if (LaunchOrigin.ContainsNaN())
		{
			UE_LOG(LogMassProjectile, Verbose, TEXT("Server rejected projectile launch: NaN origin."));
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		if (ShooterActor && NetConfig.MaxOriginErrorCm > 0.0f)
		{
			double OriginDist = FVector::Dist(LaunchOrigin, ShooterActor->GetActorLocation());
			FVector RewoundOrigin = FVector::ZeroVector;
			FVector RewoundMuzzle = FVector::ZeroVector;
			if (Subsystem->QueryLagCompActorOriginAtTime(ShooterActor->GetUniqueID(), Launch.FireServerTime, RewoundOrigin, &RewoundMuzzle))
			{
				OriginDist = FMath::Min(
					FVector::Dist(LaunchOrigin, RewoundOrigin),
					FVector::Dist(LaunchOrigin, RewoundMuzzle));
			}

			if (OriginDist > static_cast<double>(NetConfig.MaxOriginErrorCm))
			{
				UE_LOG(
					LogMassProjectile,
					Verbose,
					TEXT("Server rejected projectile launch: origin error %.1f cm exceeds MaxOriginErrorCm %.1f cm."),
					OriginDist,
					NetConfig.MaxOriginErrorCm);
				EarlyCommandBuffer.Remove(Launch.PredictionId);
				PendingServerAcks.Add(Ack);
				continue;
			}
		}

		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = LaunchOrigin;
		Req.Direction = LaunchDir;
		Req.SpeedOverride = FProjectileNetLaunch::DequantizeSpeedOverride(Launch.SpeedOverrideQ);
		Req.Instigator = ShooterActor;
		Req.SourceObject = ShooterActor;
		Req.GroupTag = Launch.GroupTag;
		Req.GuidanceChannelId = Launch.GuidanceChannelId;
		Req.InitialGuidanceMode = Launch.GuidanceChannelId != 0
			? EProjectileGuidanceMode::SharedChannel : EProjectileGuidanceMode::None;
		Req.SpreadSeed = Launch.SpreadSeed;
		if (ShooterActor)
		{
			Req.ActorsToIgnore.Add(ShooterActor);
		}

		// 4. IProjectileLaunchValidator check (subsystem validator, controller, pawn).
		bool bValidatorAccepted = true;
		FString RejectReason;
		auto CheckValidatorObj = [&Req, &RejectReason, &bValidatorAccepted](UObject* Candidate)
		{
			if (bValidatorAccepted && Candidate && Candidate->Implements<UProjectileLaunchValidator>())
			{
				bValidatorAccepted = IProjectileLaunchValidator::Execute_ValidateProjectileLaunch(Candidate, Req, RejectReason);
			}
		};

		CheckValidatorObj(Subsystem->GetLaunchValidator());
		CheckValidatorObj(GetOwner());
		if (ShooterActor && ShooterActor != GetOwner())
		{
			CheckValidatorObj(ShooterActor);
		}

		if (!bValidatorAccepted)
		{
			UE_LOG(LogMassProjectile, Verbose, TEXT("Server rejected projectile launch via IProjectileLaunchValidator: %s"), *RejectReason);
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		Subsystem->OnBuildServerPayload.Broadcast(Req, Req.CustomPayload);

		const uint32 NetworkId = Subsystem->AllocateNetworkId();
		const float RawAge = FMath::Max(0.0f, static_cast<float>(ServerNow - Launch.FireServerTime));
		const float CatchUpSeconds = FMath::Clamp(RawAge, 0.0f, NetConfig.MaxCatchUp);
		const float InitialRewindMs = FMath::Clamp(PlayerRttSeconds + NetConfig.ProxyInterpDelay, 0.0f, NetConfig.MaxRewind) * 1000.0f;

		const FProjectileHandle AuthHandle = Subsystem->LaunchAuthoritativeNetworkedProjectile(
			Req,
			NetworkId,
			Launch.PredictionId,
			CatchUpSeconds,
			InitialRewindMs,
			OwnerPlayerIndex,
			this);

		if (!AuthHandle.IsValid())
		{
			RejectPrediction(Launch.PredictionId);
			continue;
		}

		if (Launch.PredictionId != 0)
		{
			PlayerPredictionToNetworkId.Add(Launch.PredictionId, NetworkId);

			if (TArray<FBufferedEarlyCommand>* BufferedList = EarlyCommandBuffer.Find(Launch.PredictionId))
			{
				for (const FBufferedEarlyCommand& Buffered : *BufferedList)
				{
					ExecuteValidatedServerCommand(NetworkId, Buffered.Command);
				}
				EarlyCommandBuffer.Remove(Launch.PredictionId);
			}
		}

		Ack.bAccepted = true;
		Ack.NetworkId = NetworkId;
		Ack.ServerOrigin = LaunchOrigin;
		Ack.ServerDirection = LaunchDir;
		Ack.ServerSpeedOverrideQ = Launch.SpeedOverrideQ;
		Ack.ServerSpreadSeed = Launch.SpreadSeed;
		PendingServerAcks.Add(Ack);

		FProjectileNetLaunch MulticastCopy = Launch;
		MulticastCopy.NetworkId = NetworkId;
		MulticastCopy.OwnerPlayerIndex = OwnerPlayerIndex;
		MulticastCopy.Origin = LaunchOrigin;
		MulticastCopy.Direction = LaunchDir;
		Subsystem->QueueMulticastLaunch(MulticastCopy);
	}
}

void UProjectileNetComponent::HandleServerProjectileCommand(const FProjectileNetCommand& Command)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!World || !Subsystem || !Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	if (Command.CommandType == EProjectileNetCommandType::DetonateGroup)
	{
		APlayerController* OwningPC = Cast<APlayerController>(GetOwner());
		AActor* ShooterActor = (OwningPC && OwningPC->GetPawn()) ? static_cast<AActor*>(OwningPC->GetPawn()) : GetOwner();
		Subsystem->TriggerDetonationByGroup(ShooterActor, Command.GroupTag);
		return;
	}

	uint32 ResolvedNetworkId = Command.NetworkId;
	if (ResolvedNetworkId == 0 && Command.PredictionId != 0)
	{
		if (const uint32* FoundNetId = PlayerPredictionToNetworkId.Find(Command.PredictionId))
		{
			ResolvedNetworkId = *FoundNetId;
		}
	}

	if (ResolvedNetworkId != 0)
	{
		ExecuteValidatedServerCommand(ResolvedNetworkId, Command);
	}
	else if (Command.PredictionId != 0)
	{
		PruneExpiredEarlyCommands(World->GetTimeSeconds());
		if (EarlyCommandBuffer.Num() >= UE::MassProjectile::NetComp::Private::MaxEarlyPredictions
			&& !EarlyCommandBuffer.Contains(Command.PredictionId))
		{
			return;
		}
		TArray<FBufferedEarlyCommand>& Buffered = EarlyCommandBuffer.FindOrAdd(Command.PredictionId);
		if (Buffered.Num() < UE::MassProjectile::NetComp::Private::MaxEarlyCommandsPerPrediction)
		{
			FBufferedEarlyCommand& Entry = Buffered.AddDefaulted_GetRef();
			Entry.Command = Command;
			Entry.ArrivalTimeSeconds = World->GetTimeSeconds();
		}
	}
}

void UProjectileNetComponent::HandleClientConfirmLaunches(TConstArrayView<FProjectilePredictionAck> Acks)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem || Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	for (const FProjectilePredictionAck& Ack : Acks)
	{
		Subsystem->ApplyPredictionAck(Ack);
	}
}

void UProjectileNetComponent::ExecuteValidatedServerCommand(uint32 ResolvedNetworkId, const FProjectileNetCommand& Command)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem || !Subsystem->OwnsNetworkProjectile(ResolvedNetworkId, *this)
		|| (Command.PredictionId != 0 && PlayerPredictionToNetworkId.FindRef(Command.PredictionId) != ResolvedNetworkId))
	{
		return;
	}

	const FProjectileHandle TargetHandle = Subsystem->GetHandleByNetworkIdUInt(ResolvedNetworkId);
	if (!TargetHandle.IsValid())
	{
		return;
	}

	switch (Command.CommandType)
	{
	case EProjectileNetCommandType::Detonate:
		Subsystem->TriggerDetonation(TargetHandle);
		break;

	case EProjectileNetCommandType::Destroy:
		{
			FProjectileCommand Cmd;
			Cmd.TargetHandle = TargetHandle;
			Cmd.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
			Subsystem->QueueCommand(Cmd);
		}
		break;

	case EProjectileNetCommandType::SetGuidanceTarget:
		if (Command.GuidanceMode == EProjectileGuidanceMode::SharedChannel
			&& Subsystem->IsGuidanceChannelActive(Command.GuidanceChannelId))
		{
			Subsystem->SetGuidanceSharedChannel(TargetHandle, Command.GuidanceChannelId);
		}
		else if (Command.GuidanceMode == EProjectileGuidanceMode::None)
		{
			Subsystem->SetGuidanceSharedChannel(TargetHandle, 0);
		}
		else if (Command.GuidanceMode == EProjectileGuidanceMode::WorldLocation)
		{
			Subsystem->SetGuidanceTargetLocation(TargetHandle, FVector(Command.TargetLocation));
		}
		break;

	case EProjectileNetCommandType::DetonateGroup:
		{
			APlayerController* OwningPC = Cast<APlayerController>(GetOwner());
			AActor* ShooterActor = (OwningPC && OwningPC->GetPawn()) ? static_cast<AActor*>(OwningPC->GetPawn()) : GetOwner();
			Subsystem->TriggerDetonationByGroup(ShooterActor, Command.GroupTag);
		}
		break;
	}
}

void UProjectileNetComponent::PruneExpiredEarlyCommands(double CurrentTimeSeconds)
{
	for (auto It = EarlyCommandBuffer.CreateIterator(); It; ++It)
	{
		TArray<FBufferedEarlyCommand>& Entries = It.Value();
		Entries.RemoveAll([CurrentTimeSeconds](const FBufferedEarlyCommand& Entry)
		{
			return (CurrentTimeSeconds - Entry.ArrivalTimeSeconds) > UE::MassProjectile::NetComp::Private::EarlyCommandMaxAgeSeconds;
		});
		if (Entries.IsEmpty())
		{
			It.RemoveCurrent();
		}
	}
}
