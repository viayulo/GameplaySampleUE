#pragma once

#include "CoreTypes.h"

class APlayerController;
class UWorld;

/**
 * Abstraction for synchronized server world time and per-player RTT measurements.
 * The default implementation delegates to AGameStateBase::GetServerWorldTimeSeconds() and PlayerController ping;
 * projects with custom clock sync (e.g. Iris/replication-graph time sync) or tests may override it per world.
 */
class GAMEPLAYMASSPROJECTILE_API IProjectileNetClock
{
public:
	virtual ~IProjectileNetClock() = default;

	/**
	 * Returns synchronized server world time in seconds.
	 * Note: The default implementation reads AGameStateBase::GetServerWorldTimeSeconds(), whose sync accuracy
	 * depends on AGameStateBase::ServerWorldTimeSecondsUpdateFrequency.
	 */
	[[nodiscard]] virtual double GetServerTimeSeconds(const UWorld* World) const = 0;

	/** Returns server-measured round-trip time (RTT) in seconds for PC's network connection. */
	[[nodiscard]] virtual float GetPlayerRttSeconds(const APlayerController* PC) const = 0;
};

/**
 * Default IProjectileNetClock backed by AGameStateBase::GetServerWorldTimeSeconds() and UNetConnection/APlayerState RTT.
 */
class GAMEPLAYMASSPROJECTILE_API FDefaultProjectileNetClock final : public IProjectileNetClock
{
public:
	[[nodiscard]] virtual double GetServerTimeSeconds(const UWorld* World) const override;
	[[nodiscard]] virtual float GetPlayerRttSeconds(const APlayerController* PC) const override;
};
