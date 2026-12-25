#pragma once

#include "EquipmentGlobalSystem.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentGlobalSystem_Recoil.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

struct FComponentLocalState_Recoil;

/** The executing local player receives one camera kick from the partition's effective profile. */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_Recoil : public UEquipmentGlobalSystem, public IEquipmentShotReaction
{
	GENERATED_BODY()

private:
	static void ClearCamera(FComponentLocalState_Recoil& State);
	static void Deactivate(const FEquipmentGlobalContext& Context);

public:
	[[nodiscard]] virtual const IEquipmentShotReaction* AsShotReaction() const override { return this; }
	UE_API virtual void OnShotExecuted(UEquipmentInstance& Host, double Now) const override;
#if WITH_EDITOR
	UE_API virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const override;
#endif
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
};

#undef UE_API
