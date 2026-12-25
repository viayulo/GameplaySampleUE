#pragma once

#include "Containers/AllowShrinking.h"
#include "Containers/Array.h"
#include "Templates/UnrealTemplate.h"

#include <type_traits>

namespace UE::Equipment
{
	/** Keep the small wire arrays in chronological order without a replicated cursor. */
	template<int32 Limit, typename T, typename Allocator>
	void AppendRecent(TArray<T, Allocator>& History, std::type_identity_t<T> Entry)
	{
		static_assert(Limit > 0);
		if (History.Num() >= Limit)
		{
			History.RemoveAt(0, History.Num() - Limit + 1, EAllowShrinking::No);
		}
		History.Add(MoveTemp(Entry));
	}
}
