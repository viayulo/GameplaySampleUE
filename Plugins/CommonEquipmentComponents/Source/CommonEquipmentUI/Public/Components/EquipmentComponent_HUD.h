#pragma once

#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "UObject/SoftObjectPtr.h"

#include "EquipmentComponent_HUD.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

class UEquipmentHUDViewModel;
class UUserWidget;
struct FEquipmentHUDMount;

/** The local player owns the mount. Equipment only tracks its lifetime. */
USTRUCT()
struct FComponentLocalState_HUD : public FEquipmentComponentState
{
	GENERATED_BODY()

	TWeakPtr<FEquipmentHUDMount> Mount;
	bool bIsEquipped{ false };
};

/**
 * Configures an equipment item's Reticle and optional ResourceBar widgets plus MVVM ViewModel binding.
 * Widgets are mounted strictly for the owning local player while the item is active/equipped.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment HUD"))
struct FEquipmentComponent_HUD : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_HUD)

	EQUIPMENT_COMPONENT_STATES(void, FComponentLocalState_HUD)

	/** Soft UUserWidget class mounted into the Reticle HUD slot while equipped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	TSoftClassPtr<UUserWidget> ReticleWidgetClass;

	/** Used by the native Equipment Reticle and its subclasses. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	FEquipmentReticleStyle ReticleStyle;

	/** Optional local message channel provided by the owning pawn. Empty disables message-driven hit markers. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	FGameplayTag HitConfirmMessage;

	/** Optional soft UUserWidget class mounted into the ResourceBar HUD slot (ammo, heat, arrows) while equipped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	TSoftClassPtr<UUserWidget> ResourceBarWidgetClass;

	/** Optional resource ID. An empty selector works for a single pool. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD", meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	/** Optional custom UEquipmentHUDViewModel subclass instantiated for this item (defaults to UEquipmentHUDViewModel). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	TSubclassOf<UEquipmentHUDViewModel> ViewModelClass;

	/** Sort order passed to UEquipmentHUDSlotWidget when ordering multiple active widgets. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	int32 SortOrder{ 0 };

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const override;
#endif
};

#undef UE_API
