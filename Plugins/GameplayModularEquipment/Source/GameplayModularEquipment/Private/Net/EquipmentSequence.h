#pragma once

#include "CoreTypes.h"

namespace UE::Equipment
{
	/** Modular wrap-safe uint16 comparison: returns true if A >= B in 16-bit sequence space (with 0 as invalid). */
	[[nodiscard]] constexpr bool IsRequestIdNewerOrEqual(const uint16 A, const uint16 B)
	{
		if (A == 0 || B == 0)
		{
			return A == B;
		}
		return static_cast<int16>(A - B) >= 0;
	}

	/** Advances RequestId while reserving 0 as invalid. */
	[[nodiscard]] constexpr uint16 NextRequestId(const uint16 Current)
	{
		uint16 Next = static_cast<uint16>(Current + 1);
		if (Next == 0)
		{
			Next = 1;
		}
		return Next;
	}
} // namespace UE::Equipment

static_assert(UE::Equipment::NextRequestId(65535) == 1);
static_assert(UE::Equipment::IsRequestIdNewerOrEqual(1, 65535));
static_assert(!UE::Equipment::IsRequestIdNewerOrEqual(65535, 1));
static_assert(!UE::Equipment::IsRequestIdNewerOrEqual(1, 0));
