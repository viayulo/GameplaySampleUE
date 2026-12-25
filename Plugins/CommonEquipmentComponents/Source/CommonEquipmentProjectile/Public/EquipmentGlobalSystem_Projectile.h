#pragma once

#include "EquipmentComponent_Projectile.h"
#include "EquipmentGlobalSystem.h"
#include "StructUtils/StructView.h"

#include "EquipmentGlobalSystem_Projectile.generated.h"

#define UE_API COMMONEQUIPMENTPROJECTILE_API

class UProjectileCoreTrait;
class FDataValidationContext;

UCLASS(MinimalAPI)
class UEquipmentGlobalSystem_Projectile : public UEquipmentGlobalSystem, public IEquipmentTraceParamProvider
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual const IEquipmentTraceParamProvider* AsTraceParamProvider() const override { return this; }

	[[nodiscard]] static UE_API const UProjectileCoreTrait* GetValidatedCore(const FEquipmentComponent_Projectile& Component);
#if WITH_EDITOR
	UE_API virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const override;
#endif
	[[nodiscard]] virtual const UScriptStruct* GetTargetComponentType() const override { return FEquipmentComponent_Projectile::StaticStruct(); }
	[[nodiscard]] UE_API virtual bool QueryProjectileTraceParams(FConstStructView Data, FEquipmentProjectileTraceParams& Out) const override;
	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
};

#undef UE_API
