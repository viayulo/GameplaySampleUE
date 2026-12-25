#pragma once

#include "Modules/ModuleInterface.h"

/**
 * Runtime FX module (Niagara Data Channels and Instanced Static Meshes) for GameplayMassProjectile.
 */
class FGameplayMassProjectileFXModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
