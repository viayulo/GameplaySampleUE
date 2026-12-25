#include "AssetDefinition_EquipmentInputRoutingPolicy.h"

#include "EquipmentInputRoutingPolicy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_EquipmentInputRoutingPolicy)

#define LOCTEXT_NAMESPACE "AssetDefinition_EquipmentInputRoutingPolicy"

TSoftClassPtr<UObject> UAssetDefinition_EquipmentInputRoutingPolicy::GetAssetClass() const
{
	return UEquipmentInputRoutingPolicy::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentInputRoutingPolicy::GetAssetSection() const
{
	return GetInputSection();
}

FText UAssetDefinition_EquipmentInputRoutingPolicy::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentInputRoutingPolicy", "Equipment Input Routing Policy");
}

FText UAssetDefinition_EquipmentInputRoutingPolicy::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentInputRoutingPolicyDescription",
		"Routes input tags to equipment actions based on the occupied wielding points.");
}

UEquipmentInputRoutingPolicyFactory::UEquipmentInputRoutingPolicyFactory()
{
	SupportedClass = UEquipmentInputRoutingPolicy::StaticClass();
}

#undef LOCTEXT_NAMESPACE
