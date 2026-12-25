#pragma once

#include "Commandlets/Commandlet.h"
#include "Containers/UnrealString.h"

#include "EquipmentCosmeticSmokeCommandlet.generated.h"

/** Opt-in, two-package cook fixture. Preview and prepare use a fresh run GUID. */
UCLASS()
class UEquipmentCosmeticSmokeCommandlet final : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
