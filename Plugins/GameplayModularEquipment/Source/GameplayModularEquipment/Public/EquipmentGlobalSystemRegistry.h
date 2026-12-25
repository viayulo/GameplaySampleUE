#pragma once

#include "Modules/ModuleManager.h"
#include "EquipmentLocalSystem.h"
#include "Subsystems/EngineSubsystem.h"
#include "UObject/TopLevelAssetPath.h"

#include "EquipmentGlobalSystemRegistry.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentGlobalSystem;
class UEquipmentShotSolver;

/**
 * Engine subsystem that discovers and resolves stateless UEquipmentGlobalSystem CDOs by component struct.
 */
UCLASS(MinimalAPI)
class UEquipmentGlobalSystemRegistry : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API static UEquipmentGlobalSystemRegistry* Get();

	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	/** Enables this class as a candidate, including after an explicit unregister. Priority still applies. */
	UE_API void RegisterGlobalSystem(const UEquipmentGlobalSystem* GlobalSystemCDO);

	/** Suppresses this class across discovery passes until RegisterGlobalSystem or subsystem shutdown. */
	UE_API void UnregisterGlobalSystem(const UEquipmentGlobalSystem* GlobalSystemCDO);

	/** Rebuilds discovery and manual candidates. Existing slots retain their global systems through teardown. */
	UE_API void RebuildRegistry();

	/**
	 * Resolves the highest-priority global system for ComponentType by walking its GetSuperStruct() chain.
	 * Logs an error on priority ties and breaks ties deterministically by class path.
	 * Warns once per missing required component type per generation. Optional lookups remain silent.
	 */
	[[nodiscard]] UE_API const UEquipmentGlobalSystem* FindGlobalSystemFor(const UScriptStruct* ComponentType, bool bWarnIfMissing = true) const;

	UE_API void RegisterShotSolver(const UEquipmentShotSolver* Solver);
	UE_API void UnregisterShotSolver(const UEquipmentShotSolver* Solver);
	[[nodiscard]] const UEquipmentShotSolver* FindShotSolver() const { return SelectedSolver.Get(); }

	[[nodiscard]] uint32 GetGeneration() const
	{
		return Generation;
	}

private:
	friend struct FEquipmentLocalStageTraits;
	TMap<FGameplayTag, FEquipmentLocalStageTraits> CustomStages;

	// Retain reflected types until the provider unregisters.
	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<const UScriptStruct>> StageTypes;

	void RebuildShotSolvers();

	UPROPERTY(Transient)
	TObjectPtr<const UEquipmentShotSolver> SelectedSolver;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEquipmentShotSolver>> ManualSolvers;

	TSet<FTopLevelAssetPath> DisabledSolvers;
	void OnModulesChanged(FName ModuleThatChanged, EModuleChangeReason ChangeReason);
	void ResolveBestGlobalSystemForStruct(const UScriptStruct* TargetType, const TArray<const UEquipmentGlobalSystem*>& Candidates);

	UPROPERTY(Transient)
	TMap<TObjectPtr<const UScriptStruct>, TObjectPtr<const UEquipmentGlobalSystem>> ResolvedMap;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEquipmentGlobalSystem>> ManualGlobalSystems;

	// Keep the opt-out across module reloads without holding a reference to the class.
	TSet<FTopLevelAssetPath> DisabledGlobalSystemClasses;
	mutable TSet<TWeakObjectPtr<const UScriptStruct>> WarnedMissingTypes;
	uint32 Generation{ 1 };
	FDelegateHandle ModulesChangedHandle;
};

#undef UE_API
