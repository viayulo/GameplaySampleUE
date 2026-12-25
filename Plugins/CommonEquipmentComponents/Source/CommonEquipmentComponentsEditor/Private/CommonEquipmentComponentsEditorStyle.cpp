#include "CommonEquipmentComponentsEditorStyle.h"

#include "Brushes/SlateImageBrush.h"
#include "CommonEquipmentLog.h"
#include "Containers/UnrealString.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/StructuredLog.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

TSharedPtr<FSlateStyleSet> FCommonEquipmentComponentsEditorStyle::StyleInstance;

namespace
{
void RegisterAssetClassIcons(FSlateStyleSet& Style, const TCHAR* ClassName)
{
	const FString IconBasePath{ FString::Printf(TEXT("Icons/%s"), ClassName) };
	Style.Set(
		FName{ FString::Printf(TEXT("ClassIcon.%s"), ClassName) },
		new FSlateVectorImageBrush{ Style.RootToContentDir(IconBasePath + TEXT("_16"), TEXT(".svg")), CoreStyleConstants::Icon16x16 });
	Style.Set(
		FName{ FString::Printf(TEXT("ClassThumbnail.%s"), ClassName) },
		new FSlateVectorImageBrush{ Style.RootToContentDir(IconBasePath + TEXT("_64"), TEXT(".svg")), CoreStyleConstants::Icon64x64 });
}
}

void FCommonEquipmentComponentsEditorStyle::Initialize()
{
	if (StyleInstance.IsValid())
	{
		return;
	}

	const TSharedPtr<IPlugin> Plugin{ IPluginManager::Get().FindPlugin(TEXT("CommonEquipmentComponents")) };
	if (!Plugin.IsValid())
	{
		UE_LOGFMT(LogCommonEquipment, Warning,
			"CommonEquipmentComponents plugin descriptor not found; skipping asset icon registration.");
		return;
	}

	TSharedRef<FSlateStyleSet> Style{ MakeShared<FSlateStyleSet>(GetStyleSetName()) };
	Style->SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources"));

	RegisterAssetClassIcons(*Style, TEXT("EquipmentInputConfig"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentRecoilProfile"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentSpreadProfile"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentSkinDefinition"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentCamoDefinition"));

	StyleInstance = Style;
	FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
}

void FCommonEquipmentComponentsEditorStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		StyleInstance.Reset();
	}
}

FName FCommonEquipmentComponentsEditorStyle::GetStyleSetName()
{
	static const FName StyleSetName{ TEXT("CommonEquipmentComponentsEditorStyle") };
	return StyleSetName;
}

const ISlateStyle* FCommonEquipmentComponentsEditorStyle::Get()
{
	return StyleInstance.Get();
}
