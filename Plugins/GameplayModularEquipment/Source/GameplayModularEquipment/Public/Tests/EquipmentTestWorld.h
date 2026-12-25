#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"

namespace UE::Equipment::Tests
{
	/** Isolated game world without a game instance, game mode or engine world context. */
	struct [[nodiscard]] FScopedTestWorld
	{
		UWorld* const World{ UWorld::CreateWorld(EWorldType::Game, false) };

		FScopedTestWorld()
		{
			if (World)
			{
				World->InitializeActorsForPlay(FURL{});
				World->BeginPlay();
			}
		}

		FScopedTestWorld(const FScopedTestWorld&) = delete;
		FScopedTestWorld& operator=(const FScopedTestWorld&) = delete;

		~FScopedTestWorld()
		{
			if (World)
			{
				World->EndPlay(EEndPlayReason::Quit);
				World->DestroyWorld(false);
			}
		}
	};
}

#endif
