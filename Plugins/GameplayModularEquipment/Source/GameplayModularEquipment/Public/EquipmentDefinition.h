#pragma once

#include "Engine/DataAsset.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentComponent.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPath.h"

#include <type_traits>

#include "EquipmentDefinition.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentLocalSystemPreset;

/**
 * Immutable data asset describing an item's allowed slots, wielding rules, and modular components.
 */
UCLASS(MinimalAPI, BlueprintType, Const)
class UEquipmentDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static UE_API const FPrimaryAssetType PrimaryAssetType;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments")
	EEquipmentPartRole PartRole{ EEquipmentPartRole::RootOrStandalone };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments", meta = (Categories = "Equipment.Part"))
	FGameplayTagContainer PartTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments", meta = (Categories = "AttachSlot"))
	FGameplayTagContainer BlockedAttachSlotTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Attachments")
	TArray<FEquipmentAttachmentSlotConfig> AttachmentSlots;

	[[nodiscard]] const FEquipmentAttachmentSlotConfig* FindAttachmentSlot(FGameplayTag Slot) const
	{
		return AttachmentSlots.FindByPredicate([Slot](const auto& Entry) { return Entry.SlotTag == Slot; });
	}

	/** Loadout slots that are allowed to hold instances of this definition. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment", meta = (Categories = "Equipment.Slot"))
	FGameplayTagContainer AllowedSlotTags;

	/** First-class wielding and equip/unequip timing configuration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	FEquipmentWieldingRule WieldingRule;

	/** Immutable component configuration structs evaluated by stateless global systems. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment", meta = (ExcludeBaseStruct))
	TArray<TInstancedStruct<FEquipmentComponent>> Components;

	/** Ordered Local systems. Unset intentionally leaves the instance with no Local behavior. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TObjectPtr<const UEquipmentLocalSystemPreset> LocalSystemPreset;

	[[nodiscard]] int32 GetNumComponents() const
	{
		return Components.Num();
	}

	/** Returns a read-only view of the component at Index, or an empty view if out of range / unset. */
	[[nodiscard]] UE_API TConstStructView<FEquipmentComponent> GetComponentAt(int32 Index) const;

	/** Returns the save key for a persistent component, or None for an invalid or nonpersistent component. */
	[[nodiscard]] UE_API FName GetComponentPersistenceId(int32 Index) const;

	/** Requires an exact component type and a unique, nonempty persistence ID. */
	[[nodiscard]] UE_API int32 FindPersistentComponentIndex(const FSoftObjectPath& ComponentType, FName PersistenceId) const;

	/** A named selector must match exactly one compatible type. Missing and ambiguous names return INDEX_NONE. */
	[[nodiscard]] UE_API int32 ResolveComponentIndex(const UScriptStruct* ComponentType, const FEquipmentComponentSelector& Selector) const;

	/** Returns the index of the Nth (Occurrence) component matching or deriving from ComponentType, or INDEX_NONE. */
	[[nodiscard]] UE_API int32 FindComponentIndex(const UScriptStruct* ComponentType, int32 Occurrence = 0) const;

	/** Typed helper returning the Nth (Occurrence) component matching or deriving from T, or nullptr. */
	template <typename T>
	[[nodiscard]] const T* FindComponent(int32 Occurrence = 0) const
	{
		static_assert(std::is_base_of_v<FEquipmentComponent, T>,
			"T must derive from FEquipmentComponent.");
		const int32 Index = FindComponentIndex(T::StaticStruct(), Occurrence);
		if (Index != INDEX_NONE)
		{
			return Components[Index].GetPtr<T>();
		}
		return nullptr;
	}

	/** Typed helper returning the index of the Nth (Occurrence) component matching or deriving from T, or INDEX_NONE. */
	template <typename T>
	[[nodiscard]] int32 FindComponentIndex(int32 Occurrence = 0) const
	{
		static_assert(std::is_base_of_v<FEquipmentComponent, T>,
			"T must derive from FEquipmentComponent.");
		return FindComponentIndex(T::StaticStruct(), Occurrence);
	}

	[[nodiscard]] UE_API virtual FPrimaryAssetId GetPrimaryAssetId() const override;

#if WITH_EDITOR
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnValidateEquipmentDefinition, const UEquipmentDefinition&, FDataValidationContext&);
	[[nodiscard]] static UE_API FOnValidateEquipmentDefinition& OnValidateDefinition();
	UE_API void ValidateComponentSelector(FDataValidationContext& Context, const FString& FieldPath,
		const UScriptStruct* ComponentType, const FEquipmentComponentSelector& Selector) const;
	UE_API void ValidateComponentAt(int32 Index, FDataValidationContext& Context) const;

	/** Validate a consumer against the same global system matching rules used by equipment instances. */
	UE_API void ValidateResourceBinding(FDataValidationContext& Context, const FString& FieldPath,
		FGameplayTag ResourceId, bool bRequireReload = false) const;
	[[nodiscard]] UE_API virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};

#undef UE_API
