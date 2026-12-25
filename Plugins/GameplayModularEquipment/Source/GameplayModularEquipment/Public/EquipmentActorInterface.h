#pragma once

#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"

#include "EquipmentActorInterface.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/** Value snapshot for cosmetic callbacks. The serial identifies a live item within its manager. */
USTRUCT(BlueprintType)
struct FEquipmentActorPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Actor")
	int32 InstanceSerialId{};

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Actor")
	FGameplayTag SlotTag;

	/** Empty when no wielding point applies. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Actor")
	FGameplayTag ActiveWieldingPoint;
};

/**
 * Cosmetic/reactive interface implemented by spawned equipment actors (C++ or Blueprint)
 * to drive artist-authored VFX, SFX, material parameters, and mesh animations across
 * equipment lifecycle transitions and events. Keep gameplay authority logic in Global systems.
 */
UINTERFACE(MinimalAPI, BlueprintType)
class UEquipmentActorInterface : public UInterface
{
	GENERATED_BODY()
};

class IEquipmentActorInterface
{
	GENERATED_BODY()

public:
	/** Called locally after the equipment actor is attached/bound for a slotted instance. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentSlotted(const FEquipmentActorPresentation& Presentation);
	virtual void OnEquipmentSlotted_Implementation(const FEquipmentActorPresentation& Presentation) {}

	/** Called locally right before the equipment actor is detached/destroyed on unslot. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentUnslotted(const FEquipmentActorPresentation& Presentation);
	virtual void OnEquipmentUnslotted_Implementation(const FEquipmentActorPresentation& Presentation) {}

	/** Called when the equipment begins transitioning from holstered to wielded (bInstant snaps visuals without animation). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentEquipBegin(const FEquipmentActorPresentation& Presentation, bool bInstant);
	virtual void OnEquipmentEquipBegin_Implementation(const FEquipmentActorPresentation& Presentation, bool bInstant) {}

	/** Called when the equipment finishes equipping and reaches the Equipped state. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentEquipped(const FEquipmentActorPresentation& Presentation, bool bInstant);
	virtual void OnEquipmentEquipped_Implementation(const FEquipmentActorPresentation& Presentation, bool bInstant) {}

	/** Called when the equipment begins transitioning from wielded back to holstered. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentUnequipBegin(const FEquipmentActorPresentation& Presentation, bool bInstant);
	virtual void OnEquipmentUnequipBegin_Implementation(const FEquipmentActorPresentation& Presentation, bool bInstant) {}

	/** Called when the equipment finishes unequipping and returns to the Slotted/holstered state. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentUnequipped(const FEquipmentActorPresentation& Presentation, bool bInstant);
	virtual void OnEquipmentUnequipped_Implementation(const FEquipmentActorPresentation& Presentation, bool bInstant) {}

	/** Called when a local equipment event (such as Fire, Spool, Charge, or Reload) is broadcast. Keep live equipment references out of presentation payloads. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|Actor")
	UE_API void OnEquipmentEvent(const FEquipmentActorPresentation& Presentation, const FEquipmentEvent& Event);
	virtual void OnEquipmentEvent_Implementation(const FEquipmentActorPresentation& Presentation, const FEquipmentEvent& Event) {}
};

#undef UE_API
