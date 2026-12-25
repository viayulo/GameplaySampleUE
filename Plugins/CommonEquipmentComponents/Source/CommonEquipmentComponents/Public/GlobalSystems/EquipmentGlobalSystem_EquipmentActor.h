#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_EquipmentActor.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentManagerComponent;

/**
 * Stateless global system handling authority actor spawning/destruction and local deterministic attachment
 * from Effective State on every machine (without relying on UE AttachmentReplication).
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_EquipmentActor : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;

	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnReplicatedStateChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnEquipmentEvent(const FEquipmentGlobalContext& Context, FConstStructView ComponentData, const FEquipmentEvent& Event) const override;
	[[nodiscard]] UE_API virtual AActor* GetVisualActor(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;

private:
	friend class UEquipmentHandInteractionComponent;
	static void RefreshWieldedAttachment(UEquipmentInstance& Instance);
	static void ReleaseTargets(UEquipmentInstance& Instance, int32 Index, struct FComponentLocalState_EquipmentActor& Local);
	static void ApplyAttachment(
		UEquipmentInstance& Instance,
		UEquipmentManagerComponent* Manager,
		int32 ComponentIndex,
		const struct FEquipmentComponent_EquipmentActor& Comp);

	[[nodiscard]] static bool ShouldDispatchVisualHooks(const UEquipmentInstance& Instance);
	[[nodiscard]] static AActor* ResolveInterfaceActor(const UEquipmentInstance& Instance, int32 ComponentIndex);
	static void BindVisualActorIfNeeded(
		UEquipmentInstance& Instance,
		const UEquipmentManagerComponent* Manager,
		int32 ComponentIndex,
		bool bReplayCurrentActivation);
};

#undef UE_API
