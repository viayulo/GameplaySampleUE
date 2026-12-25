#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "HUD/EquipmentHUDTypes.h"
#include "Misc/Optional.h"
#include "Templates/SubclassOf.h"

#include "EquipmentHUDSlotWidget.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

class UEquipmentHUDSubsystem;
class UEquipmentHUDViewModel;
class UPanelWidget;

/** Runtime record tracking one child widget currently mounted inside UEquipmentHUDSlotWidget. */
USTRUCT()
struct FEquipmentHUDMountedEntry
{
	GENERATED_BODY()

	uint64 RegistrationId{ 0 };
	TOptional<ESlateVisibility> VisibilityBeforeHiding;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> Widget{ nullptr };

	UPROPERTY(Transient)
	TObjectPtr<UEquipmentHUDViewModel> ViewModel{ nullptr };
};

/**
 * Reusable container widget placed on a player HUD to automatically mount Reticle or ResourceBar
 * widgets matching WidgetRole and inject the owning equipment item's UEquipmentHUDViewModel.
 */
UCLASS(MinimalAPI, Blueprintable, meta = (DisplayName = "Equipment HUD Slot"))
class UEquipmentHUDSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Returns mounted equipment widgets, including hidden ones. The player's idle widget is separate. */
	UFUNCTION(BlueprintPure, Category = "Equipment|HUD")
	UE_API void GetMountedWidgets(TArray<UUserWidget*>& OutWidgets) const;

protected:
	[[nodiscard]] UE_API virtual TSharedRef<SWidget> RebuildWidget() override;
	UE_API virtual void NativeConstruct() override;
	UE_API virtual void NativeDestruct() override;
	UE_API virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** Widget role displayed by this slot (Reticle or ResourceBar). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|HUD")
	EEquipmentHUDWidgetRole WidgetRole{ EEquipmentHUDWidgetRole::Reticle };

	/** Optional player HUD widget shown when no equipment reticle is visible. Uses no equipment ViewModel. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|HUD",
		meta = (ExposeOnSpawn = "true", EditCondition = "WidgetRole == EEquipmentHUDWidgetRole::Reticle",
			EditConditionHides, DisallowedClasses = "/Script/CommonEquipmentUI.EquipmentHUDSlotWidget"))
	TSubclassOf<UUserWidget> IdleReticleWidgetClass;

	/**
	 * If true, mounts only the highest-priority registration (typical for a shared Reticle).
	 * If false, mounts all active registrations in sort order (e.g., dual-wield ResourceBars).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|HUD")
	bool bSingleActiveWidget{ true };

	/** Optional named panel widget in a Blueprint subclass; uses an auto-created root Overlay if unbound. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> SlotContainer{ nullptr };

	/** Invoked whenever this slot creates and mounts a child equipment widget. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|HUD")
	UE_API void OnEquipmentWidgetMounted(UUserWidget* MountedWidget, UEquipmentHUDViewModel* ViewModel);
	UE_API virtual void OnEquipmentWidgetMounted_Implementation(UUserWidget* MountedWidget, UEquipmentHUDViewModel* ViewModel);

	/** Invoked right before this slot unmounts and removes a child equipment widget. */
	UFUNCTION(BlueprintNativeEvent, Category = "Equipment|HUD")
	UE_API void OnEquipmentWidgetUnmounted(UUserWidget* UnmountedWidget);
	UE_API virtual void OnEquipmentWidgetUnmounted_Implementation(UUserWidget* UnmountedWidget);

private:
	void HandleRoleRegistrationsChanged(EEquipmentHUDWidgetRole ChangedRole);
	void RebuildMountedWidgets();
	void RefreshReticleVisibility();
	void UnmountAllWidgets();
	[[nodiscard]] UPanelWidget* ResolveSlotContainer() const;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> IdleReticleWidget;

	UPROPERTY(Transient)
	TArray<FEquipmentHUDMountedEntry> MountedEntries;

	TWeakObjectPtr<UEquipmentHUDSubsystem> BoundSubsystem;
	FDelegateHandle RoleChangedHandle;
};

#undef UE_API
