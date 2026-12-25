#include "CommonEquipmentUIModule.h"

#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "Components/EquipmentComponent_HUD.h"
#include "EquipmentDefinition.h"
#include "Misc/DataValidation.h"
#endif

IMPLEMENT_MODULE(FCommonEquipmentUIModule, CommonEquipmentUI)

void FCommonEquipmentUIModule::StartupModule()
{
#if WITH_EDITOR
	ValidateHUDHandle = UEquipmentDefinition::OnValidateDefinition().AddLambda(
		[](const UEquipmentDefinition& Definition, FDataValidationContext& Context)
		{
			for (int32 Index{}; Index < Definition.GetNumComponents(); ++Index)
			{
				if (const auto* HUD{ Definition.GetComponentAt(Index).GetPtr<FEquipmentComponent_HUD>() })
				{
					FDataValidationContext Binding;
					Definition.ValidateResourceBinding(Binding, TEXT("HUD"), HUD->ResourceIdTag);
					if (Binding.GetNumErrors() > 0)
					{
						Context.AddWarning(FText::FromString(FString::Printf(
							TEXT("Components[%d] (EquipmentHUD) cannot resolve resource '%s'. Only the resource display will be unavailable."),
							Index, *HUD->ResourceIdTag.ToString())));
					}
				}
			}
		});
#endif
}

void FCommonEquipmentUIModule::ShutdownModule()
{
#if WITH_EDITOR
	UEquipmentDefinition::OnValidateDefinition().Remove(ValidateHUDHandle);
#endif
}
