#include "ProjectileLog.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogMassProjectile);

DEFINE_STAT(STAT_MassProjectile_Spawn);
DEFINE_STAT(STAT_MassProjectile_Commands);
DEFINE_STAT(STAT_MassProjectile_Snapshot);
DEFINE_STAT(STAT_MassProjectile_Simulation);
DEFINE_STAT(STAT_MassProjectile_Outcome);
DEFINE_STAT(STAT_MassProjectile_Detonation);
DEFINE_STAT(STAT_MassProjectile_EventDispatch);
DEFINE_STAT(STAT_MassProjectile_NetSend);
DEFINE_STAT(STAT_MassProjectile_DestroyFunnel);
DEFINE_STAT(STAT_MassProjectile_AttachmentSync);
DEFINE_STAT(STAT_MassProjectile_NDCFlush);
DEFINE_STAT(STAT_MassProjectile_ISMSync);
DEFINE_STAT(STAT_MassProjectile_LagCompRecord);

DEFINE_STAT(STAT_MassProjectile_ActiveContexts);
DEFINE_STAT(STAT_MassProjectile_TerminalHits);
DEFINE_STAT(STAT_MassProjectile_Expiries);
DEFINE_STAT(STAT_MassProjectile_Ricochets);
DEFINE_STAT(STAT_MassProjectile_Penetrations);
DEFINE_STAT(STAT_MassProjectile_Sticks);
DEFINE_STAT(STAT_MassProjectile_Detonations);
DEFINE_STAT(STAT_MassProjectile_NDCWritten);
DEFINE_STAT(STAT_MassProjectile_NDCDropped);
DEFINE_STAT(STAT_MassProjectile_ISMInstances);
DEFINE_STAT(STAT_MassProjectile_LagCompActors);

namespace UE::MassProjectile
{
	static TAutoConsoleVariable<int32> CVarFXParallelGatherMin(
		TEXT("mp.FX.ParallelGatherMin"),
		256,
		TEXT("Minimum active projectile count required to run FX body/trail gather on parallel simulation workers instead of game-thread NDC flush."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarNetSimulatedRejectRate(
		TEXT("mp.Net.SimulatedRejectRate"),
		0.0f,
		TEXT("Simulated server launch rejection rate [0.0..1.0] for testing client prediction rollbacks."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarDebugDraw(
		TEXT("mp.Debug.Draw"),
		0,
		TEXT("Enable projectile flight debug drawing (0 = Off, 1 = Segments)."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarLagCompDraw(
		TEXT("mp.LagComp.Draw"),
		0,
		TEXT("Enable lag-compensation hitbox debug drawing (0 = Off, 1 = Current/Recorded Hitboxes)."),
		ECVF_Default);

	int32 GetFXParallelGatherMin()
	{
		return CVarFXParallelGatherMin.GetValueOnAnyThread();
	}

	float GetNetSimulatedRejectRate()
	{
		return FMath::Clamp(CVarNetSimulatedRejectRate.GetValueOnAnyThread(), 0.0f, 1.0f);
	}

	int32 GetDebugDrawMode()
	{
		return CVarDebugDraw.GetValueOnAnyThread();
	}

	int32 GetLagCompDrawMode()
	{
		return CVarLagCompDraw.GetValueOnAnyThread();
	}
}

namespace UE::MassProjectile::ProcessorGroups
{
	const FName Commands(TEXT("MassProjectile_Commands"));
	const FName Snapshot(TEXT("MassProjectile_Snapshot"));
	const FName Simulation(TEXT("MassProjectile_Simulation"));
	const FName Outcomes(TEXT("MassProjectile_Outcomes"));
	const FName Detonation(TEXT("MassProjectile_Detonation"));
	const FName EventDispatch(TEXT("MassProjectile_EventDispatch"));
	const FName NetSend(TEXT("MassProjectile_NetSend"));
	const FName DestroyFunnel(TEXT("MassProjectile_DestroyFunnel"));
	const FName NDCFlush(TEXT("MassProjectile_NDCFlush"));
	const FName AttachmentSync(TEXT("MassProjectile_AttachmentSync"));
	const FName ISMSync(TEXT("MassProjectile_ISMSync"));
	const FName LagCompRecord(TEXT("MassProjectile_LagCompRecord"));
}
