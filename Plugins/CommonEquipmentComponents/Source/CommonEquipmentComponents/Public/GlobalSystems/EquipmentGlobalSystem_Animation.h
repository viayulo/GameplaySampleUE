#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_Animation.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UAnimMontage;
class USkeletalMeshComponent;

/**
 * Cosmetic global system running on all machines to link/unlink Anim Layers and play
 * duration-scaled equip/unequip montages respecting Synthesized, SkipTransition, and Rollback flags.
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_Animation : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;

	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;

	UE_API virtual void OnEquipmentEvent(const FEquipmentGlobalContext& Context, FConstStructView ComponentData, const FEquipmentEvent& Event) const override;

private:
	static void StopReload(struct FComponentLocalState_Animation& Local);
	[[nodiscard]] static USkeletalMeshComponent* ResolveTargetMesh(const FEquipmentGlobalContext& Context);
	static void PlayTransitionMontage(
		const FEquipmentGlobalContext& Context,
		const struct FEquipmentComponent_Animation& Comp,
		struct FComponentLocalState_Animation& LocalState,
		USkeletalMeshComponent* MeshComp,
		UAnimMontage* Montage);
	static void StopActiveMontage(const struct FEquipmentComponent_Animation& Comp, struct FComponentLocalState_Animation& LocalState);
	static void UnlinkActiveLayer(struct FComponentLocalState_Animation& LocalState);
};

#undef UE_API
