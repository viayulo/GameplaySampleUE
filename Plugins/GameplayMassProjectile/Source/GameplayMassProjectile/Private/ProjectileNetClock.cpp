#include "ProjectileNetClock.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

double FDefaultProjectileNetClock::GetServerTimeSeconds(const UWorld* World) const
{
	if (!World)
	{
		return 0.0;
	}

	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->GetServerWorldTimeSeconds();
	}

	return World->GetTimeSeconds();
}

float FDefaultProjectileNetClock::GetPlayerRttSeconds(const APlayerController* PC) const
{
	if (!PC)
	{
		return 0.0f;
	}

	if (const UNetConnection* Conn = PC->GetNetConnection())
	{
		if (Conn->AvgLag > 0.0f)
		{
			return Conn->AvgLag;
		}
	}

	if (const APlayerState* PS = PC->PlayerState)
	{
		const float PingMs = PS->GetPingInMilliseconds();
		if (PingMs > 0.0f)
		{
			return PingMs * 0.001f;
		}
	}

	return 0.0f;
}
