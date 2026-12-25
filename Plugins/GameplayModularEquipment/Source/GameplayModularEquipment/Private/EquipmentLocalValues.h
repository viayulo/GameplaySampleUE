#pragma once

#include "StructUtils/StructView.h"

namespace UE::Equipment::Local
{
	[[nodiscard]] bool ValidType(const UScriptStruct* Type);
	[[nodiscard]] bool ValidValue(FConstStructView Value);
}
