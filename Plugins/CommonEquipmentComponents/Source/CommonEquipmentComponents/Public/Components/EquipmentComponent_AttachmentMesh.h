#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "EquipmentComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameplayTagContainer.h"
#include "Math/Transform.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentComponent_AttachmentMesh.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UAnimInstance;
class UMeshComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class UStaticMesh;
class UEquipmentInstance;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EEquipmentMeshHost : uint8
{
	EquipmentActor,
	PawnAttachTarget
};

UENUM(BlueprintType)
enum class EEquipmentMeshMode : uint8
{
	StaticOrSocket,
	LeaderPoseFromParent,
	StandaloneAnimClass
};

USTRUCT(BlueprintType)
struct FEquipmentPartMesh
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	TSoftObjectPtr<UStaticMesh> StaticMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	EEquipmentMeshMode Mode{ EEquipmentMeshMode::StaticOrSocket };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	TSoftClassPtr<UAnimInstance> AnimClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	TArray<FName> HideParentBones;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	TArray<FName> PaintableMaterialSlotNames;
};

USTRUCT()
struct FComponentLocalState_AttachmentMesh : public FEquipmentComponentState
{
	GENERATED_BODY()

	/** No receiver subscription, load or mesh has been started on this peer. */
	[[nodiscard]] bool IsUninitialized() const
	{
		return Generation == 0 && !Root.IsValid() && !ActorHandle.IsValid() && !AppearanceHandle.IsValid() && !Stream && !Mesh;
	}

private:
	TArray<FEquipmentAttachTargetHandle> ProvidedHandles;
	TWeakObjectPtr<USceneComponent> ProviderComponent;
	friend class UEquipmentGlobalSystem_AttachmentMesh;
	friend struct FEquipmentMeshBinding;

	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> Mesh{ nullptr };

	TWeakObjectPtr<USkeletalMeshComponent> HiddenParent;
	TWeakObjectPtr<UEquipmentInstance> Root;
	TArray<FName> HiddenBones;
	bool bFollowsParentPose{};
	TSharedPtr<FStreamableHandle> Stream;
	FDelegateHandle ActorHandle;
	FDelegateHandle TargetsHandle;
	FDelegateHandle AppearanceHandle;
	uint32 Generation{};
};

USTRUCT(BlueprintType, meta = (DisplayName = "Attachment Mesh"))
struct FEquipmentComponent_AttachmentMesh : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_SINGLETON_COMPONENT(FEquipmentComponent_AttachmentMesh)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attach")
	TArray<FEquipmentProvidedAttachTarget> ProvidedTargets;

	EQUIPMENT_COMPONENT_STATES(void, FComponentLocalState_AttachmentMesh)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	FEquipmentPartMesh Mesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	EEquipmentMeshHost Host{ EEquipmentMeshHost::EquipmentActor };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh", meta = (EditCondition = "Host == EEquipmentMeshHost::PawnAttachTarget"))
	FGameplayTag PawnAttachPoint;

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh")
	FTransform RelativeOffset{ FTransform::Identity };
};

#undef UE_API
