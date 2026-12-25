#pragma once

#include "IDetailCustomization.h"

class IDetailLayoutBuilder;

/** Details customization for UEquipmentDefinition showing resolved global systems and state types per component. */
class FEquipmentDefinitionCustomization : public IDetailCustomization
{
public:
	[[nodiscard]] static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;

private:
	void OnComponentsChanged();

	IDetailLayoutBuilder* CachedDetailLayout{ nullptr };
};
