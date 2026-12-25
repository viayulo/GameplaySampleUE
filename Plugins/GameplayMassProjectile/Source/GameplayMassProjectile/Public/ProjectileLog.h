#pragma once

#include "Logging/LogMacros.h"
#include "Stats/Stats.h"
#include "UObject/NameTypes.h"

GAMEPLAYMASSPROJECTILE_API DECLARE_LOG_CATEGORY_EXTERN(LogMassProjectile, Log, All);

DECLARE_STATS_GROUP(TEXT("MassProjectile"), STATGROUP_MassProjectile, STATCAT_Advanced);

DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Spawn"), STAT_MassProjectile_Spawn, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Commands"), STAT_MassProjectile_Commands, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Snapshot"), STAT_MassProjectile_Snapshot, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Simulation"), STAT_MassProjectile_Simulation, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Outcome"), STAT_MassProjectile_Outcome, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Detonation"), STAT_MassProjectile_Detonation, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Event Dispatch"), STAT_MassProjectile_EventDispatch, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Net Send"), STAT_MassProjectile_NetSend, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Destroy Funnel"), STAT_MassProjectile_DestroyFunnel, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile Attachment Sync"), STAT_MassProjectile_AttachmentSync, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile NDC Flush"), STAT_MassProjectile_NDCFlush, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile ISM Sync"), STAT_MassProjectile_ISMSync, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Projectile LagComp Record"), STAT_MassProjectile_LagCompRecord, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);

DECLARE_DWORD_ACCUMULATOR_STAT_EXTERN(TEXT("Active Contexts"), STAT_MassProjectile_ActiveContexts, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Terminal Hits"), STAT_MassProjectile_TerminalHits, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Expiries"), STAT_MassProjectile_Expiries, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Ricochets"), STAT_MassProjectile_Ricochets, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Penetrations"), STAT_MassProjectile_Penetrations, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Sticks"), STAT_MassProjectile_Sticks, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Detonations"), STAT_MassProjectile_Detonations, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("NDC Entries Written"), STAT_MassProjectile_NDCWritten, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("NDC Entries Dropped"), STAT_MassProjectile_NDCDropped, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_ACCUMULATOR_STAT_EXTERN(TEXT("Active ISM Instances"), STAT_MassProjectile_ISMInstances, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);
DECLARE_DWORD_ACCUMULATOR_STAT_EXTERN(TEXT("LagComp Tracked Actors"), STAT_MassProjectile_LagCompActors, STATGROUP_MassProjectile, GAMEPLAYMASSPROJECTILE_API);

namespace UE::MassProjectile
{
	/** Returns the entity threshold (mp.FX.ParallelGatherMin) above which FX body/trail gather runs in parallel simulation. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API int32 GetFXParallelGatherMin();

	/** Returns the clamped [0, 1] simulated prediction reject rate (mp.Net.SimulatedRejectRate) for net testing. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API float GetNetSimulatedRejectRate();

	/** Returns mp.Debug.Draw mode (0 = off, >0 = draw active projectile flight segments). */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API int32 GetDebugDrawMode();

	/** Returns mp.LagComp.Draw mode (0 = off, >0 = draw recorded lag-compensation hitboxes). */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API int32 GetLagCompDrawMode();
}

namespace UE::MassProjectile::ProcessorGroups
{
	extern GAMEPLAYMASSPROJECTILE_API const FName Commands;
	extern GAMEPLAYMASSPROJECTILE_API const FName Snapshot;
	extern GAMEPLAYMASSPROJECTILE_API const FName Simulation;
	extern GAMEPLAYMASSPROJECTILE_API const FName Outcomes;
	extern GAMEPLAYMASSPROJECTILE_API const FName Detonation;
	extern GAMEPLAYMASSPROJECTILE_API const FName EventDispatch;
	extern GAMEPLAYMASSPROJECTILE_API const FName NetSend;
	extern GAMEPLAYMASSPROJECTILE_API const FName DestroyFunnel;
	extern GAMEPLAYMASSPROJECTILE_API const FName NDCFlush;
	extern GAMEPLAYMASSPROJECTILE_API const FName AttachmentSync;
	extern GAMEPLAYMASSPROJECTILE_API const FName ISMSync;
	extern GAMEPLAYMASSPROJECTILE_API const FName LagCompRecord;
}
