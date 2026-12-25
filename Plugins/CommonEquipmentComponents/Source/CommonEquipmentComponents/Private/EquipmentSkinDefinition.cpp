#include "EquipmentSkinDefinition.h"

#if WITH_EDITOR
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EquipmentDefinition.h"
#include "Engine/AssetManager.h"
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#include "Templates/Casts.h"

EDataValidationResult UEquipmentSkinDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const auto ParentResult{ Super::IsDataValid(Context) };
	bool bValid{ ParentResult != EDataValidationResult::Invalid };
	for (const auto& Part : Parts)
	{
		const auto* Static{ Part.Replacement.StaticMesh.LoadSynchronous() };
		const auto* Skeletal{ Part.Replacement.SkeletalMesh.LoadSynchronous() };
		if (!Part.PartDefinition.IsValid() || (Static != nullptr) == (Skeletal != nullptr))
		{
			Context.AddError(FText::FromString(TEXT("Choose one replacement mesh and a part definition.")));
			bValid = false;
		}
		auto Required{ Part.RequiredSockets };
		if (const auto* Assets{ UAssetManager::GetIfInitialized() })
		{
			if (const auto* Def{ Cast<UEquipmentDefinition>(Assets->GetPrimaryAssetPath(Part.PartDefinition).TryLoad()) })
			{
				for (const auto& Slot : Def->AttachmentSlots)
				{
					Required.AddUnique(Slot.ParentSocketName);
				}
			}
		}
		for (const auto Name : Required)
		{
			if (!Name.IsNone() && !(Static && Static->FindSocket(Name)) && !(Skeletal && Skeletal->FindSocket(Name)))
			{
				Context.AddError(FText::Format(NSLOCTEXT("Equipment", "MissingSkinSocket", "Missing replacement socket {0}"), FText::FromName(Name)));
				bValid = false;
			}
		}
	}
	return bValid ? EDataValidationResult::Valid : EDataValidationResult::Invalid;
}
#endif
