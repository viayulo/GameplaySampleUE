#pragma once

#include "EquipmentInstance.h"

namespace UE::Equipment
{
	/** Singleton shot features use effective tuning but retain the host's state across tuning swaps. */
	template <typename T>
	struct [[nodiscard]] TShotComponentBinding
	{
		explicit TShotComponentBinding(const UEquipmentInstance& Instance)
		{
			auto* Host{ Instance.GetExecutionHostInstance() };
			const auto* Type{ T::StaticStruct() };
			Tuning = static_cast<const T*>(Host->FindEffectiveComponent(Type, StateOwner, StateIndex));
			TuningSource = StateOwner;
			if (Tuning)
			{
				if (const int32 HostIndex{ Host->FindComponentIndexByType(Type) }; HostIndex != INDEX_NONE)
				{
					StateOwner = Host;
					StateIndex = HostIndex;
				}
			}
		}

		const T* Tuning{};
		UEquipmentInstance* TuningSource{};
		UEquipmentInstance* StateOwner{};
		int32 StateIndex{ INDEX_NONE };
	};
}
