#pragma once

#include "EquipmentShot.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentShotSolver.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentGlobalSystemRegistry;
class UEquipmentInstance;

/** Stateless world geometry query. Discovery and overrides always select the class default object. */
UCLASS(Abstract, MinimalAPI, Const)
class UEquipmentShotSolver : public UObject
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual bool ShouldAutoRegister() const { return true; }
	[[nodiscard]] virtual int32 GetPriority() const { return 0; }
	virtual void ResolveShot(const UEquipmentInstance& Instance, const FEquipmentShotSettings& Settings,
		FEquipmentShotSolution& OutShot) const PURE_VIRTUAL(UEquipmentShotSolver::ResolveShot, );
};

UCLASS(MinimalAPI)
class UEquipmentWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Passing null restores registry selection in this world. */
	UE_API void SetShotSolverOverride(const UEquipmentShotSolver* Solver);
	[[nodiscard]] UE_API const UEquipmentShotSolver* ResolveShotSolver(const UEquipmentGlobalSystemRegistry* RegistryOverride = nullptr) const;

private:
	UPROPERTY(Transient)
	TObjectPtr<const UEquipmentShotSolver> Override;
};

#undef UE_API
