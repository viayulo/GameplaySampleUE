#pragma once

#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "EquipmentTypes.h"
#include "EquipmentReloadTypes.h"
#include "GameplayTagContainer.h"
#include "Math/Vector2D.h"
#include "MVVMViewModelBase.h"
#include "UObject/SoftObjectPtr.h"
#include "Templates/SharedPointer.h"

#include "EquipmentHUDViewModel.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

class UEquipmentInstance;
class FEquipmentHUDSource;
class UTexture2D;

/**
 * Push-based UE5 MVVM ViewModel receiving local player snapshots.
 * Exposes UI metadata, ammo/energy/overheat/reload status, active trigger mode,
 * and dual-wielding context so widget designers can style single vs. dual-wield HUDs.
 */
UCLASS(MinimalAPI, Blueprintable, DisplayName = "Equipment HUD ViewModel")
class UEquipmentHUDViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UE_API virtual void BeginDestroy() override;

	/** Binds this ViewModel to InInstance and immediately populates all FieldNotify properties. */
	UE_API void InitializeForEquipment(
		UEquipmentInstance* InInstance,
		FGameplayTag InResourceIdTag = FGameplayTag());

	/** Unbinds all delegates from the bound equipment instance and manager. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|UI")
	UE_API void Deinitialize();

	/** Refreshes metadata, dual-wield state, resource fields, and trigger mode fields. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|UI")
	UE_API void RefreshAllFields();

	/** Refreshes only fast-changing fields (lazy resource regen, reserve, and trigger charge progress). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|UI")
	UE_API void RefreshDynamicFields();

	/** Refreshes slot activation and owner-level dual-wield state (bIsDualWielding, EquippedItemCount, OccupiedWieldingPoints). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|UI")
	UE_API void RefreshDualWieldState();

	/** Returns true only while a reload, passive energy regen, overheat recovery, or trigger charge is actively changing. */
	UFUNCTION(BlueprintPure, Category = "Equipment|UI")
	[[nodiscard]] UE_API bool NeedsContinuousRefresh() const;

	UFUNCTION(BlueprintPure, Category = "Equipment|UI")
	[[nodiscard]] FEquipmentReticleStyle GetReticleStyle() const { return ReticleStyle; }
	[[nodiscard]] FEquipmentReticleFeedback GetReticleFeedback() const { return ReticleFeedback; }

	/** Resolve the current module's visibility against the owning HUD's optional idle widget. */
	[[nodiscard]] UE_API bool ShouldShowEquipmentReticle(bool bHasIdleReticle) const;

	/** The native reload ring takes priority over either idle or aim artwork. */
	[[nodiscard]] bool ShouldShowReloadReticle() const
	{
		return bHasResource && bIsReloading && ReticleStyle.bShowReloadReticle
			&& ReticleStyle.Visibility != EEquipmentReticleVisibility::Hidden;
	}

	/** Called by the reticle slot. Projects the current aim even while the weapon is idle. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|UI|Reticle")
	UE_API void RefreshReticle();

	[[nodiscard]] float GetSpreadAngle() const { return SpreadAngle; }
	[[nodiscard]] float GetNormalizedSpread() const { return NormalizedSpread; }
	[[nodiscard]] FVector2D GetPredictedShotOffset() const { return PredictedShotOffset; }
	[[nodiscard]] int32 GetShotSequence() const { return ShotSequence; }
	[[nodiscard]] bool IsMuzzleObstructed() const { return bIsMuzzleObstructed; }
	[[nodiscard]] bool HasPredictedShot() const { return bHasPredictedShot; }
	[[nodiscard]] UE_API float GetShotPulse(float Duration) const;

	[[nodiscard]] const FText& GetDisplayName() const { return DisplayName; }
	[[nodiscard]] const FText& GetDescription() const { return Description; }
	[[nodiscard]] const FText& GetManufacturer() const { return Manufacturer; }
	[[nodiscard]] const TSoftObjectPtr<UTexture2D>& GetIcon() const { return Icon; }
	[[nodiscard]] const FGameplayTagContainer& GetMetadataTags() const { return MetadataTags; }
	[[nodiscard]] FGameplayTag GetSlotTag() const { return SlotTag; }
	[[nodiscard]] FGameplayTag GetActiveWieldingPoint() const { return ActiveWieldingPoint; }
	[[nodiscard]] EEquipmentSlotActivation GetActivationState() const { return ActivationState; }
	[[nodiscard]] bool IsDualWielding() const { return bIsDualWielding; }
	[[nodiscard]] int32 GetEquippedItemCount() const { return EquippedItemCount; }
	[[nodiscard]] const FGameplayTagContainer& GetOccupiedWieldingPoints() const { return OccupiedWieldingPoints; }
	[[nodiscard]] bool HasResource() const { return bHasResource; }
	[[nodiscard]] float GetCurrentResource() const { return CurrentResource; }
	[[nodiscard]] float GetMaxResource() const { return MaxResource; }
	[[nodiscard]] float GetReserveResource() const { return ReserveResource; }
	[[nodiscard]] bool HasInfiniteReserve() const { return bHasInfiniteReserve; }
	[[nodiscard]] bool IsEmpty() const { return bIsEmpty; }
	[[nodiscard]] bool IsOverheated() const { return bIsOverheated; }
	[[nodiscard]] bool IsReloading() const { return bIsReloading; }
	[[nodiscard]] float GetReloadStageProgress() const { return ReloadStageProgress; }
	[[nodiscard]] bool HasSavedReloadProgress() const { return bHasSavedReloadProgress; }
	[[nodiscard]] bool ReloadBlocksTrigger() const { return bReloadBlocksTrigger; }
	[[nodiscard]] bool CanReload() const { return bCanReload; }
	[[nodiscard]] int32 GetTriggerModeIndex() const { return TriggerModeIndex; }
	[[nodiscard]] const FText& GetTriggerModeName() const { return TriggerModeName; }
	[[nodiscard]] float GetTriggerChargeProgress() const { return TriggerChargeProgress; }

	//~ Begin Computed FieldNotify Accessors
	/** Returns CurrentResource / MaxResource in [0..1] (0 when MaxResource <= 0). */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "Equipment|UI|Resource")
	[[nodiscard]] UE_API float GetResourcePercent() const;

	/** Returns CurrentResource rounded to the nearest integer for counter text widgets. */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "Equipment|UI|Resource")
	[[nodiscard]] UE_API int32 GetCurrentResourceInt() const;

	/** Returns MaxResource rounded to the nearest integer. */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "Equipment|UI|Resource")
	[[nodiscard]] UE_API int32 GetMaxResourceInt() const;

	/** Returns ReserveResource rounded to the nearest integer. */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "Equipment|UI|Resource")
	[[nodiscard]] UE_API int32 GetReserveResourceInt() const;
	//~ End Computed FieldNotify Accessors

protected:
	/** Local presentation only. Cleared when the pawn or source goes away. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	FEquipmentReticleFeedback ReticleFeedback;

	/** Current half-angle in degrees. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	float SpreadAngle{ 0.0f };

	/** Reticle expansion from zero at rest to one at the configured maximum cone. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	float NormalizedSpread{ 0.0f };

	/** DPI-correct widget units relative to the owning player's screen center. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	FVector2D PredictedShotOffset{ FVector2D::ZeroVector };

	/** Current per-item shot sequence, including local prediction. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	int32 ShotSequence{ 0 };

	/** Cover interrupts the shot between muzzle and camera target. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	bool bIsMuzzleObstructed{ false };

	/** True while a valid endpoint projects into the local player view. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Reticle")
	bool bHasPredictedShot{ false };

	/** Item display name sourced from FEquipmentComponent_Metadata. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Identity")
	FText DisplayName;

	/** Item description or lore text sourced from FEquipmentComponent_Metadata. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Identity")
	FText Description;

	/** Manufacturer or origin label sourced from FEquipmentComponent_Metadata. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Identity")
	FText Manufacturer;

	/** Soft UI icon sourced from FEquipmentComponent_Metadata. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Identity")
	TSoftObjectPtr<UTexture2D> Icon;

	/** Presentation/category/rarity metadata tags sourced from FEquipmentComponent_Metadata. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Identity")
	FGameplayTagContainer MetadataTags;

	/** Loadout slot tag where this equipment item resides. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Slot")
	FGameplayTag SlotTag;

	/** Wielding point occupied by this specific item (e.g., Hand.OffHand vs Hand.Dominant for dual-wield widgets). */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Slot")
	FGameplayTag ActiveWieldingPoint;

	/** Effective activation lifecycle state of this item's slot. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Slot")
	EEquipmentSlotActivation ActivationState{ EEquipmentSlotActivation::Empty };

	/** True whenever two or more active equipment instances occupy wielding points on the owning manager. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|DualWield")
	bool bIsDualWielding{ false };

	/** Total number of Equipping or Equipped equipment instances on the owning manager. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|DualWield")
	int32 EquippedItemCount{ 0 };

	/** Union of all wielding point tags currently occupied on the owning manager. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|DualWield")
	FGameplayTagContainer OccupiedWieldingPoints;

	/** True when the bound equipment item contains a matching resource component. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bHasResource{ false };

	/** Current active ammo, charge, energy, or stack count. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float CurrentResource{ 0.0f };

	/** Maximum per-item resource capacity. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float MaxResource{ 0.0f };

	/** Remaining reserve resource balance reported by IEquipmentResourceProviderInterface. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float ReserveResource{ 0.0f };

	/** True when the item or external provider grants unlimited reserve for this resource. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bHasInfiniteReserve{ false };

	/** True when bHasResource is true and CurrentResource is effectively zero. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bIsEmpty{ false };

	/** True while an energy/overheat weapon is locked out due to overheating. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bIsOverheated{ false };

	UPROPERTY(EditDefaultsOnly, Category = "Equipment|UI|Resource", meta = (Categories = "Equipment.Interaction.Reload"))
	TMap<FGameplayTag, FText> ReloadPrompts;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FEquipmentReloadEntryKey ReloadEntry;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	EEquipmentReloadStageCompletionMode CompletionMode{ EEquipmentReloadStageCompletionMode::Timed };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FGameplayTag InteractionTag;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FGameplayTag FinishLoopTag;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bTimeSatisfied{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bInteractionSatisfied{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bHasReloadTimer{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bWaitingForReloadInteraction{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bCanSubmitReloadInteraction{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bCanFinishReloadLoop{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bReloadInteractionPending{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bReloadDurationIsIndeterminate{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	int32 GateRevision{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bEntryConfirmed{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float TotalReloadDuration{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float RemainingReloadDuration{};

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FText ReloadPrompt;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FText FinishPrompt;

	/** Reload is active on the selected pool. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bIsReloading{ false };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bHasSavedReloadProgress{ false };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bReloadBlocksTrigger{ false };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	FGameplayTag ActiveReloadStageTag;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	int32 CompletedReloadStageCount{ 0 };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	int32 CompletedLoopIterations{ 0 };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	int32 TotalReloadStages{ 0 };

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	float ReloadStageProgress{ 0.0f };

	/** True when the bound item can currently perform a manual reload. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Resource")
	bool bCanReload{ false };

	/** Active trigger mode index on FEquipmentComponent_TriggerMode (INDEX_NONE if absent). */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Trigger")
	int32 TriggerModeIndex{ INDEX_NONE };

	/** Localized display name of the active trigger mode. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Trigger")
	FText TriggerModeName;

	/** Normalized progress in [0..1] for charge/spool trigger modes. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Equipment|UI|Trigger")
	float TriggerChargeProgress{ 0.0f };

private:
	friend class FEquipmentHUDSource;
	TSharedPtr<FEquipmentHUDSource> Source;
	FEquipmentReticleStyle ReticleStyle;

	void RefreshMetadataFields();
	void RefreshResourceFields();
	void RefreshTriggerModeFields();
};

#undef UE_API
