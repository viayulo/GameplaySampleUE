#pragma once

#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "StructUtils/StructView.h"
#include "UObject/NameTypes.h"

#include "EquipmentGlobalSystem_AttachmentMesh.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentInstance;

UCLASS(MinimalAPI, Hidden)
class UEquipmentGlobalSystem_AttachmentMesh : public UEquipmentGlobalSystem, public IEquipmentSocketProvider
{
	GENERATED_BODY()
	friend struct FEquipmentMeshBinding;
public:
	[[nodiscard]] virtual const IEquipmentSocketProvider* AsSocketProvider() const override { return this; }

	[[nodiscard]] virtual const UScriptStruct* GetTargetComponentType() const override;
	virtual void OnParentAttachmentChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	static UE_API void Refresh(UEquipmentInstance& Node);
	/** Returns a world-space value without exposing the live part or its owning actor. */
	[[nodiscard]] UE_API virtual FTransform GetRelativeOffset(FConstStructView Config) const override;
	[[nodiscard]] UE_API virtual bool TryGetSocketLocation(const UEquipmentInstance& Node, FName Socket, FVector& OutLocation) const override;
};

#undef UE_API
