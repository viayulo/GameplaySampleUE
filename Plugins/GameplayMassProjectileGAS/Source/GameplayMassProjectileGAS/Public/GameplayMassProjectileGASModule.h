#pragma once

#include "Modules/ModuleInterface.h"

/**
 * Runtime module integrating GameplayMassProjectile with Unreal's Gameplay Ability System (GAS).
 */
class FGameplayMassProjectileGASModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
