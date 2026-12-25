#pragma once

#include "Components/EquipmentComponent_Resource.h"
#include "GameplayTagContainer.h"

namespace UE::CommonEquipment::Reload
{
	struct FReloadPath
	{
		bool bStartedEmpty;
		bool bChamberEmpty;
	};

	[[nodiscard]] bool Applies(const FEquipmentReloadStageDefinition& Stage, FReloadPath Path);
	[[nodiscard]] int32 IndexOf(const FEquipmentComponent_Resource& Comp, FGameplayTag Tag);
	[[nodiscard]] int32 Next(const FEquipmentComponent_Resource& Comp, int32 From, FReloadPath Path, bool bSkipInserts = false);
	[[nodiscard]] const TCHAR* Validate(const FEquipmentComponent_Resource& Comp, bool bAuthoring = true);
}
