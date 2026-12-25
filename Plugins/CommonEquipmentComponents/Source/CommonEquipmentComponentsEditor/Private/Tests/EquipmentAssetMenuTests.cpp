#if WITH_DEV_AUTOMATION_TESTS

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetTypeCategories.h"
#include "ClassIconFinder.h"
#include "CommonEquipmentComponentsEditorStyle.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EquipmentSkinDefinition.h"
#include "EquipmentCamoDefinition.h"
#include "EquipmentDefinition.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentLocalSystem.h"
#include "Factories/Factory.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "IAssetTypeActions.h"
#include "Input/EquipmentInputConfig.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"
#include "Misc/AssetCategoryPath.h"
#include "Misc/AutomationTest.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateIconFinder.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FEquipmentAssetMenuSpec, "Equipment.Editor.AssetMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentAssetMenuSpec)

void FEquipmentAssetMenuSpec::Define()
{
	It("offers each data asset once in its Equipment section and creates the matching class", [this]()
	{
		IAssetTools& Tools{ IAssetTools::Get() };
		const FName Category{ TEXT("Equipment") };
		const EAssetTypeCategories::Type CategoryBit{ Tools.FindAdvancedAssetCategory(Category) };
		TestTrue(TEXT("Equipment is a registered category"), CategoryBit != EAssetTypeCategories::Misc);

		const TArray<UFactory*> Factories{ Tools.GetNewAssetFactories() };
		struct FMenuAsset
		{
			UClass* Class;
			const TCHAR* Section;
			FColor Color;
			const TCHAR* DefaultName;
		};
		constexpr FColor Core{ 210, 140, 45 };
		constexpr FColor Cosmetics{ 196, 135, 255 };
		constexpr FColor Input{ 70, 174, 255 };
		constexpr FColor WeaponTuning{ 80, 210, 136 };
		const FMenuAsset AssetClasses[]
		{
			{ UEquipmentDefinition::StaticClass(), TEXT("Core"), Core, TEXT("ED_New") },
			{ UEquipmentLocalSystemPreset::StaticClass(), TEXT("Core"), Core, TEXT("ELSP_New") },
			{ UEquipmentCamoDefinition::StaticClass(), TEXT("Cosmetics"), Cosmetics, TEXT("ECD_New") },
			{ UEquipmentSkinDefinition::StaticClass(), TEXT("Cosmetics"), Cosmetics, TEXT("ESD_New") },
			{ UEquipmentInputConfig::StaticClass(), TEXT("Input"), Input, TEXT("EIC_New") },
			{ UEquipmentInputRoutingPolicy::StaticClass(), TEXT("Input"), Input, TEXT("EIRP_New") },
			{ UEquipmentRecoilProfile::StaticClass(), TEXT("Weapon Tuning"), WeaponTuning, TEXT("ERP_New") },
			{ UEquipmentSpreadProfile::StaticClass(), TEXT("Weapon Tuning"), WeaponTuning, TEXT("ESP_New") }
		};

		for (const FMenuAsset& Asset : AssetClasses)
		{
			UClass* const AssetClass{ Asset.Class };
			const FString Label{ AssetClass->GetName() };
			const UAssetDefinition* const Definition{
				UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(AssetClass) };
			if (!TestTrue(Label + TEXT(" has its own definition"),
				Definition && Definition->GetAssetClass().Get() == AssetClass))
			{
				continue;
			}

			TestEqual(Label + TEXT(" uses its section color"), Definition->GetAssetColor().ToFColorSRGB(), Asset.Color);
			const TSharedPtr<IAssetTypeActions> Actions{ Tools.GetAssetTypeActionsForClass(AssetClass).Pin() };
			if (TestTrue(Label + TEXT(" has asset type actions"), Actions.IsValid()))
			{
				TestEqual(Label + TEXT(" menu stripe matches its section"), Actions->GetTypeColor(), Asset.Color);
			}

			const TArray<UFactory*> Matches{ Factories.FilterByPredicate([AssetClass](const UFactory* Factory)
			{
				return Factory->GetSupportedClass() == AssetClass;
			}) };
			if (!TestEqual(Label + TEXT(" has one menu entry"), Matches.Num(), 1))
			{
				continue;
			}

			UFactory* const Factory{ NewObject<UFactory>(GetTransientPackage(), Matches[0]->GetClass()) };
			TestEqual(Label + TEXT(" suggests the equipment asset name"), Factory->GetDefaultNewAssetName(),
				FString{ Asset.DefaultName });
			TestTrue(Label + TEXT(" uses the definition's display name"),
				Factory->GetDisplayName().EqualTo(Definition->GetAssetDisplayName()));
			TestEqual(Label + TEXT(" appears only in Equipment"), Factory->GetMenuCategories(),
				static_cast<uint32>(CategoryBit));
			const TArray<FAssetCategoryPath> Paths{ Factory->GetAssetMenuPathsForCategory(Category) };
			if (TestEqual(Label + TEXT(" has one Equipment menu path"), Paths.Num(), 1))
			{
				TestEqual(Label + TEXT(" uses its section"), Paths[0].GetSubCategory(), FName{ Asset.Section });
				TArray<FCategoryPath> SubCategories;
				Paths[0].GetSubCategoriesInfo(SubCategories);
				TestTrue(Label + TEXT(" appears in a section directly under Equipment"),
					SubCategories.Num() == 1 && SubCategories[0].GetCategoryMenuType() == ECategoryMenuType::Section);
			}

			const UObject* const Created{ Factory->FactoryCreateNew(AssetClass, GetTransientPackage(), NAME_None,
				RF_Transient, nullptr, nullptr) };
			TestTrue(Label + TEXT(" creates the requested type"), Created && Created->GetClass() == AssetClass);
		}
	});

	It("registers vector class icons and thumbnails for all equipment asset definitions", [this]()
	{
		struct FExpectedAssetIcon
		{
			UClass* AssetClass;
			FName StyleSetName;
		};

		const FName CoreStyle{ TEXT("GameplayModularEquipmentEditorStyle") };
		const FName CommonStyle{ FCommonEquipmentComponentsEditorStyle::GetStyleSetName() };
		const FExpectedAssetIcon Entries[]
		{
			{ UEquipmentDefinition::StaticClass(), CoreStyle },
			{ UEquipmentInputRoutingPolicy::StaticClass(), CoreStyle },
			{ UEquipmentLocalSystemPreset::StaticClass(), CoreStyle },
			{ UEquipmentInputConfig::StaticClass(), CommonStyle },
			{ UEquipmentRecoilProfile::StaticClass(), CommonStyle },
			{ UEquipmentSpreadProfile::StaticClass(), CommonStyle },
			{ UEquipmentSkinDefinition::StaticClass(), CommonStyle },
			{ UEquipmentCamoDefinition::StaticClass(), CommonStyle }
		};

		for (const FExpectedAssetIcon& Entry : Entries)
		{
			const FString Label{ Entry.AssetClass->GetName() };
			const FSlateIcon ClassIcon{ FSlateIconFinder::FindIconForClass(Entry.AssetClass) };
			TestTrue(Label + TEXT(" resolves a class icon"), ClassIcon.IsSet());
			TestEqual(Label + TEXT(" class icon style set"), ClassIcon.GetStyleSetName(), Entry.StyleSetName);
			TestEqual(Label + TEXT(" class icon style name"), ClassIcon.GetStyleName(),
				FName{ FString::Printf(TEXT("ClassIcon.%s"), *Label) });
			const FSlateBrush* const IconBrush{ ClassIcon.GetOptionalIcon() };
			if (TestNotNull(Label + TEXT(" class icon brush"), IconBrush))
			{
				TestEqual(Label + TEXT(" class icon is SVG vector"), IconBrush->GetImageType(),
					ESlateBrushImageType::Vector);
				TestTrue(Label + TEXT(" class icon SVG exists on disk"),
					IFileManager::Get().FileExists(*IconBrush->GetResourceName().ToString()));
			}

			const FSlateIcon ClassThumbnail{
				FSlateIconFinder::FindCustomIconForClass(Entry.AssetClass, TEXT("ClassThumbnail")) };
			TestTrue(Label + TEXT(" resolves a class thumbnail"), ClassThumbnail.IsSet());
			TestEqual(Label + TEXT(" class thumbnail style set"), ClassThumbnail.GetStyleSetName(), Entry.StyleSetName);
			TestEqual(Label + TEXT(" class thumbnail style name"), ClassThumbnail.GetStyleName(),
				FName{ FString::Printf(TEXT("ClassThumbnail.%s"), *Label) });
			const FSlateBrush* const ThumbnailBrush{ ClassThumbnail.GetOptionalIcon() };
			if (TestNotNull(Label + TEXT(" class thumbnail brush"), ThumbnailBrush))
			{
				TestEqual(Label + TEXT(" class thumbnail is SVG vector"), ThumbnailBrush->GetImageType(),
					ESlateBrushImageType::Vector);
				TestTrue(Label + TEXT(" class thumbnail SVG exists on disk"),
					IFileManager::Get().FileExists(*ThumbnailBrush->GetResourceName().ToString()));
				TestEqual(Label + TEXT(" FClassIconFinder resolves matching thumbnail"),
					FClassIconFinder::FindThumbnailForClass(Entry.AssetClass), ThumbnailBrush);
			}
		}
	});
}

#endif
