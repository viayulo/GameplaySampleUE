#pragma once

#include "EquipmentInputTypes.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentTypes.h"
#include "StructUtils/StructView.h"
#include "UObject/NameTypes.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/EquipmentDebugTypes.h"
#endif

#include <type_traits>

#include "EquipmentComponent.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentDefinition;
#if WITH_EDITOR
class FDataValidationContext;
#endif

/** Empty base struct for all Replicated and Local component runtime states. */
USTRUCT(BlueprintType)
struct FEquipmentComponentState
{
	GENERATED_BODY()
};

/**
 * Data-only base struct for immutable equipment component configuration stored on UEquipmentDefinition.
 * Contains only metadata, editor validation, and Gameplay Debugger diagnostic virtuals.
 */
USTRUCT(BlueprintType, meta = (Hidden))
struct FEquipmentComponent
{
	GENERATED_BODY()

	virtual ~FEquipmentComponent() = default;

	/** Input eligibility is evaluated before priority on both peers. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	EEquipmentModuleInputFilter ModuleInputFilter{ EEquipmentModuleInputFilter::OnlyWhenActiveModule };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	int32 InputPriority{ 0 };

	/** Opt in to replacing the execution host's component when attached as a modifier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments", AdvancedDisplay)
	bool bOverridesHostComponent{ false };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments", meta = (EditCondition = "bOverridesHostComponent"))
	int32 OverridePriority{ 0 };

	/** Inherited by derived components so a family may occur at most once per definition. */
	[[nodiscard]] virtual const UScriptStruct* GetSingletonFamily() const { return nullptr; }

	/** Data-only components can opt out of missing-global system diagnostics. Registered handlers still run. */
	[[nodiscard]] virtual bool RequiresGlobalSystem() const
	{
		return true;
	}

	/** Optional name within this definition and exact component type. Keep stable across edits to saved items. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Identity")
	FName ComponentId{ NAME_None };

	[[nodiscard]] FName GetComponentId() const { return ComponentId; }

	/** Only persistence may supply a domain-specific default before the definition falls back to the struct name. */
	[[nodiscard]] virtual FName GetPersistenceId() const { return GetComponentId(); }

	/** Returns the UScriptStruct deriving from FEquipmentComponentState used for replicated state, or nullptr if none. */
	[[nodiscard]] virtual const UScriptStruct* GetReplicatedStateType() const
	{
		return nullptr;
	}

	/** Returns the UScriptStruct deriving from FEquipmentComponentState used for local-only state, or nullptr if none. */
	[[nodiscard]] virtual const UScriptStruct* GetLocalStateType() const
	{
		return nullptr;
	}

	/** Declares which state registries are captured in loadout snapshots. */
	[[nodiscard]] virtual EEquipmentStatePersistence GetStatePersistence() const
	{
		return EEquipmentStatePersistence::None;
	}

#if WITH_EDITOR
	/** Optional editor-time validation hook called by UEquipmentDefinition::IsDataValid. */
	virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const
	{
	}
#endif

	/** Publish a value copy for preset logic. Only the matching occurrence's state is supplied. */
	[[nodiscard]] virtual const UScriptStruct* GetLocalReadModelType() const { return nullptr; }
	[[nodiscard]] virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(
		FConstStructView Replicated, FConstStructView Local, double ServerTime) const
	{
		return {};
	}

#if WITH_GAMEPLAY_DEBUGGER
	/**
	 * Runtime debug text shown in the Gameplay Debugger "Equipment" category (component details view).
	 * Read-only and side-effect free. Use Gameplay Debugger color tags ({white}, {grey}, {green}, {yellow},
	 * {red}, {cyan}); separate lines with '\n'. Must work for both server and local views (Context.bIsServerView).
	 */
	[[nodiscard]] virtual FString GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const
	{
		return TEXT("{grey}No GetGameplayDebuggerInfo() implementation.");
	}
#endif
};

namespace UE::Equipment::Private
{
	template <typename TState>
	[[nodiscard]] const UScriptStruct* ResolveComponentStateStruct()
	{
		if constexpr (std::is_void_v<TState>)
		{
			return nullptr;
		}
		else
		{
			static_assert(std::is_base_of_v<FEquipmentComponentState, TState>,
				"Equipment component state types must derive from FEquipmentComponentState.");
			return TState::StaticStruct();
		}
	}
} // namespace UE::Equipment::Private

/** Implements GetReplicatedStateType and GetLocalStateType with static_assert validation (pass void for no state). */
#define EQUIPMENT_COMPONENT_STATES(ReplicatedT, LocalT) \
	[[nodiscard]] virtual const UScriptStruct* GetReplicatedStateType() const override \
	{ \
		return UE::Equipment::Private::ResolveComponentStateStruct<ReplicatedT>(); \
	} \
	[[nodiscard]] virtual const UScriptStruct* GetLocalStateType() const override \
	{ \
		return UE::Equipment::Private::ResolveComponentStateStruct<LocalT>(); \
	}

#define EQUIPMENT_SINGLETON_COMPONENT(FamilyStruct) \
	[[nodiscard]] virtual const UScriptStruct* GetSingletonFamily() const override \
	{ \
		static_assert(std::is_base_of_v<FEquipmentComponent, FamilyStruct>); \
		return FamilyStruct::StaticStruct(); \
	}

#undef UE_API
