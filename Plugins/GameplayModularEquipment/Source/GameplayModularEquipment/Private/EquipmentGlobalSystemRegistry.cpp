#include "EquipmentGlobalSystemRegistry.h"

#include "Engine/Engine.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentLog.h"
#include "EquipmentShotSolver.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystemRegistry)

UEquipmentGlobalSystemRegistry* UEquipmentGlobalSystemRegistry::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UEquipmentGlobalSystemRegistry>() : nullptr;
}

void UEquipmentGlobalSystemRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	RebuildRegistry();

	ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddUObject(
		this, &UEquipmentGlobalSystemRegistry::OnModulesChanged);
}

void UEquipmentGlobalSystemRegistry::Deinitialize()
{
	if (ModulesChangedHandle.IsValid())
	{
		FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
		ModulesChangedHandle.Reset();
	}

	ResolvedMap.Reset();
	ManualGlobalSystems.Reset();
	SelectedSolver = nullptr;
	ManualSolvers.Reset();
	CustomStages.Reset();
	StageTypes.Reset();
	DisabledSolvers.Reset();
	DisabledGlobalSystemClasses.Reset();
	WarnedMissingTypes.Reset();
	++Generation;

	Super::Deinitialize();
}

void UEquipmentGlobalSystemRegistry::OnModulesChanged(FName ModuleThatChanged, EModuleChangeReason ChangeReason)
{
	if (ChangeReason == EModuleChangeReason::ModuleLoaded || ChangeReason == EModuleChangeReason::ModuleUnloaded)
	{
		RebuildRegistry();
	}
}

void UEquipmentGlobalSystemRegistry::RegisterGlobalSystem(const UEquipmentGlobalSystem* GlobalSystemCDO)
{
	if (!IsValid(GlobalSystemCDO))
	{
		return;
	}

	if (!GlobalSystemCDO->HasAnyFlags(RF_ClassDefaultObject))
	{
		GlobalSystemCDO = GlobalSystemCDO->GetClass()->GetDefaultObject<UEquipmentGlobalSystem>();
	}

	if (!GlobalSystemCDO || GlobalSystemCDO->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		return;
	}

	if (ManualGlobalSystems.Contains(GlobalSystemCDO))
	{
		return;
	}
	DisabledGlobalSystemClasses.Remove(GlobalSystemCDO->GetClass()->GetClassPathName());
	ManualGlobalSystems.Add(GlobalSystemCDO);
	RebuildRegistry();
}

void UEquipmentGlobalSystemRegistry::UnregisterGlobalSystem(const UEquipmentGlobalSystem* GlobalSystemCDO)
{
	if (!IsValid(GlobalSystemCDO))
	{
		return;
	}

	const UClass* GlobalSystemClass{ GlobalSystemCDO->GetClass() };
	const FTopLevelAssetPath ClassPath{ GlobalSystemClass->GetClassPathName() };
	if (DisabledGlobalSystemClasses.Contains(ClassPath))
	{
		return;
	}

	ManualGlobalSystems.Remove(GlobalSystemClass->GetDefaultObject<UEquipmentGlobalSystem>());
	DisabledGlobalSystemClasses.Add(ClassPath);
	RebuildRegistry();
}

void UEquipmentGlobalSystemRegistry::RegisterShotSolver(const UEquipmentShotSolver* Solver)
{
	if (!IsValid(Solver) || Solver->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)) { return; }
	DisabledSolvers.Remove(Solver->GetClass()->GetClassPathName());
	ManualSolvers.AddUnique(Solver->GetClass()->GetDefaultObject<UEquipmentShotSolver>());
	RebuildShotSolvers();
}

void UEquipmentGlobalSystemRegistry::UnregisterShotSolver(const UEquipmentShotSolver* Solver)
{
	if (!IsValid(Solver)) { return; }
	DisabledSolvers.Add(Solver->GetClass()->GetClassPathName());
	ManualSolvers.Remove(Solver->GetClass()->GetDefaultObject<UEquipmentShotSolver>());
	RebuildShotSolvers();
}

void UEquipmentGlobalSystemRegistry::RebuildShotSolvers()
{
	SelectedSolver = nullptr;
	TArray<UClass*> Candidates;
	GetDerivedClasses(UEquipmentShotSolver::StaticClass(), Candidates, true);
	for (const UClass* Candidate : Candidates)
	{
		if (!Candidate || Candidate->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
			|| DisabledSolvers.Contains(Candidate->GetClassPathName())) { continue; }
		const auto* Solver{ Candidate->GetDefaultObject<UEquipmentShotSolver>() };
		if (!IsValid(Solver) || (!Solver->ShouldAutoRegister() && !ManualSolvers.Contains(Solver))) { continue; }
		if (!SelectedSolver || Solver->GetPriority() > SelectedSolver->GetPriority()
			|| (Solver->GetPriority() == SelectedSolver->GetPriority()
				&& Candidate->GetPathName() < SelectedSolver->GetClass()->GetPathName()))
		{
			SelectedSolver = Solver;
		}
	}
}

void UEquipmentGlobalSystemRegistry::RebuildRegistry()
{
	RebuildShotSolvers();
	ResolvedMap.Reset();
	WarnedMissingTypes.Reset();

	TMap<const UScriptStruct*, TArray<const UEquipmentGlobalSystem*>> CandidatesByType;

	auto CollectGlobalSystem = [&CandidatesByType](const UEquipmentGlobalSystem* CDO)
	{
		if (!IsValid(CDO) || !CDO->GetClass())
		{
			return;
		}
		if (CDO->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			return;
		}

		const UScriptStruct* TargetType = CDO->GetTargetComponentType();
		if (!TargetType || !TargetType->IsChildOf(FEquipmentComponent::StaticStruct()) || TargetType == FEquipmentComponent::StaticStruct())
		{
			return;
		}

		CandidatesByType.FindOrAdd(TargetType).AddUnique(CDO);
	};

	TArray<UClass*> DerivedClasses;
	GetDerivedClasses(UEquipmentGlobalSystem::StaticClass(), DerivedClasses, /*bRecursive=*/true);
	for (UClass* DerivedClass : DerivedClasses)
	{
		if (!DerivedClass || DerivedClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			continue;
		}

		if (DisabledGlobalSystemClasses.Contains(DerivedClass->GetClassPathName()))
		{
			continue;
		}
		const UEquipmentGlobalSystem* CDO{ DerivedClass->GetDefaultObject<UEquipmentGlobalSystem>() };
		if (IsValid(CDO) && CDO->ShouldAutoRegister())
		{
			CollectGlobalSystem(CDO);
		}
	}

	for (const TObjectPtr<const UEquipmentGlobalSystem>& ManualCDO : ManualGlobalSystems)
	{
		CollectGlobalSystem(ManualCDO.Get());
	}

	for (const TPair<const UScriptStruct*, TArray<const UEquipmentGlobalSystem*>>& Pair : CandidatesByType)
	{
		ResolveBestGlobalSystemForStruct(Pair.Key, Pair.Value);
	}

	++Generation;
}

void UEquipmentGlobalSystemRegistry::ResolveBestGlobalSystemForStruct(
	const UScriptStruct* TargetType,
	const TArray<const UEquipmentGlobalSystem*>& Candidates)
{
	if (!TargetType || Candidates.IsEmpty())
	{
		return;
	}

	TArray<const UEquipmentGlobalSystem*> SortedCandidates = Candidates;
	SortedCandidates.Sort([](const UEquipmentGlobalSystem& A, const UEquipmentGlobalSystem& B)
	{
		const int32 PrioA = A.GetPriority();
		const int32 PrioB = B.GetPriority();
		if (PrioA != PrioB)
		{
			return PrioA > PrioB;
		}
		return A.GetClass()->GetPathName() < B.GetClass()->GetPathName();
	});

	const UEquipmentGlobalSystem* Winner = SortedCandidates[0];
	if (SortedCandidates.Num() > 1 && SortedCandidates[1]->GetPriority() == Winner->GetPriority())
	{
		UE_LOG(LogEquipment, Error,
			TEXT("UEquipmentGlobalSystemRegistry: Priority tie (%d) for component '%s' between '%s' and '%s'. Using '%s' deterministically."),
			Winner->GetPriority(),
			*TargetType->GetName(),
			*Winner->GetClass()->GetPathName(),
			*SortedCandidates[1]->GetClass()->GetPathName(),
			*Winner->GetClass()->GetPathName());
	}

	ResolvedMap.Add(TargetType, Winner);
}

const UEquipmentGlobalSystem* UEquipmentGlobalSystemRegistry::FindGlobalSystemFor(
	const UScriptStruct* ComponentType, const bool bWarnIfMissing) const
{
	if (!ComponentType || !ComponentType->IsChildOf(FEquipmentComponent::StaticStruct()))
	{
		return nullptr;
	}

	const UScriptStruct* BaseStruct = FEquipmentComponent::StaticStruct();
	for (const UStruct* Current = ComponentType; Current && Current != BaseStruct; Current = Current->GetSuperStruct())
	{
		if (const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Current))
		{
			if (const TObjectPtr<const UEquipmentGlobalSystem>* Found = ResolvedMap.Find(ScriptStruct))
			{
				return Found->Get();
			}
		}
	}

	const TWeakObjectPtr<const UScriptStruct> WeakType(ComponentType);
	if (bWarnIfMissing && !WarnedMissingTypes.Contains(WeakType))
	{
		WarnedMissingTypes.Add(WeakType);
		UE_LOG(LogEquipment, Warning,
			TEXT("UEquipmentGlobalSystemRegistry: No global system registered for component type '%s'."),
			*ComponentType->GetName());
	}

	return nullptr;
}
