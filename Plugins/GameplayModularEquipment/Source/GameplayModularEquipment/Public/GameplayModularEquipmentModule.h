#pragma once

#include "Modules/ModuleManager.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class FGameplayModularEquipmentModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

#undef UE_API
