#pragma once

#include "EquipmentComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"

#include "EquipmentComponent_EquipmentActor.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class AActor;

/** Controls when an equipment actor moves from its holster attach target to its wielding point. */
UENUM(BlueprintType)
enum class EEquipmentAttachTiming : uint8
{
	/** Attach to the wielding point as soon as OnEquipBegin fires. */
	OnEquipBegin,
	/** Remain holstered during Equipping and attach when OnEquipped fires. */
	OnEquipped,
	/** Wait for AttachEventTag on the instance event bus (or OnEquipped fallback). */
	OnEventTag
};

/** Replicated state storing the server-spawned visual/equipment actor reference. */
USTRUCT(BlueprintType)
struct FComponentState_EquipmentActor : public FEquipmentComponentState
{
	GENERATED_BODY()

private:
	friend class UEquipmentGlobalSystem_EquipmentActor;
	friend class FCommonEquipmentActorInterfaceSpec;
	friend class FEquipmentMeshSwapTest;

	UPROPERTY()
	TObjectPtr<AActor> SpawnedActor{ nullptr };
};

/** Local state tracking receiver activation and the desired attach target. */
USTRUCT()
struct FComponentLocalState_EquipmentActor : public FEquipmentComponentState
{
	GENERATED_BODY()

private:
	TArray<FEquipmentAttachTargetHandle> ProvidedHandles;
	TWeakObjectPtr<USceneComponent> ProviderComponent;
	friend class UEquipmentGlobalSystem_EquipmentActor;

	bool bSlotted{};
	TWeakObjectPtr<AActor> BoundVisualActor;
	bool bWantsWieldingPoint{ false };
	FGameplayTag ActiveWieldingPoint;
};

/**
 * Spawns a replicated visual AActor when slotted and attaches it locally on all machines
 * using UEquipmentManagerComponent's attach target registry.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Actor"))
struct FEquipmentComponent_EquipmentActor : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_EquipmentActor)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	TArray<FEquipmentProvidedAttachTarget> ProvidedTargets;

	EQUIPMENT_COMPONENT_STATES(FComponentState_EquipmentActor, FComponentLocalState_EquipmentActor)

	/** Replicated actor class spawned on authority when slotted (must implement UEquipmentActorInterface). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor", meta = (MustImplement = "/Script/GameplayModularEquipment.EquipmentActorInterface"))
	TSubclassOf<AActor> ActorClass;

	/** Optional attach target point override used when wielding instead of the active wielding point. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor", meta = (Categories = "Equipment.WieldingPoint,Equipment.HolsterPoint"))
	FGameplayTag AttachPointOverride;

	/** Local relative offset applied after snapping to the resolved attach target/socket. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	FTransform AttachOffset{ FTransform::Identity };

	/** Controls when the actor moves from holster to wielding point during equip transitions. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	EEquipmentAttachTiming AttachTiming{ EEquipmentAttachTiming::OnEquipBegin };

	/** Event bus tag that triggers attachment when AttachTiming == OnEventTag. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor", meta = (EditCondition = "AttachTiming == EEquipmentAttachTiming::OnEventTag", Categories = "Equipment.Event"))
	FGameplayTag AttachEventTag;

	/** If true, hides the actor locally while no valid attach target point resolves. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	bool bHideWhenUnattached{ true };

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

};

#undef UE_API
