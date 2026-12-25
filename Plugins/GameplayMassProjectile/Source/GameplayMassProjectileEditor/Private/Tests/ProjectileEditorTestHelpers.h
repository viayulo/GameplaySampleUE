#pragma once

#include "CoreTypes.h"
#include "MassEntityTraitBase.h"
#include "ProjectileEditorTestHelpers.generated.h"

class FDataValidationContext;
class UWorld;
struct FMassEntityTemplateBuildContext;

/**
 * Test trait whose IsDataValid always reports an error, verifying UProjectileConfigValidator trait forwarding.
 */
UCLASS(NotBlueprintable)
class UProjectileEditorTestFailingTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override {}

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
