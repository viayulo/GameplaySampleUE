#pragma once

#include "HUD/EquipmentHUDTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"

#include "EquipmentHUDSubsystem.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

class APawn;
class UEquipmentHUDViewModel;
class UEquipmentInstance;
class UEquipmentManagerComponent;
class UUserWidget;
struct FComponentLocalState_HUD;
struct FEquipmentComponent_HUD;
struct FEquipmentHUDMount;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentHUDRoleChanged, EEquipmentHUDWidgetRole /*Role*/);

/**
 * Per-LocalPlayer subsystem managing active Reticle and ResourceBar widget mounts
 * and notifying UEquipmentHUDSlotWidget instances when mounted equipment changes.
 */
UCLASS(MinimalAPI)
class UEquipmentHUDSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	/** Broadcast whenever registrations for a widget role change or finish async loading. */
	FOnEquipmentHUDRoleChanged OnRoleRegistrationsChanged;

	UE_API virtual void Deinitialize() override;

	/** Resolves the UEquipmentHUDSubsystem for a locally controlled player pawn, or nullptr for AI/servers/proxies. */
	[[nodiscard]] static UE_API UEquipmentHUDSubsystem* GetForPawn(const APawn* Pawn);

	/** The currently mounted view for this root on this player, including pending widget loads. */
	[[nodiscard]] UE_API UEquipmentHUDViewModel* FindViewModel(const UEquipmentInstance* Root) const;
	static void Mount(UEquipmentInstance& Root, const FEquipmentComponent_HUD& Settings, FComponentLocalState_HUD& State);
	static void Unmount(FComponentLocalState_HUD& State);

	/** Registers a soft widget class and ViewModel for Role; returns a unique non-zero RegistrationId (0 on invalid input). */
	[[nodiscard("Keep the registration ID to unregister the widget.")]]
	UE_API uint64 RegisterEquipmentWidget(
		EEquipmentHUDWidgetRole Role,
		const TSoftClassPtr<UUserWidget>& WidgetClass,
		UEquipmentHUDViewModel* ViewModel,
		UEquipmentInstance* SourceInstance,
		int32 SortOrder = 0);

	/** Unregisters a previously registered widget by RegistrationId and cancels any pending async load. */
	UE_API void UnregisterEquipmentWidget(uint64 RegistrationId);

	/** Re-evaluates dual-wield state across all active ViewModels belonging to Manager. */
	UE_API void NotifyDualWieldStateChanged(const UEquipmentManagerComponent* Manager);

	/** Copies all currently loaded registrations matching Role, sorted by (SortOrder, RegistrationId). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|HUD")
	UE_API void GetLoadedRegistrationsForRole(EEquipmentHUDWidgetRole Role, TArray<FEquipmentHUDRegistration>& OutRegistrations) const;

private:
	void HandleWidgetClassLoaded(uint64 RegistrationId);
	TArray<TSharedPtr<FEquipmentHUDMount>> ActiveMounts;

	UPROPERTY(Transient)
	TArray<FEquipmentHUDRegistration> ActiveRegistrations;

	uint64 NextRegistrationId{ 1 };
};

#undef UE_API
