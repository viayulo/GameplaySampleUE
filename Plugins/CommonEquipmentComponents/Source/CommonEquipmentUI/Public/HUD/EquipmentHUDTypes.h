#pragma once

#include "Engine/StreamableManager.h"
#include "Templates/SharedPointer.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#include "EquipmentHUDTypes.generated.h"

class UEquipmentHUDViewModel;
class UEquipmentInstance;
class UUserWidget;

/** HUD slot roles supported by CommonEquipmentUI. */
UENUM(BlueprintType)
enum class EEquipmentHUDWidgetRole : uint8
{
	/** Crosshair / reticle mounted on the player HUD while the equipment is active. */
	Reticle,
	/** Optional ammo, charge, or overheat status bar mounted while the equipment is active. */
	ResourceBar
};

/** Runtime registration entry tracked by UEquipmentHUDSubsystem for one widget mount request. */
USTRUCT(BlueprintType)
struct FEquipmentHUDRegistration
{
	GENERATED_BODY()

	uint64 RegistrationId{ 0 };

	/** HUD role targeted by this registration (Reticle or ResourceBar). */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|HUD")
	EEquipmentHUDWidgetRole Role{ EEquipmentHUDWidgetRole::Reticle };

	/** Soft widget class asynchronously loaded on the owning local client. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|HUD")
	TSoftClassPtr<UUserWidget> WidgetClass;

	/** Resolved widget class once async/sync load completes. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|HUD")
	TObjectPtr<UClass> LoadedWidgetClass{ nullptr };

	/** Shared MVVM ViewModel bound into the mounted widget instance. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Equipment|HUD")
	TObjectPtr<UEquipmentHUDViewModel> ViewModel{ nullptr };

	/** Sort order used by UEquipmentHUDSlotWidget when ordering multiple active registrations. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|HUD")
	int32 SortOrder{ 0 };

	[[nodiscard]] COMMONEQUIPMENTUI_API bool MatchesSource(const UEquipmentInstance* Source) const;

private:
	friend class UEquipmentHUDSubsystem;
	TWeakObjectPtr<UEquipmentInstance> SourceInstance;
	TSharedPtr<FStreamableHandle> LoadHandle;
};
