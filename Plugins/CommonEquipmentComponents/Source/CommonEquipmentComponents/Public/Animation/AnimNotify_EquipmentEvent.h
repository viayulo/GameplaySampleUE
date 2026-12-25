#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "GameplayTagContainer.h"

#include "AnimNotify_EquipmentEvent.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

/**
 * AnimNotify that broadcasts a local FEquipmentEvent (such as an attach-timing tag)
 * onto the owning pawn's active equipment instances.
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Equipment Event"))
class UAnimNotify_EquipmentEvent : public UAnimNotify
{
	GENERATED_BODY()

public:
	/** Local equipment bus only. To commit a GAS reload, use Send Gameplay Event to Actor on the ASC owner or avatar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment", meta = (Categories = "Equipment.Event"))
	FGameplayTag EventTag;

	/** Optional wielding point filter; if unset, broadcasts to all Equipping/Equipped/Unequipping instances. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag TargetWieldingPoint;

	UE_API virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	[[nodiscard]] UE_API virtual FString GetNotifyName_Implementation() const override;
};

#undef UE_API
