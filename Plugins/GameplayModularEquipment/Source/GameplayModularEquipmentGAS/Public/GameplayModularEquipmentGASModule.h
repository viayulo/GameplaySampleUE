#pragma once

#include "Modules/ModuleManager.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogEquipmentGAS, Log, All);

class FGameplayModularEquipmentGASModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

#undef UE_API
