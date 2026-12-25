#include "GameplayModularEquipmentModule.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/GameplayDebuggerCategory_Equipment.h"
#include "GameplayDebugger.h"
#endif

void FGameplayModularEquipmentModule::StartupModule()
{
#if WITH_GAMEPLAY_DEBUGGER
	IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
	GameplayDebugger.RegisterCategory(
		TEXT("Equipment"),
		IGameplayDebugger::FOnGetCategory::CreateStatic(&FGameplayDebuggerCategory_Equipment::MakeInstance),
		EGameplayDebuggerCategoryState::EnabledInGameAndSimulate);
	GameplayDebugger.NotifyCategoriesChanged();
#endif
}

void FGameplayModularEquipmentModule::ShutdownModule()
{
#if WITH_GAMEPLAY_DEBUGGER
	if (IGameplayDebugger::IsAvailable())
	{
		IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
		GameplayDebugger.UnregisterCategory(TEXT("Equipment"));
		GameplayDebugger.NotifyCategoriesChanged();
	}
#endif
}

IMPLEMENT_MODULE(FGameplayModularEquipmentModule, GameplayModularEquipment)
