#include "EquipmentDataAssetEditor.h"

#include "Engine/DataAsset.h"
#include "GameplayModularEquipmentEditorModule.h"
#include "Misc/Char.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentDataAssetEditor)

#define LOCTEXT_NAMESPACE "EquipmentDataAssetEditor"

FEquipmentAssetSection::FEquipmentAssetSection(const FText& Label, FColor InColor)
	: Path{ FGameplayModularEquipmentEditorModule::GetEquipmentAssetCategoryPath(), Label, ECategoryMenuType::Section }
	, Color{ InColor }
{
}

FLinearColor UAssetDefinition_EquipmentDataAsset::GetAssetColor() const
{
	return GetAssetSection().Color;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_EquipmentDataAsset::GetAssetCategories() const
{
	return { &GetAssetSection().Path, 1 };
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentDataAsset::GetAssetSection() const
{
	static const FEquipmentAssetSection Core{ LOCTEXT("CoreSection", "Core"), FColor{ 210, 140, 45 } };
	return Core;
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentDataAsset::GetInputSection()
{
	static const FEquipmentAssetSection Input{ LOCTEXT("InputSection", "Input"), FColor{ 70, 174, 255 } };
	return Input;
}

UEquipmentDataAssetFactory::UEquipmentDataAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
}

FString UEquipmentDataAssetFactory::GetDefaultNewAssetName() const
{
	const UClass* const AssetClass{ GetSupportedClass() };
	if (!AssetClass)
	{
		return Super::GetDefaultNewAssetName();
	}

	FString Name{};
	for (const TCHAR Character : AssetClass->GetName())
	{
		if (FChar::IsUpper(Character))
		{
			Name.AppendChar(Character);
		}
	}
	Name += TEXT("_New");
	return Name;
}

UObject* UEquipmentDataAssetFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName,
	EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UClass* const AssetClass{ GetSupportedClass() };
	if (!AssetClass || !AssetClass->IsChildOf(UDataAsset::StaticClass()))
	{
		return nullptr;
	}

	UClass* const ClassToCreate{ InClass && InClass->IsChildOf(AssetClass) ? InClass : AssetClass };
	return NewObject<UDataAsset>(InParent, ClassToCreate, InName, Flags);
}

#undef LOCTEXT_NAMESPACE
