#include "ProjectileNetManager.h"
#include "Engine/World.h"
#include "ProjectileCommands.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"

AProjectileNetManager::AProjectileNetManager()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	NetDormancy = DORM_Never;
	PrimaryActorTick.bCanEverTick = false;
}

void AProjectileNetManager::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->RegisterNetManager(this);
		}
	}
}

void AProjectileNetManager::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->RegisterNetManager(this);
		}
	}
}

void AProjectileNetManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			Subsystem->UnregisterNetManager(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AProjectileNetManager::SendMulticastLaunches(TConstArrayView<FProjectileNetLaunch> Launches)
{
	if (Launches.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendMulticastLaunches(this, Launches);
	}
	else
	{
		TArray<FProjectileNetLaunch> Copy;
		Copy.Append(Launches.GetData(), Launches.Num());
		Multicast_Launches(Copy);
	}
}

void AProjectileNetManager::SendMulticastTerminalEvents(TConstArrayView<FProjectileNetTerminalEvent> Events)
{
	if (Events.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendMulticastTerminalEvents(this, Events);
	}
	else
	{
		TArray<FProjectileNetTerminalEvent> Copy;
		Copy.Append(Events.GetData(), Events.Num());
		Multicast_TerminalEvents(Copy);
	}
}

void AProjectileNetManager::SendMulticastGuidanceChannels(TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates)
{
	if (Updates.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	if (IProjectileNetTransport* Transport = Subsystem->GetNetTransportOverride())
	{
		Transport->SendMulticastGuidanceChannels(this, Updates);
	}
	else
	{
		TArray<FProjectileNetGuidanceChannelUpdate> Copy;
		Copy.Append(Updates.GetData(), Updates.Num());
		Multicast_GuidanceChannels(Copy);
	}
}

void AProjectileNetManager::Multicast_Launches_Implementation(const TArray<FProjectileNetLaunch>& Launches)
{
	HandleMulticastLaunches(Launches);
}

void AProjectileNetManager::Multicast_TerminalEvents_Implementation(const TArray<FProjectileNetTerminalEvent>& Events)
{
	HandleMulticastTerminalEvents(Events);
}

void AProjectileNetManager::Multicast_GuidanceChannels_Implementation(const TArray<FProjectileNetGuidanceChannelUpdate>& Updates)
{
	HandleMulticastGuidanceChannels(Updates);
}

void AProjectileNetManager::HandleMulticastLaunches(TConstArrayView<FProjectileNetLaunch> Launches)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	// Listen-server zero-duplication guard (§7.7): authoritative worlds already spawned this entity locally.
	if (Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	const uint8 LocalOwnerIndex = Subsystem->GetLocalOwnerPlayerIndex();
	for (const FProjectileNetLaunch& Launch : Launches)
	{
		if (Launch.NetworkId == 0)
		{
			continue;
		}
		if (LocalOwnerIndex != 0 && Launch.OwnerPlayerIndex == LocalOwnerIndex)
		{
			continue;
		}
		if (Subsystem->FindEntityByNetworkId(Launch.NetworkId).IsSet())
		{
			continue;
		}

		(void)Subsystem->LaunchRemoteCosmeticProjectile(Launch);
	}
}

void AProjectileNetManager::HandleMulticastTerminalEvents(TConstArrayView<FProjectileNetTerminalEvent> Events)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	// Listen-server zero-duplication guard (§7.7): authoritative world handles impacts natively.
	if (Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	for (const FProjectileNetTerminalEvent& Event : Events)
	{
		if (Event.NetworkId == 0)
		{
			continue;
		}

		FProjectileCmd_TerminalCorrection TermCmd;
		TermCmd.Event = Event;

		FProjectileCommand Cmd;
		Cmd.TargetHandle.NetworkId = Event.NetworkId;
		Cmd.Payload = FInstancedStruct::Make(TermCmd);
		Subsystem->QueueCommand(Cmd);
	}
}

void AProjectileNetManager::HandleMulticastGuidanceChannels(TConstArrayView<FProjectileNetGuidanceChannelUpdate> Updates)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem || Subsystem->IsAuthoritativeWorld())
	{
		return;
	}

	for (const FProjectileNetGuidanceChannelUpdate& Update : Updates)
	{
		Subsystem->ApplyReplicatedGuidanceChannelUpdate(Update.ChannelId, FVector(Update.Location));
	}
}
