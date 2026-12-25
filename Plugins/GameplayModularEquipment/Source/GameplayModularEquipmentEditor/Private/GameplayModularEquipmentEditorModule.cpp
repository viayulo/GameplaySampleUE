#include "GameplayModularEquipmentEditorModule.h"

#include "AssetToolsModule.h"
#include "Containers/UnrealString.h"
#include "EquipmentDefinition.h"
#include "EquipmentDefinitionCustomization.h"
#include "GameplayModularEquipmentEditorStyle.h"
#include "GameplayTagsManager.h"
#include "IAssetTools.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Templates/SharedPointer.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "GameplayModularEquipmentEditor"

DEFINE_LOG_CATEGORY(LogEquipmentEditor);

const FAssetCategoryPath& FGameplayModularEquipmentEditorModule::GetEquipmentAssetCategoryPath()
{
	static const FAssetCategoryPath EquipmentCategoryPath(LOCTEXT("EquipmentAssetCategory", "Equipment"));
	return EquipmentCategoryPath;
}

void FGameplayModularEquipmentEditorModule::StartupModule()
{
	FGameplayModularEquipmentEditorStyle::Initialize();

	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
	EquipmentAssetCategory = AssetTools.RegisterAdvancedAssetCategory(
		FName(TEXT("Equipment")),
		LOCTEXT("EquipmentAssetCategory", "Equipment"));

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyModule.RegisterCustomClassLayout(
		UEquipmentDefinition::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FEquipmentDefinitionCustomization::MakeInstance));

	{
		const TSharedRef<FPropertySection> ObjectEquipmentSection = PropertyModule.FindOrCreateSection(
			UObject::StaticClass()->GetFName(),
			TEXT("Equipment"),
			LOCTEXT("EquipmentDetailsSection", "Equipment"));
		ObjectEquipmentSection->AddCategory(TEXT("Equipment"));

		const TSharedRef<FPropertySection> DefEquipmentSection = PropertyModule.FindOrCreateSection(
			UEquipmentDefinition::StaticClass()->GetFName(),
			TEXT("Equipment"),
			LOCTEXT("EquipmentDetailsSection", "Equipment"));
		DefEquipmentSection->AddCategory(TEXT("Wielding"));
	}

	CategoriesMetaDelegateHandle = UGameplayTagsManager::Get().OnGetCategoriesMetaFromPropertyHandle.AddLambda(
		[](const TSharedPtr<IPropertyHandle> PropertyHandle, FString& OutCategories)
		{
			if (!OutCategories.IsEmpty() || !PropertyHandle.IsValid())
			{
				return;
			}
			const FProperty* const Property{ PropertyHandle->GetProperty() };
			const TSharedPtr<IPropertyHandle> ParentHandle{ PropertyHandle->GetParentHandle() };
			const FMapProperty* const MapProperty{
				ParentHandle.IsValid() ? CastField<FMapProperty>(ParentHandle->GetProperty()) : nullptr };
			if (!Property || !MapProperty)
			{
				return;
			}
			if (Property == MapProperty->KeyProp)
			{
				if (const FString* const KeyCategories{ MapProperty->FindMetaData(TEXT("KeyCategories")) })
				{
					OutCategories = *KeyCategories;
				}
			}
			else if (Property == MapProperty->ValueProp)
			{
				if (const FString* const ValueCategories{ MapProperty->FindMetaData(TEXT("ValueCategories")) })
				{
					OutCategories = *ValueCategories;
				}
			}
		});

	PropertyModule.NotifyCustomizationModuleChanged();
}

void FGameplayModularEquipmentEditorModule::ShutdownModule()
{
	if (CategoriesMetaDelegateHandle.IsValid())
	{
		if (UGameplayTagsManager* const TagsManager{ UGameplayTagsManager::GetIfAllocated() })
		{
			TagsManager->OnGetCategoriesMetaFromPropertyHandle.Remove(CategoriesMetaDelegateHandle);
		}
		CategoriesMetaDelegateHandle.Reset();
	}

	FGameplayModularEquipmentEditorStyle::Shutdown();

	if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyModule.RemoveSection(UEquipmentDefinition::StaticClass()->GetFName(), TEXT("Equipment"));
		PropertyModule.RemoveSection(UObject::StaticClass()->GetFName(), TEXT("Equipment"));
		PropertyModule.UnregisterCustomClassLayout(UEquipmentDefinition::StaticClass()->GetFName());
		PropertyModule.NotifyCustomizationModuleChanged();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FGameplayModularEquipmentEditorModule, GameplayModularEquipmentEditor)
