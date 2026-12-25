#include "GameplayModularEquipmentEditorStyle.h"

#include "Brushes/SlateImageBrush.h"
#include "Containers/UnrealString.h"
#include "GameplayModularEquipmentEditorModule.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/StructuredLog.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

TSharedPtr<FSlateStyleSet> FGameplayModularEquipmentEditorStyle::StyleInstance;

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

void FGameplayModularEquipmentEditorStyle::Initialize()
{
	if (StyleInstance.IsValid())
	{
		return;
	}

	const TSharedPtr<IPlugin> Plugin{ IPluginManager::Get().FindPlugin(TEXT("GameplayModularEquipment")) };
	if (!Plugin.IsValid())
	{
		UE_LOGFMT(LogEquipmentEditor, Warning,
			"GameplayModularEquipment plugin descriptor not found; skipping asset icon registration.");
		return;
	}

	TSharedRef<FSlateStyleSet> Style{ MakeShared<FSlateStyleSet>(GetStyleSetName()) };
	Style->SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources"));

	RegisterAssetClassIcons(*Style, TEXT("EquipmentDefinition"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentInputRoutingPolicy"));
	RegisterAssetClassIcons(*Style, TEXT("EquipmentLocalSystemPreset"));

	StyleInstance = Style;
	FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
}

void FGameplayModularEquipmentEditorStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		StyleInstance.Reset();
	}
}

FName FGameplayModularEquipmentEditorStyle::GetStyleSetName()
{
	static const FName StyleSetName{ TEXT("GameplayModularEquipmentEditorStyle") };
	return StyleSetName;
}

const ISlateStyle* FGameplayModularEquipmentEditorStyle::Get()
{
	return StyleInstance.Get();
}
