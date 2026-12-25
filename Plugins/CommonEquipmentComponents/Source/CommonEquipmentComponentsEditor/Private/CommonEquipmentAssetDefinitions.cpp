#include "CommonEquipmentAssetDefinitions.h"

#include "AssetDefinition.h"
#include "Containers/Array.h"
#include "EquipmentSkinDefinition.h"
#include "EquipmentCamoDefinition.h"
#include "Input/EquipmentInputConfig.h"
#include "Math/Color.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Recoil/EquipmentRecoilProfileEditorToolkit.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "Spread/EquipmentSpreadProfileEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonEquipmentAssetDefinitions)

#define LOCTEXT_NAMESPACE "CommonEquipmentAssetDefinitions"

namespace
{
	[[nodiscard]] const FEquipmentAssetSection& GetWeaponTuningSection()
	{
		static const FEquipmentAssetSection WeaponTuning{
			LOCTEXT("WeaponTuningSection", "Weapon Tuning"), FColor{ 80, 210, 136 } };
		return WeaponTuning;
	}

	[[nodiscard]] const FEquipmentAssetSection& GetCosmeticsSection()
	{
		static const FEquipmentAssetSection Cosmetics{
			LOCTEXT("CosmeticsSection", "Cosmetics"), FColor{ 196, 135, 255 } };
		return Cosmetics;
	}
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentInputConfig::GetAssetClass() const
{
	return UEquipmentInputConfig::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentInputConfig::GetAssetSection() const
{
	return GetInputSection();
}

FText UAssetDefinition_EquipmentInputConfig::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentInputConfig", "Equipment Input Config");
}

FText UAssetDefinition_EquipmentInputConfig::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentInputConfigDescription",
		"Maps Enhanced Input actions to equipment input tags and sets the mapping context and priority.");
}

UEquipmentInputConfigFactory::UEquipmentInputConfigFactory()
{
	SupportedClass = UEquipmentInputConfig::StaticClass();
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentRecoilProfile::GetAssetClass() const
{
	return UEquipmentRecoilProfile::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentRecoilProfile::GetAssetSection() const
{
	return GetWeaponTuningSection();
}

FText UAssetDefinition_EquipmentRecoilProfile::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentRecoilProfile", "Equipment Recoil Profile");
}

FText UAssetDefinition_EquipmentRecoilProfile::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentRecoilProfileDescription",
		"Tunes camera kick, shot patterns, recovery and horizontal counter-input.");
}

EAssetCommandResult UAssetDefinition_EquipmentRecoilProfile::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	const TArray<UEquipmentRecoilProfile*> Profiles{ OpenArgs.LoadObjects<UEquipmentRecoilProfile>() };
	if (Profiles.IsEmpty())
	{
		return EAssetCommandResult::Unhandled;
	}

	for (UEquipmentRecoilProfile* const Profile : Profiles)
	{
		if (Profile)
		{
			(void)FEquipmentRecoilProfileEditorToolkit::OpenEditor(
				OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Profile, OpenArgs.OpenMethod);
		}
	}
	return EAssetCommandResult::Handled;
}

UEquipmentRecoilProfileFactory::UEquipmentRecoilProfileFactory()
{
	SupportedClass = UEquipmentRecoilProfile::StaticClass();
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentSpreadProfile::GetAssetClass() const
{
	return UEquipmentSpreadProfile::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentSpreadProfile::GetAssetSection() const
{
	return GetWeaponTuningSection();
}

FText UAssetDefinition_EquipmentSpreadProfile::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentSpreadProfile", "Equipment Spread Profile");
}

FText UAssetDefinition_EquipmentSpreadProfile::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentSpreadProfileDescription",
		"Controls shot spread and recovery, including how movement and aiming affect accuracy.");
}

EAssetCommandResult UAssetDefinition_EquipmentSpreadProfile::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	const TArray<UEquipmentSpreadProfile*> Profiles{ OpenArgs.LoadObjects<UEquipmentSpreadProfile>() };
	if (Profiles.IsEmpty())
	{
		return EAssetCommandResult::Unhandled;
	}

	for (UEquipmentSpreadProfile* const Profile : Profiles)
	{
		if (Profile)
		{
			(void)FEquipmentSpreadProfileEditorToolkit::OpenEditor(
				OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Profile, OpenArgs.OpenMethod);
		}
	}
	return EAssetCommandResult::Handled;
}

UEquipmentSpreadProfileFactory::UEquipmentSpreadProfileFactory()
{
	SupportedClass = UEquipmentSpreadProfile::StaticClass();
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentSkinDefinition::GetAssetClass() const
{
	return UEquipmentSkinDefinition::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentSkinDefinition::GetAssetSection() const
{
	return GetCosmeticsSection();
}

FText UAssetDefinition_EquipmentSkinDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentSkinDefinition", "Equipment Skin");
}

FText UAssetDefinition_EquipmentSkinDefinition::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentSkinDefinitionDescription",
		"Overrides part meshes by equipment definition.");
}

UEquipmentSkinDefinitionFactory::UEquipmentSkinDefinitionFactory()
{
	SupportedClass = UEquipmentSkinDefinition::StaticClass();
}

TSoftClassPtr<UObject> UAssetDefinition_EquipmentCamoDefinition::GetAssetClass() const
{
	return UEquipmentCamoDefinition::StaticClass();
}

const FEquipmentAssetSection& UAssetDefinition_EquipmentCamoDefinition::GetAssetSection() const
{
	return GetCosmeticsSection();
}

FText UAssetDefinition_EquipmentCamoDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("EquipmentCamoDefinition", "Equipment Camo");
}

FText UAssetDefinition_EquipmentCamoDefinition::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("EquipmentCamoDefinitionDescription",
		"Sets the weapon paint tint and material parameters.");
}

UEquipmentCamoDefinitionFactory::UEquipmentCamoDefinitionFactory()
{
	SupportedClass = UEquipmentCamoDefinition::StaticClass();
}

#undef LOCTEXT_NAMESPACE
