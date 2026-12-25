#include "Modules/ModuleManager.h"

#include "CommonEquipmentComponentsEditorStyle.h"
#include "Delegates/IDelegateInstance.h"
#include "EquipmentDefinition.h"
#include "EquipmentMuzzleEditorLibrary.h"

class FCommonEquipmentComponentsEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FCommonEquipmentComponentsEditorStyle::Initialize();
		Validation = UEquipmentDefinition::OnValidateDefinition().AddStatic(&UEquipmentMuzzleEditorLibrary::ValidateMuzzles);
	}

	virtual void ShutdownModule() override
	{
		UEquipmentDefinition::OnValidateDefinition().Remove(Validation);
		FCommonEquipmentComponentsEditorStyle::Shutdown();
	}

private:
	FDelegateHandle Validation;
};

IMPLEMENT_MODULE(FCommonEquipmentComponentsEditorModule, CommonEquipmentComponentsEditor)
