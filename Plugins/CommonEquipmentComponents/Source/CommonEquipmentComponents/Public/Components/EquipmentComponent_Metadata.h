#pragma once

#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/SoftObjectPtr.h"

#include "EquipmentComponent_Metadata.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentDefinition;
class UEquipmentInstance;
class UTexture2D;

/**
 * Pure data component storing descriptive metadata (display name, description, manufacturer, icon, tags)
 * readable by HUD, inventory, shop, tooltip, and kill-feed systems.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Metadata"))
struct FEquipmentComponent_Metadata : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_Metadata)

	[[nodiscard]] virtual bool RequiresGlobalSystem() const override { return false; }

	/** Localized display name shown in HUD, inventory, tooltips, and kill feeds. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Metadata")
	FText DisplayName;

	/** Localized item description or lore text shown in inspection and shop screens. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Metadata", meta = (MultiLine = true))
	FText Description;

	/** Localized manufacturer, brand, or origin name for this equipment item. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Metadata")
	FText Manufacturer;

	/** Soft texture reference for this equipment's primary icon. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Metadata")
	TSoftObjectPtr<UTexture2D> Icon;

	/** Free-form gameplay tags describing presentation, category, rarity, or filtering metadata. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Metadata")
	FGameplayTagContainer MetadataTags;

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const override;
#endif
};

/** Blueprint helpers for reading FEquipmentComponent_Metadata from UEquipmentDefinition or UEquipmentInstance. */
UCLASS(MinimalAPI)
class UEquipmentMetadataBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Copies the first FEquipmentComponent_Metadata from Definition into OutMetadata; returns false if missing. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Metadata", meta = (DisplayName = "Get Equipment Metadata (From Definition)"))
	[[nodiscard]] static UE_API bool GetEquipmentMetadataFromDefinition(const UEquipmentDefinition* Definition, FEquipmentComponent_Metadata& OutMetadata);

	/** Copies the first FEquipmentComponent_Metadata from Instance's definition into OutMetadata; returns false if missing. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Metadata", meta = (DisplayName = "Get Equipment Metadata (From Instance)"))
	[[nodiscard]] static UE_API bool GetEquipmentMetadataFromInstance(const UEquipmentInstance* Instance, FEquipmentComponent_Metadata& OutMetadata);
};

#undef UE_API
