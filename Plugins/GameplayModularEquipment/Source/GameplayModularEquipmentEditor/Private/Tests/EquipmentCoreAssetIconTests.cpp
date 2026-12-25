#if WITH_DEV_AUTOMATION_TESTS

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "ClassIconFinder.h"
#include "Containers/UnrealString.h"
#include "EquipmentDefinition.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentLocalSystem.h"
#include "GameplayModularEquipmentEditorStyle.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateIconFinder.h"
#include "Textures/SlateIcon.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"

BEGIN_DEFINE_SPEC(FEquipmentCoreAssetIconsSpec, "Equipment.Core.Editor.AssetIcons",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentCoreAssetIconsSpec)

void FEquipmentCoreAssetIconsSpec::Define()
{
	It("registers vector class icons and thumbnails for core equipment asset definitions", [this]()
	{
		const FName ExpectedStyleSet{ FGameplayModularEquipmentEditorStyle::GetStyleSetName() };
		UClass* const AssetClasses[]
		{
			UEquipmentDefinition::StaticClass(),
			UEquipmentInputRoutingPolicy::StaticClass(),
			UEquipmentLocalSystemPreset::StaticClass()
		};

		for (UClass* const AssetClass : AssetClasses)
		{
			const FString Label{ AssetClass->GetName() };
			const UAssetDefinition* const Definition{
				UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(AssetClass) };
			TestTrue(Label + TEXT(" has its own asset definition"),
				Definition && Definition->GetAssetClass().Get() == AssetClass);

			const FSlateIcon ClassIcon{ FSlateIconFinder::FindIconForClass(AssetClass) };
			TestTrue(Label + TEXT(" resolves a class icon"), ClassIcon.IsSet());
			TestEqual(Label + TEXT(" class icon style set"), ClassIcon.GetStyleSetName(), ExpectedStyleSet);
			TestEqual(Label + TEXT(" class icon style name"), ClassIcon.GetStyleName(),
				FName{ FString::Printf(TEXT("ClassIcon.%s"), *Label) });
			const FSlateBrush* const IconBrush{ ClassIcon.GetOptionalIcon() };
			if (TestNotNull(Label + TEXT(" class icon brush"), IconBrush))
			{
				TestEqual(Label + TEXT(" class icon is SVG vector"), IconBrush->GetImageType(), ESlateBrushImageType::Vector);
				TestTrue(Label + TEXT(" class icon SVG exists on disk"),
					IFileManager::Get().FileExists(*IconBrush->GetResourceName().ToString()));
			}

			const FSlateIcon ClassThumbnail{ FSlateIconFinder::FindCustomIconForClass(AssetClass, TEXT("ClassThumbnail")) };
			TestTrue(Label + TEXT(" resolves a class thumbnail"), ClassThumbnail.IsSet());
			TestEqual(Label + TEXT(" class thumbnail style set"), ClassThumbnail.GetStyleSetName(), ExpectedStyleSet);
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
					FClassIconFinder::FindThumbnailForClass(AssetClass), ThumbnailBrush);
			}
		}
	});
}

#endif
