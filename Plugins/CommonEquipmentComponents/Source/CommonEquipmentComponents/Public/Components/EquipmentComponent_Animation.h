#pragma once

#include "Engine/EngineTypes.h"
#include "EquipmentComponent.h"
#include "EquipmentReloadTypes.h"
#include "Containers/Map.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentComponent_Animation.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UAnimInstance;
class UAnimMontage;
class UEquipmentAnimLayerSubsystem;

USTRUCT(BlueprintType)
struct FEquipmentReloadStageAnimation
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	TObjectPtr<UAnimMontage> Montage{ nullptr };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	FName SectionName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	float BlendOutOverride{ -1.0f };
};

/** Local-only runtime tracking linked anim layer class and active transition montage. */
USTRUCT()
struct FComponentLocalState_Animation : public FEquipmentComponentState
{
	GENERATED_BODY()

private:
	friend class UEquipmentGlobalSystem_Animation;

	TWeakObjectPtr<UEquipmentAnimLayerSubsystem> LayerRegistry;
	TObjectKey<UAnimInstance> LayerOwner;
	TSubclassOf<UAnimInstance> LinkedLayerClass;
	TWeakObjectPtr<UAnimInstance> MontageOwner;
	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	int32 MontageInstanceId{ INDEX_NONE };
	TWeakObjectPtr<UAnimInstance> ReloadOwner;
	TWeakObjectPtr<UAnimMontage> ReloadMontage;
	int32 ReloadPlayback{ INDEX_NONE };
	int32 ReloadIndex{ INDEX_NONE };
	FEquipmentReloadHandle ReloadRun;
	FGameplayTag ReloadStage;
	int32 ReloadIteration{};
	float ReloadBlend{};
	FGameplayTag WieldingPoint;
	bool bWielded{};
};

/**
 * Links point-specific Anim Layer classes on equip and plays duration-scaled equip/unequip montages.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Equipment Animation"))
struct FEquipmentComponent_Animation : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_Animation)

	EQUIPMENT_COMPONENT_STATES(void, FComponentLocalState_Animation)

	/** Default anim layer linked when no entry in AnimLayersByWieldingPoint matches ActiveWieldingPoint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSubclassOf<UAnimInstance> DefaultAnimLayerClass;

	/** Optional wielding-point-specific anim layer classes (e.g. Left vs Right hand stances). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation", meta = (Categories = "Equipment.WieldingPoint"))
	TMap<FGameplayTag, TSubclassOf<UAnimInstance>> AnimLayersByWieldingPoint;

	/** Optional montage played on OnEquipBegin (skipped when Synthesized or SkipTransition is set). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> EquipMontage{ nullptr };

	/** Optional montage played on OnUnequipBegin (skipped when Synthesized or SkipTransition is set). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> UnequipMontage{ nullptr };

	/** Blend-out time used when stopping an active transition montage on rollback or unslot. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "1.0", Units = "s"))
	float MontageBlendOutOnStop{ 0.15f };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation|Reload", meta = (Categories = "Equipment.ReloadStage"))
	TMap<FGameplayTag, FEquipmentReloadStageAnimation> ReloadStageAnimations;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation|Reload", meta = (Categories = "Equipment.ReloadStage"))
	TMap<FGameplayTag, FEquipmentReloadStageAnimation> EmptyReloadStageAnimations;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation|Reload", meta = (Categories = "Equipment.Resource"))
	FGameplayTag ReloadResourceIdFilter;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation|Reload")
	float MinReloadStageDurationForPlayRate{ 0.01f };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation|Reload")
	float MaxReloadAnimPlayRate{ 10.0f };

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

	/** Resolves the anim layer class for WieldingPoint, falling back to DefaultAnimLayerClass. */
	[[nodiscard]] UE_API TSubclassOf<UAnimInstance> ResolveAnimLayerForPoint(FGameplayTag WieldingPoint) const;

};

#undef UE_API
