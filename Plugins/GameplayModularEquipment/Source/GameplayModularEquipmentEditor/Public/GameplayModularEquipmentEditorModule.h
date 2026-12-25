#pragma once

#include "AssetTypeCategories.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/AssetCategoryPath.h"
#include "Modules/ModuleManager.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTEDITOR_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogEquipmentEditor, Log, All);

class FGameplayModularEquipmentEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Returns the shared "Equipment" asset category path for Content Browser Add menus. */
	[[nodiscard]] static UE_API const FAssetCategoryPath& GetEquipmentAssetCategoryPath();

	/** Returns the registered advanced asset category bit for Equipment assets. */
	[[nodiscard]] EAssetTypeCategories::Type GetEquipmentAssetCategory() const
	{
		return EquipmentAssetCategory;
	}

private:
	EAssetTypeCategories::Type EquipmentAssetCategory{ EAssetTypeCategories::Misc };
	FDelegateHandle CategoriesMetaDelegateHandle;
};

#undef UE_API
