#pragma once

#include "EquipmentActorInterface.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"

#include "EquipmentActorTestTypes.generated.h"

/** Test equipment actor implementing IEquipmentActorInterface to count lifecycle and event callbacks. */
UCLASS(NotBlueprintable, Transient, Hidden)
class ATestEquipmentVisualActor : public AActor, public IEquipmentActorInterface
{
	GENERATED_BODY()

public:
	int32 SlottedCount{ 0 };
	int32 UnslottedCount{ 0 };
	int32 EquipBeginCount{ 0 };
	int32 EquippedCount{ 0 };
	int32 UnequipBeginCount{ 0 };
	int32 UnequippedCount{ 0 };
	int32 EventCount{ 0 };
	bool bLastInstant{ false };
	FGameplayTag LastEventTag;
	FEquipmentActorPresentation LastPresentation;
	bool bReceivedInstigator{};

	virtual void OnEquipmentSlotted_Implementation(const FEquipmentActorPresentation& Presentation) override
	{
		++SlottedCount;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentUnslotted_Implementation(const FEquipmentActorPresentation& Presentation) override
	{
		++UnslottedCount;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentEquipBegin_Implementation(const FEquipmentActorPresentation& Presentation, const bool bInstant) override
	{
		++EquipBeginCount;
		bLastInstant = bInstant;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentEquipped_Implementation(const FEquipmentActorPresentation& Presentation, const bool bInstant) override
	{
		++EquippedCount;
		bLastInstant = bInstant;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentUnequipBegin_Implementation(const FEquipmentActorPresentation& Presentation, const bool bInstant) override
	{
		++UnequipBeginCount;
		bLastInstant = bInstant;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentUnequipped_Implementation(const FEquipmentActorPresentation& Presentation, const bool bInstant) override
	{
		++UnequippedCount;
		bLastInstant = bInstant;
		LastPresentation = Presentation;
	}

	virtual void OnEquipmentEvent_Implementation(const FEquipmentActorPresentation& Presentation, const FEquipmentEvent& Event) override
	{
		++EventCount;
		LastEventTag = Event.EventTag;
		bReceivedInstigator |= Event.Instigator.IsValid();
		LastPresentation = Presentation;
	}
};

/** Negative test actor class that does NOT implement UEquipmentActorInterface. */
UCLASS(NotBlueprintable, Transient, Hidden)
class ATestNonInterfaceEquipmentActor : public AActor
{
	GENERATED_BODY()
};
