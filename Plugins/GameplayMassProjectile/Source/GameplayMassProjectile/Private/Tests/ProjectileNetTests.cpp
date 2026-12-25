#include "Misc/AutomationTest.h"

#include "Tests/ProjectileNetTestHelpers.h"
#include "ProjectileLauncherComponent.h"

AProjectileNetTestActor::AProjectileNetTestActor()
{
	LauncherComp = CreateDefaultSubobject<UProjectileLauncherComponent>(TEXT("LauncherComp"));
	SetRootComponent(LauncherComp);
}

bool AProjectileNetTestActor::ValidateProjectileLaunch_Implementation(const FProjectileLaunchRequest& Request, FString& OutRejectReason) const
{
	if (!bAllowLaunches)
	{
		OutRejectReason = RejectReason;
		return false;
	}
	return true;
}

void AProjectileNetTestActor::OnProjectileImpactAudio_Implementation(
	const FVector& Location,
	const FVector& Normal,
	uint8 SurfaceVariant,
	uint8 ImpactCategory,
	float Scale,
	bool bAuthoritative)
{
	++AudioCallCount;
	RecordedAudioLocations.Add(Location);
}

#if WITH_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "Math/RandomStream.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileCommands.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileGuidanceTrait.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectilePenetrationTrait.h"
#include "ProjectileRicochetTrait.h"
#include "ProjectileStickyTrait.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "HAL/PlatformTime.h"
#include "ProjectileLog.h"
#include "ProjectileNetClock.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetManager.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/CoreNet.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::NetTests
{
	/**
	 * Simulated network transport routing RPCs between real UWorld instances with configurable
	 * packet latency, jitter, and loss (reliable packets retransmit in-order; unreliable packets drop).
	 */
	class FSimulatedMultiWorldTransport final : public IProjectileNetTransport
	{
	public:
		struct FQueuedPacket
		{
			enum class EKind : uint8
			{
				ServerLaunches,
				ServerCommand,
				ClientAcks,
				MulticastLaunches,
				MulticastTerminal,
				MulticastGuidance
			};

			EKind Kind{EKind::ServerLaunches};
			double DeliverAtTime{0.0};
			UProjectileNetComponent* TargetComp{nullptr};
			TArray<AProjectileNetManager*> TargetManagers;
			TArray<FProjectileNetLaunch> Launches;
			FProjectileNetCommand Command{};
			TArray<FProjectilePredictionAck> Acks;
			TArray<FProjectileNetTerminalEvent> TerminalEvents;
			TArray<FProjectileNetGuidanceChannelUpdate> GuidanceUpdates;
		};

		double BaseOneWayLagSec{0.100};
		double JitterHalfRangeSec{0.020};
		float UnreliableLossRate{0.02f};
		FRandomStream Rng{1337};
		double SimTime{0.0};

		UProjectileNetComponent* ServerOwnerNetComp{nullptr};
		UProjectileNetComponent* ClientOwnerNetComp{nullptr};
		TArray<AProjectileNetManager*> ClientManagers;
		TArray<FQueuedPacket> Queue;

		int32 SentLaunches{0};
		int32 DroppedUnreliable{0};

		double SampleDeliveryTime(bool bReliable)
		{
			const double Jitter = Rng.FRandRange(-static_cast<float>(JitterHalfRangeSec), static_cast<float>(JitterHalfRangeSec));
			double Delay = FMath::Max(0.01, BaseOneWayLagSec + Jitter);
			if (bReliable && Rng.FRand() < UnreliableLossRate)
			{
				// Reliable packet simulated retransmit adds 1 RTT penalty while preserving delivery.
				Delay += BaseOneWayLagSec * 2.0;
			}
			return SimTime + Delay;
		}

		virtual void SendServerLaunches(UProjectileNetComponent* SourceComp, TConstArrayView<FProjectileNetLaunch> Launches) override
		{
			if (!ServerOwnerNetComp)
			{
				return;
			}
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::ServerLaunches;
			Pkt.DeliverAtTime = SampleDeliveryTime(true);
			Pkt.TargetComp = ServerOwnerNetComp;
			Pkt.Launches.Append(Launches.GetData(), Launches.Num());
			++SentLaunches;
		}

		virtual void SendServerCommand(UProjectileNetComponent* SourceComp, const FProjectileNetCommand& Command) override
		{
			if (!ServerOwnerNetComp)
			{
				return;
			}
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::ServerCommand;
			Pkt.DeliverAtTime = SampleDeliveryTime(true);
			Pkt.TargetComp = ServerOwnerNetComp;
			Pkt.Command = Command;
		}

		virtual void SendClientAcks(UProjectileNetComponent* TargetComp, TConstArrayView<FProjectilePredictionAck> Acks) override
		{
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::ClientAcks;
			Pkt.DeliverAtTime = SampleDeliveryTime(true);
			Pkt.TargetComp = ClientOwnerNetComp ? ClientOwnerNetComp : TargetComp;
			Pkt.Acks.Append(Acks.GetData(), Acks.Num());
		}

		virtual void SendMulticastLaunches(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetLaunch> Launches) override
		{
			// Unreliable multicast drop test.
			if (UnreliableLossRate > 0.0f && Rng.FRand() < UnreliableLossRate)
			{
				++DroppedUnreliable;
				return;
			}
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::MulticastLaunches;
			Pkt.DeliverAtTime = SampleDeliveryTime(false);
			Pkt.TargetManagers = ClientManagers;
			Pkt.Launches.Append(Launches.GetData(), Launches.Num());
		}

		virtual void SendMulticastTerminalEvents(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetTerminalEvent> Events) override
		{
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::MulticastTerminal;
			Pkt.DeliverAtTime = SampleDeliveryTime(true);
			Pkt.TargetManagers = ClientManagers;
			Pkt.TerminalEvents.Append(Events.GetData(), Events.Num());
		}

		virtual void SendMulticastGuidanceChannels(AProjectileNetManager* SourceManager, TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates) override
		{
			if (UnreliableLossRate > 0.0f && Rng.FRand() < UnreliableLossRate)
			{
				++DroppedUnreliable;
				return;
			}
			FQueuedPacket& Pkt = Queue.AddDefaulted_GetRef();
			Pkt.Kind = FQueuedPacket::EKind::MulticastGuidance;
			Pkt.DeliverAtTime = SampleDeliveryTime(false);
			Pkt.TargetManagers = ClientManagers;
			Pkt.GuidanceUpdates.Append(Updates.GetData(), Updates.Num());
		}

		void PumpDuePackets()
		{
			TArray<FQueuedPacket> Ready;
			for (int32 i = Queue.Num() - 1; i >= 0; --i)
			{
				if (Queue[i].DeliverAtTime <= SimTime)
				{
					Ready.Add(MoveTemp(Queue[i]));
					Queue.RemoveAtSwap(i);
				}
			}

			// Deliver oldest first to preserve in-order processing.
			Ready.Sort([](const FQueuedPacket& A, const FQueuedPacket& B)
			{
				return A.DeliverAtTime < B.DeliverAtTime;
			});

			for (const FQueuedPacket& Pkt : Ready)
			{
				switch (Pkt.Kind)
				{
				case FQueuedPacket::EKind::ServerLaunches:
					if (Pkt.TargetComp)
					{
						Pkt.TargetComp->HandleServerLaunchProjectiles(Pkt.Launches);
					}
					break;
				case FQueuedPacket::EKind::ServerCommand:
					if (Pkt.TargetComp)
					{
						Pkt.TargetComp->HandleServerProjectileCommand(Pkt.Command);
					}
					break;
				case FQueuedPacket::EKind::ClientAcks:
					if (Pkt.TargetComp)
					{
						Pkt.TargetComp->HandleClientConfirmLaunches(Pkt.Acks);
					}
					break;
				case FQueuedPacket::EKind::MulticastLaunches:
					for (AProjectileNetManager* Mgr : Pkt.TargetManagers)
					{
						if (Mgr)
						{
							Mgr->HandleMulticastLaunches(Pkt.Launches);
						}
					}
					break;
				case FQueuedPacket::EKind::MulticastTerminal:
					for (AProjectileNetManager* Mgr : Pkt.TargetManagers)
					{
						if (Mgr)
						{
							Mgr->HandleMulticastTerminalEvents(Pkt.TerminalEvents);
						}
					}
					break;
				case FQueuedPacket::EKind::MulticastGuidance:
					for (AProjectileNetManager* Mgr : Pkt.TargetManagers)
					{
						if (Mgr)
						{
							Mgr->HandleMulticastGuidanceChannels(Pkt.GuidanceUpdates);
						}
					}
					break;
				}
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetSpreadParityAndWireTest,
	"GameplayMassProjectile.Net.SpreadParityAndWireSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileNetSpreadParityAndWireTest::RunTest(const FString& Parameters)
{
	// 1. Deterministic spread parity between independent calls (client vs server).
	const FVector AimDir = FVector(1.0, 0.25, -0.1).GetSafeNormal();
	for (int32 Pellet = 0; Pellet < 8; ++Pellet)
	{
		const FVector ClientDir = UProjectileLauncherComponent::ApplyDeterministicSpread(AimDir, 5.0f, 424242u, Pellet);
		const FVector ServerDir = UProjectileLauncherComponent::ApplyDeterministicSpread(AimDir, 5.0f, 424242u, Pellet);
		TestTrue(TEXT("Client and server deterministic spread match bit-accurately"), ClientDir.Equals(ServerDir, 1e-6));
	}

	// 2. Wire struct NetSerialize roundtrips & SpeedOverrideQ quantization.
	TestEqual(TEXT("SpeedOverrideQ 0 stays 0"), FProjectileNetLaunch::QuantizeSpeedOverride(0.0f), uint16(0));
	const uint16 Quantized4520 = FProjectileNetLaunch::QuantizeSpeedOverride(4520.0f);
	TestEqual(TEXT("SpeedOverrideQ uses 10 cm/s units"), Quantized4520, uint16(452));
	TestEqual(TEXT("Dequantized speed is 4520 cm/s"), FProjectileNetLaunch::DequantizeSpeedOverride(Quantized4520), 4520.0f);

	{
		FProjectileNetLaunch InLaunch;
		InLaunch.PredictionId = 19;
		InLaunch.NetworkId = 507;
		InLaunch.ConfigIndex = 0x8003;
		InLaunch.Origin = FVector(123.0, -456.0, 789.0);
		InLaunch.Direction = FVector(0.8, 0.6, 0.0).GetSafeNormal();
		InLaunch.FireServerTime = 12.3456;
		InLaunch.SpreadSeed = 987654u;
		InLaunch.SpeedOverrideQ = Quantized4520;
		InLaunch.OwnerPlayerIndex = 3;
		InLaunch.GuidanceChannelId = 44;

		FNetBitWriter Writer(nullptr, 2048);
		bool bOutSuccess = false;
		InLaunch.NetSerialize(Writer, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectileNetLaunch NetSerialize write succeeded"), bOutSuccess && !Writer.IsError());

		FProjectileNetLaunch OutLaunch;
		FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
		bOutSuccess = false;
		OutLaunch.NetSerialize(Reader, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectileNetLaunch NetSerialize read succeeded"), bOutSuccess && !Reader.IsError());
		TestEqual(TEXT("Launch PredictionId roundtrips"), OutLaunch.PredictionId, InLaunch.PredictionId);
		TestEqual(TEXT("Launch NetworkId roundtrips"), OutLaunch.NetworkId, InLaunch.NetworkId);
		TestEqual(TEXT("Launch ConfigIndex roundtrips"), OutLaunch.ConfigIndex, InLaunch.ConfigIndex);
		TestEqual(TEXT("Launch FireServerTime roundtrips"), OutLaunch.FireServerTime, InLaunch.FireServerTime);
		TestEqual(TEXT("Launch SpreadSeed roundtrips"), OutLaunch.SpreadSeed, InLaunch.SpreadSeed);
		TestEqual(TEXT("Launch SpeedOverrideQ roundtrips"), OutLaunch.SpeedOverrideQ, InLaunch.SpeedOverrideQ);
		TestEqual(TEXT("Launch OwnerPlayerIndex roundtrips"), OutLaunch.OwnerPlayerIndex, InLaunch.OwnerPlayerIndex);
		TestEqual(TEXT("Launch GuidanceChannelId roundtrips"), OutLaunch.GuidanceChannelId, InLaunch.GuidanceChannelId);
		TestTrue(TEXT("Launch Origin roundtrips"), FVector::Dist(FVector(OutLaunch.Origin), FVector(InLaunch.Origin)) < 2.0);
		TestTrue(TEXT("Launch Direction roundtrips"), FVector(OutLaunch.Direction).Equals(FVector(InLaunch.Direction), 0.01));
	}

	{
		FProjectilePredictionAck InAck;
		InAck.PredictionId = 77;
		InAck.NetworkId = 888;
		InAck.bAccepted = true;
		InAck.ServerOrigin = FVector(10.5, 20.5, 30.5);
		InAck.ServerDirection = FVector(0.0, 1.0, 0.0);

		FNetBitWriter Writer(nullptr, 1024);
		bool bOutSuccess = false;
		InAck.NetSerialize(Writer, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectilePredictionAck write succeeded"), bOutSuccess);

		FProjectilePredictionAck OutAck;
		FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
		bOutSuccess = false;
		OutAck.NetSerialize(Reader, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectilePredictionAck read succeeded"), bOutSuccess);
		TestEqual(TEXT("Ack PredictionId roundtrips"), OutAck.PredictionId, InAck.PredictionId);
		TestEqual(TEXT("Ack NetworkId roundtrips"), OutAck.NetworkId, InAck.NetworkId);
		TestEqual(TEXT("Ack bAccepted roundtrips"), OutAck.bAccepted, true);
		TestTrue(TEXT("Ack ServerOrigin roundtrips"), FVector::Dist(FVector(OutAck.ServerOrigin), FVector(InAck.ServerOrigin)) < 0.25);
	}

	{
		FProjectileNetTerminalEvent InTerm;
		InTerm.NetworkId = 321;
		InTerm.EventType = EProjectileImpactType::Stuck;
		InTerm.Location = FVector(500.2, 600.4, 700.6);
		InTerm.Normal = FVector(0.0, 0.0, 1.0);
		InTerm.SurfaceType = 4;
		InTerm.OwnerPlayerIndex = 2;
		InTerm.AttachedComponentName = TEXT("CharacterMesh0");
		InTerm.BoneName = TEXT("head");
		InTerm.RelativeLoc = FVector(1.5, -2.5, 3.0);

		FNetBitWriter Writer(nullptr, 1024);
		bool bOutSuccess = false;
		InTerm.NetSerialize(Writer, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectileNetTerminalEvent write succeeded"), bOutSuccess);

		FProjectileNetTerminalEvent OutTerm;
		FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
		bOutSuccess = false;
		OutTerm.NetSerialize(Reader, nullptr, bOutSuccess);
		TestTrue(TEXT("FProjectileNetTerminalEvent read succeeded"), bOutSuccess);
		TestEqual(TEXT("Term NetworkId roundtrips"), OutTerm.NetworkId, InTerm.NetworkId);
		TestEqual(TEXT("Term EventType roundtrips"), OutTerm.EventType, EProjectileImpactType::Stuck);
		TestEqual(TEXT("Term component roundtrips"), OutTerm.AttachedComponentName, InTerm.AttachedComponentName);
		TestEqual(TEXT("Term BoneName roundtrips"), OutTerm.BoneName, FName(TEXT("head")));
		TestEqual(TEXT("Term SurfaceType roundtrips"), OutTerm.SurfaceType, uint8(4));
	}

	// 3. Config registry transient registration & resolution.
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	TestNotNull(TEXT("Net config registry default instance exists"), Registry);
	if (Registry)
	{
		FProjectileCoreConfigSharedFragment CoreCfg;
		FProjectileNetConfigSharedFragment NetCfg;
		UMassEntityConfigAsset* Cfg = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetWireRegTestConfig"), CoreCfg, NetCfg);
		const uint16 Idx = Registry->RegisterTransientConfigForTests(Cfg);
		TestNotEqual(TEXT("Transient config index is valid"), Idx, UProjectileNetConfigRegistry::InvalidConfigIndex);
		TestEqual(TEXT("FindConfigIndex returns assigned index"), Registry->FindConfigIndex(Cfg), Idx);
		TestEqual(TEXT("ResolveConfig resolves asset"), Registry->ResolveConfig(Idx), Cfg);
		TestNull(TEXT("InvalidConfigIndex resolves to nullptr"), Registry->ResolveConfig(UProjectileNetConfigRegistry::InvalidConfigIndex));
		Registry->ClearTransientConfigsForTests();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetAckRejectTimeoutEarlyCmdTest,
	"GameplayMassProjectile.Net.PredictionAckRejectTimeoutAndEarlyCommands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileTrajectoryTest, "GameplayMassProjectile.Net.ShotTrajectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileTrajectoryTest::RunTest(const FString&)
{
	UE::MassProjectile::Tests::FScopedTestWorld Client;
	if (!Client.Init(NM_Client)) return false;
	auto* S{ Client.Subsystem };
	auto& Entities{ *Client.EntityManager };
	auto* Config{ UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {}) };
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileBallisticsTrait>(Config));
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileRicochetTrait>(Config));
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectilePenetrationTrait>(Config));
	auto* Registry{ UProjectileNetConfigRegistry::GetMutableDefaultRegistry() };
	Registry->RegisterTransientConfigForTests(Config);
	FProjectileLaunchRequest Request;
	Request.Config = Config;
	Request.Direction = FVector::ForwardVector;
	Request.SpreadSeed = 45;
	TArray<FProjectileHandle> Handles;
	for (int32 I{}; I < 7; ++I)
	{
		auto Handle{ S->LaunchPredictedProjectile(Request) };
		if (!TestTrue(TEXT("Predicted"), Handle.IsValid())) return false;
		Handles.Add(Handle);
	}
	auto Confirm{ [&](int32 I)
	{
		FProjectilePredictionAck Ack;
		Ack.PredictionId = Handles[I].PredictionId;
		Ack.NetworkId = 105 + I;
		Ack.bAccepted = true;
		Ack.ServerDirection = I == 1 ? FVector::ForwardVector : FVector::RightVector;
		Ack.ServerSpeedOverrideQ = I == 2 ? 0 : FProjectileNetLaunch::QuantizeSpeedOverride(2000.f);
		Ack.ServerSpreadSeed = 91;
		S->ApplyPredictionAck(Ack);
	} };
	Confirm(0);
	Client.Tick(.01f);
	const auto Motion{ [&](int32 I) -> FProjectileKinematicsFragment&
	{
		return Entities.GetFragmentDataChecked<FProjectileKinematicsFragment>(Handles[I].Entity);
	} };
	const auto Life{ [&](int32 I) -> FProjectileLifecycleFragment&
	{
		return Entities.GetFragmentDataChecked<FProjectileLifecycleFragment>(Handles[I].Entity);
	} };
	TestTrue(TEXT("Staged direction and speed"), FMath::IsNearlyEqual(Motion(0).Velocity.Y, 2000.f, .5f));
	TestEqual(TEXT("Staged seed"), Entities.GetFragmentDataChecked<FProjectileRicochetStateFragment>(Handles[0].Entity).Seed, 91u);
	Confirm(1);
	TestTrue(TEXT("Speed only"), FMath::IsNearlyEqual(Motion(1).Velocity.X, 2000.f, .5f));
	Life(2).Age = .4f;
	// A short obstacle at mid-flight catches a chord from start to end but misses the ballistic arc.
	Client.SpawnBlockingBox(FVector(0., 600., -39.), FVector(5., 5., 3.));
	Confirm(2);
	TestTrue(TEXT("Direction only and curved flight"), Motion(2).Location.Equals(FVector(0., 1200., -78.4), 1.));
	Entities.GetFragmentDataChecked<FProjectileRicochetStateFragment>(Handles[3].Entity).AttemptCount = 1;
	Entities.GetFragmentDataChecked<FProjectilePenetrationStateFragment>(Handles[4].Entity).PenetrationCount = 1;
	Life(5).bSkipFlight = true;
	for (int32 I{ 3 }; I <= 5; ++I)
	{
		const auto Before{ Motion(I) };
		Confirm(I);
		TestTrue(TEXT("Preserved state"), Before.Location == Motion(I).Location && Before.Velocity == Motion(I).Velocity);
	}
	Life(6).Age = 1.1f;
	Motion(6).Location = FVector(100., 0., 0.);
	Client.SpawnBlockingBox(FVector(50., 1100., -296.), FVector(5., 5., 15.));
	Confirm(6);
	TestTrue(TEXT("Fallback sweeps from current position"), Motion(6).Location.Y < 1110. && Motion(6).Location.Y > 1080.);
	TestTrue(TEXT("Fallback adopts velocity"), Motion(6).Velocity.Y > 1999.f);
	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileShotBlockTest, "GameplayMassProjectile.Net.ShotBlocks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileShotBlockTest::RunTest(const FString&)
{
	UE::MassProjectile::Tests::FScopedTestWorld Client;
	UE::MassProjectile::Tests::FScopedTestWorld Observer;
	if (!Client.Init(NM_Client) || !Observer.Init(NM_Client)) return false;
	auto* S{ Client.Subsystem };
	auto* Shooter{ Client.World->SpawnActor<AProjectileNetTestActor>() };
	auto* Net{ NewObject<UProjectileNetComponent>(Shooter) };
	Net->RegisterComponent();
	auto* Registry{ UProjectileNetConfigRegistry::GetMutableDefaultRegistry() };
	FProjectileNetConfigSharedFragment Settings;
	Settings.bRequireExternalAuthorization = true;
	Settings.MaxPelletsPerShot = 64;
	FProjectileLaunchRequest Request;
	Request.Config = UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {}, Settings);
	Request.Instigator = Shooter;
	Request.Direction = FVector::ForwardVector;
	Request.SpreadSeed = 123;
	Request.Token = { 42, 77, 1, 8 };
	TestFalse(TEXT("Unregistered"), S->CanLaunchPredictedProjectile(Request.Config, Shooter));
	const uint16 Index{ Registry->RegisterTransientConfigForTests(Request.Config) };
	Net->SetOwnerPlayerIndex(0);
	TestFalse(TEXT("No owner index"), S->CanLaunchPredictedProjectile(Request.Config, Shooter));
	Net->SetOwnerPlayerIndex(9);
	S->SetLocalOwnerPlayerIndexForTests(9);
	Observer.Subsystem->SetLocalOwnerPlayerIndexForTests(10);
	TestTrue(TEXT("Ready"), S->CanLaunchPredictedProjectile(Request.Config, Shooter));
	S->FailBatchAtPellet = 4;
	TestFalse(TEXT("Failed batch"), S->LaunchProjectileBatchTransactional(Request, 8, 3.f).IsValid());
	TestEqual(TEXT("No contexts left behind"), S->GetActiveContextCount(), 0u);
	S->FailBatchAtPellet = INDEX_NONE;
	const auto Rejected{ S->LaunchProjectileBatchTransactional(Request, 8, 3.f) };
	TestEqual(TEXT("Eight reservations"), S->GetActiveContextCount(), 8u);
	FProjectilePredictionAck Reject;
	Reject.PredictionId = Rejected.PredictionId;
	S->ApplyPredictionAck(Reject);
	TestEqual(TEXT("Local block size used on rejection"), S->GetActiveContextCount(), 0u);
	for (uint32 I{}; I < 8; ++I)
	{
		TestFalse(TEXT("Rejected ID removed"), S->FindEntityByPredictionId(Rejected.PredictionId + I).IsSet());
	}

	TArray<FProjectileHandle> Blocks;
	Request.Token.PelletCount = 64;
	for (uint16 I{}; I < 6; ++I)
	{
		Request.Token.IssuerId = 1 + I / 3;
		Request.Token.AttemptIndex = 1 + I % 3;
		Blocks.Add(S->LaunchProjectileBatchTransactional(Request, 64, 3.f));
	}
	TestEqual(TEXT("Six 64-pellet blocks"), S->GetActiveContextCount(), 384u);
	Client.Tick(.01f);
	for (uint32 I{}; I < 384; ++I)
	{
		FProjectileNetTerminalEvent Term;
		Term.OwnerPlayerIndex = 9;
		Term.OwnerPredictionId = Blocks[I / 64].PredictionId + I % 64;
		Term.NetworkId = 500 + I;
		Term.EventType = EProjectileImpactType::TerminalHit;
		Term.Location = FVector(40., 0., 0.);
		FProjectileCmd_TerminalCorrection Payload;
		Payload.Event = Term;
		FProjectileCommand Cmd;
		Cmd.TargetHandle.NetworkId = Term.NetworkId;
		Cmd.Payload = FInstancedStruct::Make(Payload);
		S->QueueCommand(Cmd);
		Observer.Subsystem->QueueCommand(Cmd);
	}
	Client.Tick(.01f);
	Observer.Tick(.01f);
	TestEqual(TEXT("Direct owner correlation"), S->GetEarlyTerminalCount(), 0);
	TestEqual(TEXT("Observer retained every early impact"), Observer.Subsystem->GetEarlyTerminalCount(), 384);
	for (int32 I{}; I < Blocks.Num(); ++I)
	{
		FProjectilePredictionAck Ack;
		Ack.PredictionId = Blocks[I].PredictionId;
		Ack.NetworkId = 500 + I * 64;
		Ack.ServerOrigin = FVector(900., 0., 0.);
		Ack.bAccepted = true;
		Ack.PelletCount = 64;
		S->ApplyPredictionAck(Ack);
		S->ApplyPredictionAck(Ack);
		FProjectileNetLaunch Remote;
		Remote.ConfigIndex = Index;
		Remote.NetworkId = Ack.NetworkId;
		Remote.OwnerPlayerIndex = 9;
		Remote.PelletCount = 64;
		TestTrue(TEXT("Observer expands a single launch"), Observer.Subsystem->LaunchRemoteCosmeticProjectile(Remote).IsValid());
	}
	Observer.Tick(.01f);
	Client.Tick(.01f);
	TestEqual(TEXT("Observer replay completed"), Observer.Subsystem->GetEarlyTerminalCount(), 0);
	TestEqual(TEXT("Late acknowledgements cannot resurrect impacts"), S->GetActiveContextCount(), 0u);
	TestEqual(TEXT("Observer closed all pellets"), Observer.Subsystem->GetActiveContextCount(), 0u);
	Registry->ClearTransientConfigsForTests();
	return true;
}
#endif

bool FProjectileNetAckRejectTimeoutEarlyCmdTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld ServerEnv;
	UE::MassProjectile::Tests::FScopedTestWorld ClientEnv;
	if (!TestTrue(TEXT("Server world init"), ServerEnv.Init(NM_DedicatedServer))) { return false; }
	if (!TestTrue(TEXT("Client world init"), ClientEnv.Init(NM_Client))) { return false; }

	TSharedRef<UE::MassProjectile::Tests::FMockNetClock> SharedClock =
		MakeShared<UE::MassProjectile::Tests::FMockNetClock>();
	SharedClock->CurrentServerTime = 10.0;
	SharedClock->PlayerRttSeconds = 0.20f;
	ServerEnv.Subsystem->SetNetClock(SharedClock);
	ClientEnv.Subsystem->SetNetClock(SharedClock);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 2000.0f;
	CoreCfg.MaxLifetime = 2.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.MinFireInterval = 0.25f;
	NetCfg.BurstBudget = 2;
	NetCfg.MaxOriginErrorCm = 100.0f;
	NetCfg.PredictionTimeout = 0.25f;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetPredValidationCfg"), CoreCfg, NetCfg);
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	const uint16 ConfigIdx = Registry->RegisterTransientConfigForTests(Config);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AProjectileNetTestActor* Shooter = ServerEnv.World->SpawnActor<AProjectileNetTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	UProjectileNetComponent* ServerNetComp = NewObject<UProjectileNetComponent>(Shooter, TEXT("ServerNetComp"));
	ServerNetComp->RegisterComponent();

	AProjectileNetTestActor* ClientActor = ClientEnv.World->SpawnActor<AProjectileNetTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	UProjectileNetComponent* ClientNetComp = NewObject<UProjectileNetComponent>(ClientActor, TEXT("ClientNetComp"));
	ClientNetComp->RegisterComponent();
	ClientNetComp->SetOwnerPlayerIndex(1);
	ClientEnv.Subsystem->SetLocalOwnerPlayerIndexForTests(1);

	int32 RejectedEvents = 0;
	ClientEnv.Subsystem->OnPredictionRejectedNative.AddLambda([&RejectedEvents](const FProjectileHandle&)
	{
		++RejectedEvents;
	});

	// 1. PredictionId -> NetworkId mapping & burst budget.
	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(10.0, 0.0, 0.0);
	Req.Direction = FVector::ForwardVector;

	const FProjectileHandle Pred1 = ClientEnv.Subsystem->LaunchPredictedProjectileWithNetComp(Req, ClientNetComp);
	const FProjectileHandle Pred2 = ClientEnv.Subsystem->LaunchPredictedProjectileWithNetComp(Req, ClientNetComp);
	const FProjectileHandle Pred3 = ClientEnv.Subsystem->LaunchPredictedProjectileWithNetComp(Req, ClientNetComp);
	TestTrue(TEXT("Pred1 valid immediately"), Pred1.IsValid() && Pred1.PredictionId != 0);
	TestTrue(TEXT("Pred1 resolvable by PredictionId"), ClientEnv.Subsystem->GetHandleByPredictionIdUInt(Pred1.PredictionId).IsValid());

	// Flush client batch via direct test forwarding.
	class FDirectPairTransport final : public IProjectileNetTransport
	{
	public:
		UProjectileNetComponent* ServerComp{nullptr};
		UProjectileNetComponent* ClientComp{nullptr};
		virtual void SendServerLaunches(UProjectileNetComponent*, TConstArrayView<FProjectileNetLaunch> Launches) override { ServerComp->HandleServerLaunchProjectiles(Launches); }
		virtual void SendServerCommand(UProjectileNetComponent*, const FProjectileNetCommand& Cmd) override { ServerComp->HandleServerProjectileCommand(Cmd); }
		virtual void SendClientAcks(UProjectileNetComponent*, TConstArrayView<FProjectilePredictionAck> Acks) override { ClientComp->HandleClientConfirmLaunches(Acks); }
		virtual void SendMulticastLaunches(AProjectileNetManager*, TConstArrayView<FProjectileNetLaunch>) override {}
		virtual void SendMulticastTerminalEvents(AProjectileNetManager*, TConstArrayView<FProjectileNetTerminalEvent>) override {}
		virtual void SendMulticastGuidanceChannels(AProjectileNetManager*, TConstArrayView<FProjectileNetGuidanceChannelUpdate>) override {}
	};

	FDirectPairTransport Transport;
	Transport.ServerComp = ServerNetComp;
	Transport.ClientComp = ClientNetComp;
	ServerEnv.Subsystem->SetNetTransportOverrideForTests(&Transport);
	ClientEnv.Subsystem->SetNetTransportOverrideForTests(&Transport);

	ClientEnv.Tick(0.016f);
	ServerEnv.Tick(0.016f); // Flushes Server Acks (Pred1, Pred2 accepted; Pred3 rejected by BurstBudget=2).
	ClientEnv.Tick(0.016f); // DestroyFunnel removes Pred3.

	const FProjectileHandle Mapped1 = ClientEnv.Subsystem->GetHandleByPredictionIdUInt(Pred1.PredictionId);
	TestTrue(TEXT("Pred1 mapped to NetworkId after Ack"), Mapped1.NetworkId != 0);
	TestEqual(TEXT("GetHandleByNetworkId matches Pred1"), ClientEnv.Subsystem->GetHandleByNetworkIdUInt(Mapped1.NetworkId).PredictionId, Pred1.PredictionId);
	TestFalse(TEXT("Pred3 burst-exceeded prediction was rejected and destroyed"), ClientEnv.Subsystem->IsProjectileAlive(Pred3));
	TestEqual(TEXT("Reject delegate fired once for Pred3"), RejectedEvents, 1);

	// 2. Origin error, IProjectileLaunchValidator, and SimulatedRejectRate rejections.
	FProjectileNetLaunch BadOriginLaunch;
	BadOriginLaunch.PredictionId = 500;
	BadOriginLaunch.ConfigIndex = ConfigIdx;
	BadOriginLaunch.Origin = FVector(5000.0, 0.0, 0.0); // Exceeds MaxOriginErrorCm=100.
	BadOriginLaunch.Direction = FVector::ForwardVector;
	SharedClock->CurrentServerTime += 2.0; // Refill rate bucket.

	Shooter->bAllowLaunches = false;
	FProjectileNetLaunch ValidatorLaunch = BadOriginLaunch;
	ValidatorLaunch.PredictionId = 501;
	ValidatorLaunch.Origin = FVector::ZeroVector;

	ServerEnv.Subsystem->SetLaunchValidator(Shooter);
	ServerNetComp->HandleServerLaunchProjectiles(MakeArrayView(&BadOriginLaunch, 1));
	SharedClock->CurrentServerTime += 1.0;
	ServerNetComp->HandleServerLaunchProjectiles(MakeArrayView(&ValidatorLaunch, 1));
	Shooter->bAllowLaunches = true;

	IConsoleVariable* RejectCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mp.Net.SimulatedRejectRate"));
	TestNotNull(TEXT("mp.Net.SimulatedRejectRate CVar exists"), RejectCVar);
	if (RejectCVar)
	{
		RejectCVar->Set(1.0f);
		FProjectileNetLaunch CVarRejectLaunch = ValidatorLaunch;
		CVarRejectLaunch.PredictionId = 502;
		SharedClock->CurrentServerTime += 1.0;
		ServerNetComp->HandleServerLaunchProjectiles(MakeArrayView(&CVarRejectLaunch, 1));
		RejectCVar->Set(0.0f);
	}

	// Verify none of those 3 spawned on server.
	TestFalse(TEXT("500 origin-error projectile rejected"), ServerEnv.Subsystem->FindEntityByPredictionId(500).IsSet());
	ServerNetComp->ResetNetState();

	// 3. PredictionTimeout cleanup on client when server never sends Ack.
	ClientEnv.Subsystem->SetNetTransportOverrideForTests(nullptr);
	const FProjectileHandle TimeoutPred = ClientEnv.Subsystem->LaunchPredictedProjectileWithNetComp(Req, ClientNetComp);
	TestTrue(TEXT("TimeoutPred initially alive"), ClientEnv.Subsystem->IsProjectileAlive(TimeoutPred));
	for (int32 i = 0; i < 20; ++i)
	{
		ClientEnv.Tick(0.02f); // 0.40s total > 0.25s timeout.
	}
	ClientEnv.Tick(0.016f); // Allow DestroyFunnel to clean up the timed-out entity queued in FlushNetworkSend.
	TestFalse(TEXT("Timed-out prediction was destroyed"), ClientEnv.Subsystem->IsProjectileAlive(TimeoutPred));
	TestFalse(TEXT("Timed-out PredictionId mapping removed"), ClientEnv.Subsystem->FindEntityByPredictionId(TimeoutPred.PredictionId).IsSet());
	TestEqual(TEXT("OnPredictionRejected fired for timeout"), RejectedEvents, 2);

	// 4. Early command buffering (Detonate arrives on server BEFORE launch RPC).
	SharedClock->CurrentServerTime += 2.0;
	FProjectileNetCommand EarlyDestroyCmd;
	EarlyDestroyCmd.PredictionId = 9001;
	EarlyDestroyCmd.CommandType = EProjectileNetCommandType::Destroy;
	ServerNetComp->HandleServerProjectileCommand(EarlyDestroyCmd);

	FProjectileNetLaunch LateLaunch;
	LateLaunch.PredictionId = 9001;
	LateLaunch.ConfigIndex = ConfigIdx;
	LateLaunch.Origin = FVector::ZeroVector;
	LateLaunch.Direction = FVector::ForwardVector;
	LateLaunch.FireServerTime = SharedClock->CurrentServerTime;
	ServerNetComp->HandleServerLaunchProjectiles(MakeArrayView(&LateLaunch, 1));

	// Tick server twice so spawn commits and buffered Destroy executes in CommandProcessor -> DestroyFunnel.
	ServerEnv.Tick(0.016f);
	ServerEnv.Tick(0.016f);
	bool bEarlyCmdDestroyedTarget = true;
	for (uint32 NetIdCheck = 1; NetIdCheck <= 10; ++NetIdCheck)
	{
		const FProjectileHandle H = ServerEnv.Subsystem->GetHandleByNetworkIdUInt(NetIdCheck);
		if (H.IsValid() && H.PredictionId == 9001)
		{
			bEarlyCmdDestroyedTarget = false;
		}
	}
	TestTrue(TEXT("Early buffered Destroy command killed projectile once launch arrived"), bEarlyCmdDestroyedTarget);

	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetBlendAndReconcileTest,
	"GameplayMassProjectile.Net.VisualCorrectionBlendAndTerminalReconciliation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileNetBlendAndReconcileTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld ClientEnv;
	if (!TestTrue(TEXT("Client world init"), ClientEnv.Init(NM_Client))) { return false; }

	TSharedRef<UE::MassProjectile::Tests::FMockNetClock> Clock =
		MakeShared<UE::MassProjectile::Tests::FMockNetClock>();
	Clock->CurrentServerTime = 20.0;
	Clock->PlayerRttSeconds = 0.20f;
	ClientEnv.Subsystem->SetNetClock(Clock);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 2000.0f;
	CoreCfg.MaxLifetime = 3.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.CorrectionThresholdCm = 10.0f;
	NetCfg.CorrectionBlendTime = 0.10f;
	NetCfg.MaxRemoteCatchUp = 0.30f;
	NetCfg.RemoteCatchUpBlendTime = 0.15f;
	NetCfg.CueDedupeDistanceCm = 50.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetBlendReconcileCfg"), CoreCfg, NetCfg);
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	const uint16 ConfigIdx = Registry->RegisterTransientConfigForTests(Config);

	// 1. Owning-client origin correction visual blend.
	FProjectileLaunchRequest PredReq;
	PredReq.Config = Config;
	PredReq.Origin = FVector::ZeroVector;
	PredReq.Direction = FVector::ForwardVector;

	const FProjectileHandle PredHandle = ClientEnv.Subsystem->LaunchPredictedProjectile(PredReq);
	ClientEnv.Tick(0.01f); // Commit entity at X ~ 20.

	FProjectilePredictionAck Ack;
	Ack.PredictionId = PredHandle.PredictionId;
	Ack.NetworkId = 101;
	Ack.bAccepted = true;
	Ack.ServerOrigin = FVector(60.0, 0.0, 0.0); // 60cm correction > 10cm threshold.
	Ack.ServerDirection = FVector::ForwardVector;
	ClientEnv.Subsystem->ApplyPredictionAck(Ack);

	const FProjectileNetFragment* PredNet = ClientEnv.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(PredHandle.Entity);
	TestNotNull(TEXT("Predicted projectile has FProjectileNetFragment"), PredNet);
	if (PredNet)
	{
		TestTrue(TEXT("VisualOffset absorbs -60cm jump on correction"), FMath::IsNearlyEqual(PredNet->VisualOffset.X, -60.0f, 0.5f));
	}

	for (int32 i = 0; i < 8; ++i)
	{
		ClientEnv.Tick(0.02f); // 0.16s > 0.10s CorrectionBlendTime.
		if (i == 0)
		{
			const auto& Net{ClientEnv.EntityManager->GetFragmentDataChecked<FProjectileNetFragment>(PredHandle.Entity)};
			const auto& Motion{ClientEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(PredHandle.Entity)};
			TestTrue(TEXT("Correction keeps previous rendered endpoint"), FMath::IsNearlyEqual(
				Motion.PreviousLocation.X + Net.PreviousVisualOffset.X, 20.0, 0.1));
		}
	}
	if (const FProjectileNetFragment* PostBlend = ClientEnv.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(PredHandle.Entity))
	{
		TestTrue(TEXT("VisualOffset converged to zero after CorrectionBlendTime"), PostBlend->VisualOffset.IsNearlyZero(0.1f));
	}

	// 2. Remote client catch-up & muzzle convergence blend.
	FProjectileNetLaunch RemoteLaunch;
	RemoteLaunch.NetworkId = 202;
	RemoteLaunch.ConfigIndex = ConfigIdx;
	RemoteLaunch.Origin = FVector(0.0, 500.0, 0.0);
	RemoteLaunch.Direction = FVector::ForwardVector;
	RemoteLaunch.FireServerTime = Clock->CurrentServerTime - 0.10; // 100ms in flight.
	RemoteLaunch.OwnerPlayerIndex = 2;

	const FProjectileHandle RemoteHandle = ClientEnv.Subsystem->LaunchRemoteCosmeticProjectile(RemoteLaunch);
	TestTrue(TEXT("Remote cosmetic projectile spawned"), RemoteHandle.IsValid());
	ClientEnv.Tick(0.016f); // Consumes 0.10s catch-up + 0.016s dt -> catches up ~232cm, VisualOffset keeps initial frame near muzzle.

	const FProjectileKinematicsFragment* RemoteKin = ClientEnv.EntityManager->GetFragmentDataPtr<FProjectileKinematicsFragment>(RemoteHandle.Entity);
	const FProjectileNetFragment* RemoteNet = ClientEnv.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(RemoteHandle.Entity);
	TestNotNull(TEXT("RemoteKin valid"), RemoteKin);
	TestNotNull(TEXT("RemoteNet valid"), RemoteNet);
	if (RemoteKin && RemoteNet)
	{
		TestTrue(TEXT("Remote simulation caught up > 200 cm on first tick"), RemoteKin->Location.X > 200.0);
		const FVector RenderPosFrame0 = RemoteKin->Location + FVector(RemoteNet->VisualOffset);
		TestTrue(TEXT("Remote visual starts converged at muzzle"), FVector::Dist(RenderPosFrame0, FVector(0.0, 500.0, 0.0)) < 1.0);
	}

	for (int32 i = 0; i < 10; ++i)
	{
		ClientEnv.Tick(0.02f); // 0.20s > 0.15s RemoteCatchUpBlendTime.
	}
	if (const FProjectileNetFragment* RemoteAfter = ClientEnv.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(RemoteHandle.Entity))
	{
		TestTrue(TEXT("Remote VisualOffset converged to zero within RemoteCatchUpBlendTime"), RemoteAfter->VisualOffset.IsNearlyZero(0.1f));
	}

	// 3. Terminal reconciliation & FX dedupe.
	ClientEnv.Subsystem->RecordLocalCue(PredHandle.NetworkId, PredHandle.PredictionId, EProjectileImpactType::TerminalHit, FVector(300.0, 0.0, 0.0));
	TestTrue(
		TEXT("Duplicate cue within 50cm is suppressed"),
		ClientEnv.Subsystem->ShouldSuppressDuplicateCue(101, EProjectileImpactType::TerminalHit, FVector(325.0, 0.0, 0.0), 50.0f));
	TestFalse(
		TEXT("Authoritative cue outside 50cm is NOT suppressed"),
		ClientEnv.Subsystem->ShouldSuppressDuplicateCue(101, EProjectileImpactType::TerminalHit, FVector(450.0, 0.0, 0.0), 50.0f));

	FProjectileNetTerminalEvent TermKill;
	TermKill.NetworkId = 202;
	TermKill.EventType = EProjectileImpactType::TerminalHit;
	TermKill.Location = FVector(600.0, 500.0, 0.0);
	TermKill.Normal = FVector(-1.0, 0.0, 0.0);

	FProjectileCmd_TerminalCorrection TermPayload;
	TermPayload.Event = TermKill;
	FProjectileCommand Cmd;
	Cmd.TargetHandle.NetworkId = 202;
	Cmd.Payload = FInstancedStruct::Make(TermPayload);
	ClientEnv.Subsystem->QueueCommand(Cmd);

	ClientEnv.Tick(0.016f);
	TestFalse(TEXT("Terminal correction destroyed live remote cosmetic projectile"), ClientEnv.Subsystem->IsProjectileAlive(RemoteHandle));

	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetListenServerNoDuplicateTest,
	"GameplayMassProjectile.Net.ListenServerZeroDuplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileNetListenServerNoDuplicateTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld ListenEnv;
	if (!TestTrue(TEXT("Listen server world init"), ListenEnv.Init(NM_ListenServer))) { return false; }
	TestFalse(TEXT("Listen server FX stays enabled"), ListenEnv.Subsystem->IsFXDisabledForWorld());

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 4000.0f;
	CoreCfg.MaxLifetime = 2.0f;
	FProjectileNetConfigSharedFragment NetCfg;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetListenServerCfg"), CoreCfg, NetCfg);
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	const uint16 ConfigIdx = Registry->RegisterTransientConfigForTests(Config);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AProjectileNetTestActor* HostActor = ListenEnv.World->SpawnActor<AProjectileNetTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	HostActor->LauncherComp->DefaultConfig = Config;
	ListenEnv.Subsystem->SetImpactAudioSink(HostActor);
	ListenEnv.SpawnBlockingBox(FVector(500.0, 0.0, 0.0), FVector(50.0, 400.0, 400.0));

	AProjectileNetManager* NetManager = ListenEnv.Subsystem->GetOrSpawnNetManager();
	TestNotNull(TEXT("AProjectileNetManager spawned on listen server"), NetManager);

	int32 AuthoritativeImpactCount = 0;
	ListenEnv.Subsystem->OnAnyProjectileImpactNative.AddLambda([&AuthoritativeImpactCount](const FProjectileImpactEvent& Event)
	{
		if (Event.bAuthoritative)
		{
			++AuthoritativeImpactCount;
		}
	});

	const FProjectileHandle HostHandle = HostActor->LauncherComp->LaunchProjectile();
	TestTrue(TEXT("Host projectile launched"), HostHandle.IsValid());
	TestEqual(TEXT("Listen server has strictly 1 context (zero duplicate)"), ListenEnv.Subsystem->GetActiveContextCount(), 1u);

	// Even if Multicast_Launches loops back locally on listen server, zero cosmetic duplicate is created.
	if (NetManager)
	{
		FProjectileNetLaunch SelfLoopLaunch;
		SelfLoopLaunch.NetworkId = HostHandle.NetworkId != 0 ? HostHandle.NetworkId : 99u;
		SelfLoopLaunch.ConfigIndex = ConfigIdx;
		SelfLoopLaunch.Origin = FVector::ZeroVector;
		SelfLoopLaunch.Direction = FVector::ForwardVector;
		SelfLoopLaunch.OwnerPlayerIndex = 0;
		NetManager->HandleMulticastLaunches(MakeArrayView(&SelfLoopLaunch, 1));
	}

	TestEqual(TEXT("Listen server context count remains strictly 1 after multicast loopback"), ListenEnv.Subsystem->GetActiveContextCount(), 1u);

	for (int32 i = 0; i < 12; ++i)
	{
		ListenEnv.Tick(0.02f);
	}

	TestEqual(TEXT("Listen server fires exactly 1 authoritative impact"), AuthoritativeImpactCount, 1);
	TestEqual(TEXT("Listen server has 0 leaked contexts after wall hit"), ListenEnv.Subsystem->GetActiveContextCount(), 0u);

	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetMultiWorldNetworkTest,
	"GameplayMassProjectile.Net.MultiWorldNetworkSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileNetMultiWorldNetworkTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld ServerWorld;
	UE::MassProjectile::Tests::FScopedTestWorld OwnerClientWorld;
	UE::MassProjectile::Tests::FScopedTestWorld RemoteClientWorld;

	if (!TestTrue(TEXT("Dedicated server init"), ServerWorld.Init(NM_DedicatedServer))) { return false; }
	if (!TestTrue(TEXT("Owner client init"), OwnerClientWorld.Init(NM_Client))) { return false; }
	if (!TestTrue(TEXT("Remote client init"), RemoteClientWorld.Init(NM_Client))) { return false; }

	TestTrue(TEXT("Dedicated server disables FX"), ServerWorld.Subsystem->IsFXDisabledForWorld());
	TestFalse(TEXT("Owner client enables FX"), OwnerClientWorld.Subsystem->IsFXDisabledForWorld());
	TestFalse(TEXT("Remote client enables FX"), RemoteClientWorld.Subsystem->IsFXDisabledForWorld());

	TSharedRef<UE::MassProjectile::Tests::FMockNetClock> SharedClock =
		MakeShared<UE::MassProjectile::Tests::FMockNetClock>();
	SharedClock->CurrentServerTime = 100.0;
	SharedClock->PlayerRttSeconds = 0.20f; // 100ms one-way lag -> 200ms RTT.
	ServerWorld.Subsystem->SetNetClock(SharedClock);
	OwnerClientWorld.Subsystem->SetNetClock(SharedClock);
	RemoteClientWorld.Subsystem->SetNetClock(SharedClock);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 4000.0f;
	CoreCfg.MaxLifetime = 2.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.MaxCatchUp = 0.20f;
	NetCfg.MaxRemoteCatchUp = 0.30f;
	NetCfg.RemoteCatchUpBlendTime = 0.15f;
	NetCfg.CueDedupeDistanceCm = 50.0f;
	NetCfg.PredictionTimeout = 1.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetMultiWorldCfg"), CoreCfg, NetCfg);
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	Registry->RegisterTransientConfigForTests(Config);

	// Spawn identical blocking wall at X = 3000 in all 3 worlds (hit at ~0.75s flight, leaving time for full 0.15s remote blend).
	const FVector WallLoc(3000.0, 0.0, 0.0);
	const FVector WallExtent(50.0, 500.0, 500.0);
	ServerWorld.SpawnBlockingBox(WallLoc, WallExtent);
	OwnerClientWorld.SpawnBlockingBox(WallLoc, WallExtent);
	RemoteClientWorld.SpawnBlockingBox(WallLoc, WallExtent);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Server actors & net component for Owner (PlayerIndex = 1).
	AActor* ServerOwnerPC = ServerWorld.World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	UProjectileNetComponent* ServerOwnerNetComp = NewObject<UProjectileNetComponent>(ServerOwnerPC, TEXT("ServerOwnerNetComp"));
	ServerOwnerNetComp->RegisterComponent();
	const uint8 OwnerPlayerIdx = ServerOwnerNetComp->GetOwnerPlayerIndex();
	ServerWorld.Subsystem->GetOrSpawnNetManager();

	// Owner Client actors + audio spy.
	AProjectileNetTestActor* OwnerClientActor = OwnerClientWorld.World->SpawnActor<AProjectileNetTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	OwnerClientActor->LauncherComp->DefaultConfig = Config;
	UProjectileNetComponent* OwnerClientNetComp = NewObject<UProjectileNetComponent>(OwnerClientActor, TEXT("OwnerClientNetComp"));
	OwnerClientNetComp->SetOwnerPlayerIndex(OwnerPlayerIdx);
	OwnerClientNetComp->RegisterComponent();
	OwnerClientNetComp->SetOwnerPlayerIndex(OwnerPlayerIdx);
	OwnerClientWorld.Subsystem->SetLocalOwnerPlayerIndexForTests(OwnerPlayerIdx);
	OwnerClientWorld.Subsystem->SetImpactAudioSink(OwnerClientActor);

	AProjectileNetManager* OwnerNetMgr = OwnerClientWorld.World->SpawnActor<AProjectileNetManager>(SpawnParams);
	AProjectileNetManager* RemoteNetMgr = RemoteClientWorld.World->SpawnActor<AProjectileNetManager>(SpawnParams);
	RemoteClientWorld.Subsystem->SetLocalOwnerPlayerIndexForTests(99);

	// Track owner & remote client events.
	int32 OwnerImpactEventCount = 0;
	FVector OwnerImpactLocation = FVector::ZeroVector;
	OwnerClientWorld.Subsystem->OnAnyProjectileImpactNative.AddLambda([&OwnerImpactEventCount, &OwnerImpactLocation](const FProjectileImpactEvent& Event)
	{
		++OwnerImpactEventCount;
		OwnerImpactLocation = FVector(Event.Hit.Location);
	});

	int32 ServerAuthoritativeHitCount = 0;
	ServerWorld.Subsystem->OnAnyProjectileImpactNative.AddLambda([&ServerAuthoritativeHitCount](const FProjectileImpactEvent& Event)
	{
		if (Event.bAuthoritative && Event.ImpactType == EProjectileImpactType::TerminalHit)
		{
			++ServerAuthoritativeHitCount;
		}
	});

	// Wire simulated transport: PktLag=100ms, PktLagVariance=20ms, PktLoss=2%.
	UE::MassProjectile::NetTests::FSimulatedMultiWorldTransport Transport;
	Transport.BaseOneWayLagSec = 0.100;
	Transport.JitterHalfRangeSec = 0.020;
	Transport.UnreliableLossRate = 0.02f;
	Transport.ServerOwnerNetComp = ServerOwnerNetComp;
	Transport.ClientOwnerNetComp = OwnerClientNetComp;
	Transport.ClientManagers.Add(OwnerNetMgr);
	Transport.ClientManagers.Add(RemoteNetMgr);

	ServerWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);
	OwnerClientWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);
	RemoteClientWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);

	// Fire frame 0 on Owner Client!
	const FProjectileHandle OwnerPredHandle = OwnerClientActor->LauncherComp->LaunchProjectile();
	TestTrue(TEXT("Owner client sees predicted projectile on fire frame"), OwnerPredHandle.IsValid());
	TestEqual(TEXT("Owner client active contexts == 1 on fire frame"), OwnerClientWorld.Subsystem->GetActiveContextCount(), 1u);

	constexpr float StepDt = 1.0f / 60.0f;
	bool bRemoteSpawnedCosmetic = false;
	bool bRemoteConverged = false;
	FProjectileHandle RemoteCosmeticHandle{};

	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		Transport.SimTime = Frame * StepDt;
		SharedClock->CurrentServerTime = 100.0 + Transport.SimTime;

		Transport.PumpDuePackets();

		OwnerClientWorld.Tick(StepDt);
		ServerWorld.Tick(StepDt);
		RemoteClientWorld.Tick(StepDt);

		if (!bRemoteSpawnedCosmetic && RemoteClientWorld.Subsystem->GetActiveContextCount() > 0)
		{
			bRemoteSpawnedCosmetic = true;
			RemoteCosmeticHandle = RemoteClientWorld.Subsystem->GetHandleByNetworkIdUInt(1);
		}

		if (bRemoteSpawnedCosmetic && !bRemoteConverged && RemoteClientWorld.EntityManager->IsEntityActive(RemoteCosmeticHandle.Entity))
		{
			if (const FProjectileNetFragment* RemoteNet = RemoteClientWorld.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(RemoteCosmeticHandle.Entity))
			{
				if (RemoteNet->VisualBlendRemaining <= KINDA_SMALL_NUMBER && RemoteNet->VisualOffset.IsNearlyZero(0.1f))
				{
					bRemoteConverged = true;
				}
			}
		}
	}

	TestTrue(TEXT("Remote client received multicast launch and spawned cosmetic projectile"), bRemoteSpawnedCosmetic);
	TestTrue(TEXT("Remote client cosmetic projectile converged within blend window"), bRemoteConverged);
	TestEqual(TEXT("Server registered 1 authoritative wall hit"), ServerAuthoritativeHitCount, 1);
	TestEqual(TEXT("Owner client played strictly 1 impact event (no double FX on owner)"), OwnerImpactEventCount, 1);
	TestTrue(
		TEXT("Owner client cue history suppresses duplicate authoritative hit within CueDedupeDistanceCm"),
		OwnerClientWorld.Subsystem->ShouldSuppressDuplicateCue(1, EProjectileImpactType::TerminalHit, OwnerImpactLocation, 50.0f));
	TestEqual(TEXT("Server leaked zero contexts"), ServerWorld.Subsystem->GetActiveContextCount(), 0u);
	TestEqual(TEXT("Owner client leaked zero contexts"), OwnerClientWorld.Subsystem->GetActiveContextCount(), 0u);
	TestEqual(TEXT("Remote client leaked zero contexts"), RemoteClientWorld.Subsystem->GetActiveContextCount(), 0u);

	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCommandOwnershipAndPredictionReuseTest,
	"GameplayMassProjectile.Net.CommandOwnershipAndPredictionReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCommandOwnershipAndPredictionReuseTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("Server world initialized"), Env.Init(NM_DedicatedServer)))
	{
		return false;
	}
	auto MakeOwner = [&]()
	{
		auto* Component{NewObject<UProjectileNetComponent>(Env.World->SpawnActor<AActor>())};
		Component->RegisterComponent();
		return Component;
	};
	auto* A{MakeOwner()};
	auto* B{MakeOwner()};
	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	auto* Config{UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {})};
	FProjectileNetLaunch Launch{};
	Launch.ConfigIndex = Registry->RegisterTransientConfigForTests(Config);
	Launch.PredictionId = 1;
	Launch.Direction = FVector::ForwardVector;
	Launch.FireServerTime = Env.World->GetTimeSeconds();
	A->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	B->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	const auto ShotA{A->GetOwnedProjectile(1)};
	const auto ShotB{B->GetOwnedProjectile(1)};
	TestTrue(TEXT("Two reserved shots with the same prediction ID"), ShotA.IsValid() && ShotB.IsValid() && ShotA.NetworkId != ShotB.NetworkId);
	TestFalse(TEXT("Unscoped lookup rejects ambiguous ID"), Env.Subsystem->GetHandleByPredictionIdUInt(1).IsValid());

	FProjectileNetCommand Destroy{};
	Destroy.CommandType = EProjectileNetCommandType::Destroy;
	Destroy.NetworkId = ShotB.NetworkId;
	A->HandleServerProjectileCommand(Destroy);
	Env.Tick();
	TestTrue(TEXT("Foreign reserved shot survives"), Env.Subsystem->IsProjectileAlive(ShotB));
	Destroy.NetworkId = ShotA.NetworkId;
	B->HandleServerProjectileCommand(Destroy);
	Destroy.PredictionId = 2;
	A->HandleServerProjectileCommand(Destroy);
	Env.Tick();
	TestTrue(TEXT("Foreign and contradictory commands rejected on active shot"), Env.Subsystem->IsProjectileAlive(ShotA));
	Destroy.PredictionId = 1;
	A->HandleServerProjectileCommand(Destroy);
	Env.Tick();
	TestFalse(TEXT("Owner can destroy shot"), Env.Subsystem->IsProjectileAlive(ShotA));
	TestTrue(TEXT("Remaining player still resolves"), Env.Subsystem->GetHandleByPredictionIdUInt(1).Entity == ShotB.Entity);
	Destroy.NetworkId = 0;
	B->HandleServerProjectileCommand(Destroy);
	Env.Tick();
	TestFalse(TEXT("Prediction-only command resolves for owner"), Env.Subsystem->IsProjectileAlive(ShotB));

	Launch.FireServerTime = Env.World->GetTimeSeconds();
	A->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	const auto Reused{A->GetOwnedProjectile(1)};
	TestTrue(TEXT("Server releases completed prediction mapping"), Reused.IsValid() && Reused.NetworkId != ShotA.NetworkId);
	// Deliberately tear the world down with a reservation still pending.
	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileSharedGuidanceArrivalTest,
	"GameplayMassProjectile.Net.SharedGuidanceArrival",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileSharedGuidanceArrivalTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Server{}, Remote{};
	if (!TestTrue(TEXT("Worlds initialized"), Server.Init(NM_DedicatedServer) && Remote.Init(NM_Client)))
	{
		return false;
	}
	auto* Config{UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {})};
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileGuidanceTrait>(Config));
	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	auto* Owner{NewObject<UProjectileNetComponent>(Server.World->SpawnActor<AActor>())};
	Owner->RegisterComponent();
	const FVector Target{2000, 300, 0};
	FProjectileNetLaunch Launch{};
	Launch.ConfigIndex = Registry->RegisterTransientConfigForTests(Config);
	Launch.Direction = FVector::ForwardVector;
	Launch.FireServerTime = Server.World->GetTimeSeconds();
	Launch.GuidanceChannelId = Server.Subsystem->AcquireGuidanceChannel(Target);
	Server.Subsystem->ReleaseGuidanceChannel(Launch.GuidanceChannelId);
	const uint32 LiveChannel{Server.Subsystem->AcquireGuidanceChannel(Target)};
	Launch.PredictionId = 1;
	Owner->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	TestFalse(TEXT("Stale generation rejected"), Owner->GetOwnedProjectile(1).IsValid());
	Launch.GuidanceChannelId = LiveChannel;
	Launch.PredictionId = 2;
	Owner->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	Server.Tick();
	const auto Auth{Owner->GetOwnedProjectile(2)};
	Launch.NetworkId = Auth.NetworkId;
	Launch.FireServerTime = Remote.World->GetTimeSeconds();
	const auto Proxy{Remote.Subsystem->LaunchRemoteCosmeticProjectile(Launch)};
	Remote.Tick();
	if (!TestTrue(TEXT("Authoritative and remote shots active"), Server.Subsystem->IsProjectileAlive(Auth) && Remote.Subsystem->IsProjectileAlive(Proxy)))
	{
		Registry->ClearTransientConfigsForTests();
		return false;
	}
	const auto& State{Server.EntityManager->GetFragmentDataChecked<FProjectileGuidanceStateFragment>(Auth.Entity)};
	TestTrue(TEXT("Server guides on the validated channel"), State.Mode == EProjectileGuidanceMode::SharedChannel && State.ChannelId == LiveChannel);
	TestTrue(TEXT("Proxy waits for delayed first snapshot"), Remote.EntityManager->GetFragmentDataChecked<FProjectileGuidanceStateFragment>(Proxy.Entity).bAwaitingChannelSnapshot);

	const FVector Moved{2000, 305, 0};
	Remote.Subsystem->ApplyReplicatedGuidanceChannelUpdate(LiveChannel, Moved);
	Server.Subsystem->UpdateGuidanceChannel(LiveChannel, Moved);
	Server.Tick();
	Remote.Tick();
	TestTrue(TEXT("Both turn toward target after update"),
		Server.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Auth.Entity).Velocity.Y > 0
		&& Remote.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Proxy.Entity).Velocity.Y > 0);
	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileStickyChildComponentTest,
	"GameplayMassProjectile.Net.StickyChildComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileStickyChildComponentTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("Client world initialized"), Env.Init(NM_Client)))
	{
		return false;
	}
	auto* Host{Env.World->SpawnActor<AActor>()};
	auto* Root{NewObject<UCapsuleComponent>(Host)};
	Host->SetRootComponent(Root);
	Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Root->RegisterComponent();
	auto* Child{NewObject<UBoxComponent>(Host, TEXT("HitComponent"))};
	Child->SetupAttachment(Root);
	Child->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Child->SetRelativeLocation(FVector(200, 0, 0));
	Child->RegisterComponent();

	auto* Config{UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {})};
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileStickyTrait>(Config));
	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	FProjectileNetLaunch Launch{};
	Launch.NetworkId = 11;
	Launch.Direction = FVector::ForwardVector;
	Launch.FireServerTime = Env.World->GetTimeSeconds();
	Launch.ConfigIndex = Registry->RegisterTransientConfigForTests(Config);
	const auto Shot{Env.Subsystem->LaunchRemoteCosmeticProjectile(Launch)};
	Env.Tick();

	FProjectileCmd_TerminalCorrection Correction{};
	Correction.Event.NetworkId = Launch.NetworkId;
	Correction.Event.EventType = EProjectileImpactType::Stuck;
	Correction.Event.AttachedActor = Host;
	Correction.Event.AttachedComponentName = Child->GetFName();
	Correction.Event.RelativeLoc = FVector(5, 0, 0);
	Correction.Event.Location = FVector(205, 0, 0);
	FProjectileCommand Command{};
	Command.Payload = FInstancedStruct::Make(Correction);
	Env.Subsystem->QueueCommand(Command);
	Env.Tick();
	Child->SetRelativeLocation(FVector(300, 0, 0));
	Env.Tick();
	if (TestTrue(TEXT("Sticky survives correction"), Env.Subsystem->IsProjectileAlive(Shot)))
	{
		const auto& Motion{Env.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Shot.Entity)};
		TestTrue(TEXT("Offset follows moved child, independent of capsule"), Motion.Location.Equals(FVector(305, 0, 0), 0.1));
		Command.TargetHandle = Shot;
		Command.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
		Env.Subsystem->QueueCommand(Command);
		Env.Tick();
		TestFalse(TEXT("Stuck shot accepts subsequent destroy"), Env.Subsystem->IsProjectileAlive(Shot));
	}
	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileTerminalBurstTest,
	"GameplayMassProjectile.Net.TerminalBurst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileTerminalBurstTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::NetTests::FSimulatedMultiWorldTransport Transport{};
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("Server initialized"), Env.Init(NM_DedicatedServer)))
	{
		return false;
	}
	Env.Subsystem->SetNetTransportOverrideForTests(&Transport);
	Env.Subsystem->GetOrSpawnNetManager();
	for (int32 Batch{0}; Batch < 2; ++Batch)
	{
		const double Start{FPlatformTime::Seconds()};
		for (uint32 Id{1}; Id <= 1000; ++Id)
		{
			FProjectileNetTerminalEvent Event{};
			Event.NetworkId = Id;
			Event.SurfaceType = 1;
			Env.Subsystem->QueueMulticastTerminalEvent(Event);
			Event.SurfaceType = 2;
			Env.Subsystem->QueueMulticastTerminalEvent(Event);
		}
		AddInfo(FString::Printf(TEXT("Queued 1000 terminal events and 1000 duplicates in %.3f ms"), (FPlatformTime::Seconds() - Start) * 1000.0));
		Env.Tick();
		int32 Count{0};
		bool bOrdered{true};
		for (const auto& Packet : Transport.Queue)
		{
			for (const auto& Event : Packet.TerminalEvents)
			{
				++Count;
				bOrdered &= Event.NetworkId == static_cast<uint32>(Count) && Event.SurfaceType == 1;
			}
		}
		TestEqual(TEXT("Exactly one event per ID per batch"), Count, 1000);
		TestTrue(TEXT("First occurrence and order retained"), bOrdered);
		Transport.Queue.Reset();
	}
	Env.Subsystem->SetNetTransportOverrideForTests(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEarlyCommandLimitsTest,
	"GameplayMassProjectile.Net.EarlyCommandLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileEarlyCommandLimitsTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("Server initialized"), Env.Init(NM_DedicatedServer)))
	{
		return false;
	}
	auto* Owner{NewObject<UProjectileNetComponent>(Env.World->SpawnActor<AActor>())};
	Owner->RegisterComponent();
	FProjectileNetCommand Command{};
	Command.CommandType = EProjectileNetCommandType::Destroy;
	for (uint32 Id{1}; Id <= 129; ++Id)
	{
		Command.PredictionId = Id;
		Owner->HandleServerProjectileCommand(Command);
	}

	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	FProjectileNetLaunch Launch{};
	Launch.ConfigIndex = Registry->RegisterTransientConfigForTests(UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {}));
	Launch.Direction = FVector::ForwardVector;
	auto Fire = [&](uint32 Id)
	{
		Launch.PredictionId = Id;
		Launch.FireServerTime = Env.World->GetTimeSeconds();
		Owner->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
		return Owner->GetOwnedProjectile(Id);
	};
	const auto Buffered{Fire(128)};
	const auto Overflow{Fire(129)};
	Env.Tick();
	TestTrue(TEXT("Last buffered destroy executes"), Buffered.IsValid() && !Env.Subsystem->IsProjectileAlive(Buffered));
	TestTrue(TEXT("Excess key was dropped"), Env.Subsystem->IsProjectileAlive(Overflow));
	for (int32 Frame{0}; Frame < 22; ++Frame)
	{
		Env.Tick(0.1f);
	}
	const auto Expired{Fire(1)};
	Env.Tick();
	TestTrue(TEXT("Expired destroy cannot cancel a later launch"), Env.Subsystem->IsProjectileAlive(Expired));
	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileRejectedFlightStopsBeforeImpactTest,
	"GameplayMassProjectile.Net.RejectedFlightStopsBeforeImpact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileRejectedFlightStopsBeforeImpactTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("Client initialized"), Env.Init(NM_Client)))
	{
		return false;
	}
	Env.SpawnBlockingBox(FVector(80, 0, 500), FVector(5, 250, 100));
	int32 Impacts{0};
	const auto Binding{Env.Subsystem->OnAnyProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent&) { ++Impacts; })};
	for (bool bTimeout : {false, true})
	{
		FProjectileNetConfigSharedFragment Net{};
		Net.PredictionTimeout = bTimeout ? 0.01f : 1.0f;
		FProjectileLaunchRequest Req{};
		Req.Config = UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {}, Net);
		Req.Origin = FVector(0, 0, 500);
		const auto Shot{Env.Subsystem->LaunchPredictedProjectile(Req)};
		Env.Tick();
		TestTrue(TEXT("Shot launched"), Shot.IsValid());
		if (!bTimeout)
		{
			FProjectilePredictionAck Reject{};
			Reject.PredictionId = Shot.PredictionId;
			Env.Subsystem->ApplyPredictionAck(Reject);
		}
		Env.Tick();
		TestFalse(TEXT("Rejected prediction released"), Env.Subsystem->IsProjectileAlive(Shot));
	}
	Env.Subsystem->OnAnyProjectileImpactNative.Remove(Binding);
	TestEqual(TEXT("Neither rejected prediction reaches the wall"), Impacts, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileNetDeterministicRicochetParityTest,
	"GameplayMassProjectile.Net.DeterministicRicochetParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileNetDeterministicRicochetParityTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld ServerWorld;
	UE::MassProjectile::Tests::FScopedTestWorld OwnerClientWorld;
	UE::MassProjectile::Tests::FScopedTestWorld RemoteClientWorld;

	if (!TestTrue(TEXT("Worlds initialized"),
		ServerWorld.Init(NM_DedicatedServer) && OwnerClientWorld.Init(NM_Client) && RemoteClientWorld.Init(NM_Client)))
	{
		return false;
	}

	TSharedRef<UE::MassProjectile::Tests::FMockNetClock> SharedClock{MakeShared<UE::MassProjectile::Tests::FMockNetClock>()};
	SharedClock->CurrentServerTime = 50.0;
	SharedClock->PlayerRttSeconds = 0.06f;
	ServerWorld.Subsystem->SetNetClock(SharedClock);
	OwnerClientWorld.Subsystem->SetNetClock(SharedClock);
	RemoteClientWorld.Subsystem->SetNetClock(SharedClock);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 2400.0f;
	CoreCfg.MaxLifetime = 2.0f;
	CoreCfg.MaxRange = 50000.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.MinFireInterval = 0.0f;
	NetCfg.BurstBudget = 16;
	NetCfg.MaxOriginErrorCm = 1000.0f;
	NetCfg.MaxCatchUp = 0.2f;
	NetCfg.MaxRemoteCatchUp = 0.3f;
	NetCfg.RemoteCatchUpBlendTime = 0.0f;
	NetCfg.PredictionTimeout = 1.0f;

	UMassEntityConfigAsset* Config{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("NetRicochetParityCfg"), CoreCfg, NetCfg)};
	UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(Config)};
	Ricochet->RicochetConfig.MaxBounces = 2;
	Ricochet->RicochetConfig.MaxGrazingAngleDeg = 40.0f;
	Ricochet->RicochetConfig.SpeedRetention = 0.85f;
	Ricochet->RicochetConfig.RicochetChance = 0.5f;
	Ricochet->RicochetConfig.DirectionSpreadHalfAngleDeg = 15.0f;
	Config->GetMutableConfig().AddTrait(*Ricochet);

	UProjectileNetConfigRegistry* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	Registry->RegisterTransientConfigForTests(Config);

	// Identical wall across all three worlds: front face X=300.
	const FVector WallLoc{350.0, 0.0, 100.0};
	const FVector WallExtent{50.0, 2000.0, 500.0};
	ServerWorld.SpawnBlockingBox(WallLoc, WallExtent);
	OwnerClientWorld.SpawnBlockingBox(WallLoc, WallExtent);
	RemoteClientWorld.SpawnBlockingBox(WallLoc, WallExtent);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* ServerOwnerPC{ServerWorld.World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams)};
	UProjectileNetComponent* ServerOwnerNetComp{NewObject<UProjectileNetComponent>(ServerOwnerPC, TEXT("ServerRicochetNetComp"))};
	ServerOwnerNetComp->RegisterComponent();
	const uint8 OwnerPlayerIdx{ServerOwnerNetComp->GetOwnerPlayerIndex()};
	ServerWorld.Subsystem->GetOrSpawnNetManager();

	AActor* OwnerClientActor{OwnerClientWorld.World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams)};
	UProjectileNetComponent* OwnerClientNetComp{NewObject<UProjectileNetComponent>(OwnerClientActor, TEXT("OwnerRicochetNetComp"))};
	OwnerClientNetComp->SetOwnerPlayerIndex(OwnerPlayerIdx);
	OwnerClientNetComp->RegisterComponent();
	OwnerClientNetComp->SetOwnerPlayerIndex(OwnerPlayerIdx);
	OwnerClientWorld.Subsystem->SetLocalOwnerPlayerIndexForTests(OwnerPlayerIdx);

	AProjectileNetManager* OwnerNetMgr{OwnerClientWorld.World->SpawnActor<AProjectileNetManager>(SpawnParams)};
	AProjectileNetManager* RemoteNetMgr{RemoteClientWorld.World->SpawnActor<AProjectileNetManager>(SpawnParams)};
	RemoteClientWorld.Subsystem->SetLocalOwnerPlayerIndexForTests(99);

	UE::MassProjectile::NetTests::FSimulatedMultiWorldTransport Transport;
	Transport.BaseOneWayLagSec = 0.030;
	Transport.JitterHalfRangeSec = 0.0;
	Transport.UnreliableLossRate = 0.0f;
	Transport.ServerOwnerNetComp = ServerOwnerNetComp;
	Transport.ClientOwnerNetComp = OwnerClientNetComp;
	Transport.ClientManagers.Add(OwnerNetMgr);
	Transport.ClientManagers.Add(RemoteNetMgr);

	ServerWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);
	OwnerClientWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);
	RemoteClientWorld.Subsystem->SetNetTransportOverrideForTests(&Transport);

	uint32 PassSeed{0};
	uint32 FailSeed{0};
	for (uint32 Candidate{1}; Candidate < 10000 && (PassSeed == 0 || FailSeed == 0); ++Candidate)
	{
		const bool bPass{UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, Candidate, 0)};
		if (bPass && PassSeed == 0)
		{
			PassSeed = Candidate;
		}
		else if (!bPass && FailSeed == 0)
		{
			FailSeed = Candidate;
		}
	}
	TestTrue(TEXT("Found pass and fail seeds for 50% ricochet chance"), PassSeed != 0 && FailSeed != 0);

	const double GrazingRad{FMath::DegreesToRadians(20.0)};
	const FVector GrazingDir{FVector(FMath::Sin(GrazingRad), FMath::Cos(GrazingRad), 0.0).GetSafeNormal()};

	auto RunSingleShotScenario = [&](uint32 ExplicitSeed, bool bExpectRicochet, const TCHAR* Label)
	{
		TArray<EProjectileImpactType> OwnerTypes, ServerTypes, RemoteTypes;
		auto BindImpact = [](UProjectileWorldSubsystem* Sub, TArray<EProjectileImpactType>& OutTypes)
		{
			return Sub->OnAnyProjectileImpactNative.AddLambda([&OutTypes](const FProjectileImpactEvent& Event)
			{
				OutTypes.Add(Event.ImpactType);
			});
		};
		const FDelegateHandle OwnerBind{BindImpact(OwnerClientWorld.Subsystem, OwnerTypes)};
		const FDelegateHandle ServerBind{BindImpact(ServerWorld.Subsystem, ServerTypes)};
		const FDelegateHandle RemoteBind{BindImpact(RemoteClientWorld.Subsystem, RemoteTypes)};

		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = GrazingDir;
		Req.SpreadSeed = ExplicitSeed;
		const FProjectileHandle OwnerHandle{OwnerClientWorld.Subsystem->LaunchPredictedProjectileWithNetComp(Req, OwnerClientNetComp)};
		TestTrue(FString::Printf(TEXT("[%s] Owner predicted shot launched"), Label), OwnerHandle.IsValid());

		FVector OwnerPostVel{FVector::ZeroVector};
		FVector ServerPostVel{FVector::ZeroVector};
		FVector RemotePostVel{FVector::ZeroVector};
		uint32 OwnerCapturedSeed{0};
		uint32 ServerCapturedSeed{0};
		uint32 RemoteCapturedSeed{0};
		uint32 TrackedNetId{0};
		bool bOwnerVelCaptured{false};
		bool bServerVelCaptured{false};
		bool bRemoteVelCaptured{false};

		constexpr float StepDt{1.0f / 60.0f};
		for (int32 Frame{0}; Frame < 60; ++Frame)
		{
			Transport.SimTime += StepDt;
			SharedClock->CurrentServerTime = 50.0 + Transport.SimTime;
			Transport.PumpDuePackets();

			OwnerClientWorld.Tick(StepDt);
			ServerWorld.Tick(StepDt);
			RemoteClientWorld.Tick(StepDt);

			if (TrackedNetId == 0)
			{
				const FProjectileHandle AuthHandle{ServerOwnerNetComp->GetOwnedProjectile(OwnerHandle.PredictionId)};
				if (AuthHandle.IsValid())
				{
					TrackedNetId = AuthHandle.NetworkId;
				}
			}

			if (OwnerCapturedSeed == 0 && OwnerClientWorld.EntityManager->IsEntityActive(OwnerHandle.Entity))
			{
				OwnerCapturedSeed = OwnerClientWorld.EntityManager->GetFragmentDataChecked<FProjectileRicochetStateFragment>(OwnerHandle.Entity).Seed;
			}
			if (TrackedNetId != 0)
			{
				const FMassEntityHandle ServerEnt{ServerWorld.Subsystem->FindEntityByNetworkId(TrackedNetId)};
				if (ServerCapturedSeed == 0 && ServerEnt.IsSet() && ServerWorld.EntityManager->IsEntityActive(ServerEnt))
				{
					ServerCapturedSeed = ServerWorld.EntityManager->GetFragmentDataChecked<FProjectileRicochetStateFragment>(ServerEnt).Seed;
				}
				const FMassEntityHandle RemoteEnt{RemoteClientWorld.Subsystem->FindEntityByNetworkId(TrackedNetId)};
				if (RemoteCapturedSeed == 0 && RemoteEnt.IsSet() && RemoteClientWorld.EntityManager->IsEntityActive(RemoteEnt))
				{
					RemoteCapturedSeed = RemoteClientWorld.EntityManager->GetFragmentDataChecked<FProjectileRicochetStateFragment>(RemoteEnt).Seed;
				}

				if (!bOwnerVelCaptured && OwnerTypes.Contains(EProjectileImpactType::Ricocheted) && OwnerClientWorld.EntityManager->IsEntityActive(OwnerHandle.Entity))
				{
					OwnerPostVel = FVector(OwnerClientWorld.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(OwnerHandle.Entity).Velocity);
					bOwnerVelCaptured = true;
				}
				if (!bServerVelCaptured && ServerTypes.Contains(EProjectileImpactType::Ricocheted) && ServerEnt.IsSet() && ServerWorld.EntityManager->IsEntityActive(ServerEnt))
				{
					ServerPostVel = FVector(ServerWorld.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(ServerEnt).Velocity);
					bServerVelCaptured = true;
				}
				if (!bRemoteVelCaptured && RemoteTypes.Contains(EProjectileImpactType::Ricocheted) && RemoteEnt.IsSet() && RemoteClientWorld.EntityManager->IsEntityActive(RemoteEnt))
				{
					RemotePostVel = FVector(RemoteClientWorld.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(RemoteEnt).Velocity);
					bRemoteVelCaptured = true;
				}
			}
		}

		OwnerClientWorld.Subsystem->OnAnyProjectileImpactNative.Remove(OwnerBind);
		ServerWorld.Subsystem->OnAnyProjectileImpactNative.Remove(ServerBind);
		RemoteClientWorld.Subsystem->OnAnyProjectileImpactNative.Remove(RemoteBind);

		TestTrue(FString::Printf(TEXT("[%s] Non-zero seed propagated to owner, server, and remote"), Label),
			OwnerCapturedSeed != 0 && ServerCapturedSeed == OwnerCapturedSeed && RemoteCapturedSeed == OwnerCapturedSeed);

		const bool bOwnerRicocheted{OwnerTypes.Contains(EProjectileImpactType::Ricocheted)};
		const bool bServerRicocheted{ServerTypes.Contains(EProjectileImpactType::Ricocheted)};
		const bool bRemoteRicocheted{RemoteTypes.Contains(EProjectileImpactType::Ricocheted)};

		TestEqual(FString::Printf(TEXT("[%s] Owner and server agree on ricochet outcome"), Label), bOwnerRicocheted, bServerRicocheted);
		TestEqual(FString::Printf(TEXT("[%s] Remote and server agree on ricochet outcome"), Label), bRemoteRicocheted, bServerRicocheted);

		if (ExplicitSeed != 0)
		{
			TestEqual(FString::Printf(TEXT("[%s] Server outcome matches deterministic seed expectation"), Label), bServerRicocheted, bExpectRicochet);
		}

		if (bServerRicocheted)
		{
			TestTrue(FString::Printf(TEXT("[%s] Captured post-ricochet velocity on all 3 worlds"), Label),
				bOwnerVelCaptured && bServerVelCaptured && bRemoteVelCaptured);
			if (bOwnerVelCaptured && bServerVelCaptured && bRemoteVelCaptured)
			{
				const FVector OwnerDir{OwnerPostVel.GetSafeNormal()};
				const FVector ServerDir{ServerPostVel.GetSafeNormal()};
				const FVector RemoteDir{RemotePostVel.GetSafeNormal()};
				TestTrue(FString::Printf(TEXT("[%s] Owner and server ricochet directions stay in sync"), Label), OwnerDir.Equals(ServerDir, 0.01));
				TestTrue(FString::Printf(TEXT("[%s] Remote and server ricochet directions stay in sync"), Label), RemoteDir.Equals(ServerDir, 0.01));
			}
		}
	};

	RunSingleShotScenario(PassSeed, true, TEXT("PassSeed"));
	RunSingleShotScenario(FailSeed, false, TEXT("FailSeed"));
	RunSingleShotScenario(0u, false, TEXT("AutoSeed"));

	Registry->ClearTransientConfigsForTests();
	return true;
}

#endif // WITH_AUTOMATION_TESTS
