#include "EquipmentShotSolver.h"

#include "EquipmentGlobalSystemRegistry.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentShotSolver)

void UEquipmentWorldSubsystem::SetShotSolverOverride(const UEquipmentShotSolver* Solver)
{
	Override = IsValid(Solver) && !Solver->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
		? Solver->GetClass()->GetDefaultObject<UEquipmentShotSolver>() : nullptr;
}

const UEquipmentShotSolver* UEquipmentWorldSubsystem::ResolveShotSolver(const UEquipmentGlobalSystemRegistry* RegistryOverride) const
{
	if (IsValid(Override.Get())) { return Override.Get(); }
	const auto* Registry{ RegistryOverride ? RegistryOverride : UEquipmentGlobalSystemRegistry::Get() };
	return Registry ? Registry->FindShotSolver() : nullptr;
}
