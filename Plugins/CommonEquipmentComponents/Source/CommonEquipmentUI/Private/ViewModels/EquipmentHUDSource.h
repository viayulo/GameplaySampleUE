#pragma once

#include "Delegates/IDelegateInstance.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Internationalization/Text.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

class UEquipmentHUDViewModel;
class UEquipmentInstance;
class UEquipmentManagerComponent;
class UTexture2D;

/** Private local player integration. Only independent snapshots cross into the view model. */
class FEquipmentHUDSource final : public TSharedFromThis<FEquipmentHUDSource>
{
public:
	struct FIdentity
	{
		FText DisplayName;
		FText Description;
		FText Manufacturer;
		TSoftObjectPtr<UTexture2D> Icon;
		FGameplayTagContainer Tags;
		FEquipmentReticleStyle Style;
	};

	struct FSlot
	{
		FGameplayTag Slot;
		FGameplayTag Point;
		EEquipmentSlotActivation Activation{ EEquipmentSlotActivation::Empty };
		FGameplayTagContainer Occupied;
		int32 Count{};
	};

	struct FTrigger
	{
		int32 Index{ INDEX_NONE };
		FText Name;
		float Progress{};
	};

	struct FReticle
	{
		float SpreadAngle{};
		float NormalizedSpread{};
		int32 ShotSequence{};
		bool bObstructed{};
		bool bProjected{};
		FVector2D Offset{ FVector2D::ZeroVector };
		FEquipmentReticleFeedback Feedback;
	};

	void Bind(UEquipmentHUDViewModel& ViewModel, UEquipmentInstance& Source, FGameplayTag Resource);
	void Unbind();
	[[nodiscard]] FIdentity ReadIdentity();
	[[nodiscard]] FSlot ReadSlot() const;
	[[nodiscard]] FTrigger ReadTrigger() const;
	[[nodiscard]] FReticle ReadReticle(const FEquipmentReticleStyle& Style) const;
	[[nodiscard]] bool ReadResource(FEquipmentResourceQuery& Out);
	[[nodiscard]] bool ShouldShowPrompt() const;
	[[nodiscard]] bool NeedsContinuousRefresh(float Progress) const;
	[[nodiscard]] float GetShotPulse(float Duration) const;

private:
	void RefreshActiveModule();
	void HandleShotFired(UEquipmentInstance& Instance);
	void SetHitChannel(FGameplayTag Channel);
	void HandleConfirmedHit(bool bCritical);
	[[nodiscard]] float GetPulse(double Start, float Duration) const;
	void HandleEquipmentEvent(UEquipmentInstance& Instance, const FEquipmentEvent& Event);
	void HandleReplicatedStateChanged(UEquipmentInstance& Instance, int32 ComponentIndex);
	void HandleResourceStateChanged(UEquipmentInstance& Instance, int32 ComponentIndex);
	void HandleReserveChanged(FGameplayTag ChangedTag);
	void HandleTriggerModeChanged(UEquipmentInstance& Instance, int32 ComponentIndex, int32 NewModeIndex);
	void RefreshResource();

	TWeakObjectPtr<UEquipmentHUDViewModel> View;
	TWeakObjectPtr<UEquipmentInstance> BoundRoot;
	TWeakObjectPtr<UEquipmentInstance> BoundInstance;
	TWeakObjectPtr<UEquipmentManagerComponent> BoundManager;
	FGameplayTag RootResourceId;
	FGameplayTag ResourceIdTag;
	FGameplayTag ReserveResourceTag;
	FGameplayTag ResolvedResourceIdTag;
	int32 ResolvedResourceIndex{ INDEX_NONE };
	bool bResourceNeedsRefresh{};
	double LastShotTime{ -1.0 };
	double LastHitTime{ -1.0 };
	bool bLastHitCritical{};
	FGameplayTag HitChannel;
	TUniquePtr<FEquipmentHitSubscription> HitSubscription;
	FDelegateHandle ModuleHandle;
	FDelegateHandle TreeHandle;
	FDelegateHandle ShotHandle;
	FDelegateHandle InstanceEventHandle;
	FDelegateHandle ReplicatedStateHandle;
	FDelegateHandle ResourceStateHandle;
	FDelegateHandle ReloadInputHandle;
	FDelegateHandle ReserveChangedHandle;
	FDelegateHandle TriggerModeChangedHandle;
};
