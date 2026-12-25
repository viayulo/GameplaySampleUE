#include "ProjectileGameplayDebuggerCategory.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameplayDebuggerTypes.h"
#include "Math/Color.h"
#include "ProjectileLagCompensatedComponent.h"
#include "ProjectileWorldSubsystem.h"
#include "Serialization/Archive.h"
#include "Templates/Casts.h"

namespace UE::MassProjectile::Private
{
	[[nodiscard]] static const TCHAR* NetModeToDebugString(ENetMode NetMode)
	{
		switch (NetMode)
		{
		case NM_Standalone:
			return TEXT("Standalone");
		case NM_DedicatedServer:
			return TEXT("DedicatedServer");
		case NM_ListenServer:
			return TEXT("ListenServer");
		case NM_Client:
			return TEXT("Client");
		default:
			return TEXT("Unknown");
		}
	}
}

FGameplayDebuggerCategory_MassProjectile::FGameplayDebuggerCategory_MassProjectile()
{
	bShowOnlyWithDebugActor = false;
	CollectDataInterval = 0.0f;
	SetDataPackReplication(&DataPack);
}

TSharedRef<FGameplayDebuggerCategory> FGameplayDebuggerCategory_MassProjectile::MakeInstance()
{
	return MakeShareable(new FGameplayDebuggerCategory_MassProjectile());
}

void FGameplayDebuggerCategory_MassProjectile::FRepData::Serialize(FArchive& Ar)
{
	Ar << ActiveContexts;
	Ar << LagCompActors;
	Ar << SimTimeMs;
	Ar << GtTimeMs;
	Ar << NetModeName;
	Ar << DebugActorHitboxInfo;
}

void FGameplayDebuggerCategory_MassProjectile::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	UWorld* World = GetDataWorld(OwnerPC, DebugActor);
	const UProjectileWorldSubsystem* Subsystem = World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		DataPack.ActiveContexts = 0;
		DataPack.LagCompActors = 0;
		DataPack.SimTimeMs = 0.0;
		DataPack.GtTimeMs = 0.0;
		DataPack.NetModeName = TEXT("Unavailable");
		DataPack.DebugActorHitboxInfo.Reset();
		return;
	}

	DataPack.ActiveContexts = static_cast<int32>(Subsystem->GetActiveContextCount());
	DataPack.LagCompActors = Subsystem->GetRegisteredLagCompComponentCount();
	DataPack.SimTimeMs = Subsystem->GetLastSimulationExecuteMs();
	DataPack.GtTimeMs = Subsystem->GetLastGameThreadProcessorsMs();
	DataPack.NetModeName = UE::MassProjectile::Private::NetModeToDebugString(Subsystem->GetEffectiveNetMode());

	if (DebugActor)
	{
		if (const UProjectileLagCompensatedComponent* LagComp = DebugActor->FindComponentByClass<UProjectileLagCompensatedComponent>())
		{
			DataPack.DebugActorHitboxInfo = FString::Printf(
				TEXT("%s: %d hitboxes (History=%.2fs)"),
				*GetNameSafe(DebugActor),
				LagComp->Hitboxes.Num(),
				LagComp->HistorySeconds);
		}
		else
		{
			DataPack.DebugActorHitboxInfo = FString::Printf(TEXT("%s: no LagComp component"), *GetNameSafe(DebugActor));
		}
	}
	else
	{
		DataPack.DebugActorHitboxInfo.Reset();
	}
}

void FGameplayDebuggerCategory_MassProjectile::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	CanvasContext.Printf(
		TEXT("{yellow}NetMode:{white} %s  {yellow}ActiveProjectiles:{white} %d  {yellow}LagCompActors:{white} %d"),
		*DataPack.NetModeName,
		DataPack.ActiveContexts,
		DataPack.LagCompActors);

	CanvasContext.Printf(
		TEXT("{yellow}SimTime:{white} %.3f ms  {yellow}GTTime:{white} %.3f ms"),
		DataPack.SimTimeMs,
		DataPack.GtTimeMs);

	if (!DataPack.DebugActorHitboxInfo.IsEmpty())
	{
		CanvasContext.Printf(TEXT("{cyan}DebugActor:{white} %s"), *DataPack.DebugActorHitboxInfo);
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER
