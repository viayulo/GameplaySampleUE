#pragma once

#include "Containers/Array.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class FSlateStyleSet;
class IConsoleObject;

/**
 * Editor validation and tooling module for GameplayMassProjectile.
 */
class FGameplayMassProjectileEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedPtr<FSlateStyleSet> AssetStyle;
	TArray<IConsoleObject*> RegisteredCommands;
};
