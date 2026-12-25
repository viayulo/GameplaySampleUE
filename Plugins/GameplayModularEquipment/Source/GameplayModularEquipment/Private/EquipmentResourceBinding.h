#pragma once

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"

namespace UE::Equipment::Private
{
	/** Use the same matching rules with the editor registry and the item's pinned global systems. */
	struct [[nodiscard]] FResourceBinding
	{
		const UEquipmentGlobalSystem* GlobalSystem{};
		int32 Index{ INDEX_NONE };
		int32 DuplicateIndex{ INDEX_NONE };

		template <typename TResolveGlobalSystem>
		static FResourceBinding Find(const UEquipmentDefinition& Definition, const FGameplayTag ResourceId,
			TResolveGlobalSystem ResolveGlobalSystem, const bool bRequireUnique = false)
		{
			FResourceBinding Match;
			for (int32 Index{}; Index < Definition.GetNumComponents(); ++Index)
			{
				const auto Data{ Definition.GetComponentAt(Index) };
				if (!Data.IsValid())
				{
					continue;
				}
				const auto* GlobalSystem{ ResolveGlobalSystem(Index, Data) };
				const auto* Resource{ GlobalSystem ? GlobalSystem->AsResourceHandler() : nullptr };
				if (!Resource || !Resource->MatchesResourceComponent(Data, ResourceId))
				{
					continue;
				}
				if (Match.GlobalSystem)
				{
					return { nullptr, Match.Index, Index };
				}
				Match = { GlobalSystem, Index };
				if (!bRequireUnique && !ResourceId.IsValid())
				{
					break;
				}
			}
			return Match;
		}
	};
}
