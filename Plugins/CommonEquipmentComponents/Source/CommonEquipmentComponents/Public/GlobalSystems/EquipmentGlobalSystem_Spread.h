#pragma once

#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentShotSolver.h"
#include "StructUtils/StructView.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentGlobalSystem_Spread.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

struct FEquipmentShotSettings;
struct FEquipmentShotSolution;
class UEquipmentInstance;

UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_Spread : public UEquipmentGlobalSystem, public IEquipmentShotReaction
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual const IEquipmentShotReaction* AsShotReaction() const override { return this; }
	UE_API virtual void OnShotExecuted(UEquipmentInstance& Host, double Now) const override;

#if WITH_EDITOR
	UE_API virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
};

/** Geometry is available with or without a Spread component. */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentShotSolver_Common : public UEquipmentShotSolver
{
	GENERATED_BODY()

public:
	UE_API virtual void ResolveShot(const UEquipmentInstance& Instance, const FEquipmentShotSettings& Settings,
		FEquipmentShotSolution& Shot) const override;
};

#undef UE_API
