#pragma once

#include "Modules/ModuleInterface.h"

/**
 * Runtime module for the GameplayMassProjectile simulation system.
 */
class FGameplayMassProjectileModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
