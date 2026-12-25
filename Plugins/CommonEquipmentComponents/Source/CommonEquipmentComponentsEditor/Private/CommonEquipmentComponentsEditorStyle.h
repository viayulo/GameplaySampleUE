#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FSlateStyleSet;
class ISlateStyle;

class FCommonEquipmentComponentsEditorStyle final
{
public:
	static void Initialize();
	static void Shutdown();

	[[nodiscard]] static FName GetStyleSetName();
	[[nodiscard]] static const ISlateStyle* Get();

private:
	static TSharedPtr<FSlateStyleSet> StyleInstance;
};
