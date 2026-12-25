#pragma once

#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Containers/Array.h"
#include "Engine/DataAsset.h"
#include "UObject/NameTypes.h"
#include "UObject/PrimaryAssetId.h"

#include "EquipmentSkinDefinition.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class FDataValidationContext;

USTRUCT(BlueprintType)
struct FEquipmentSkinPart
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Skin")
	FPrimaryAssetId PartDefinition;

	UPROPERTY(EditDefaultsOnly, Category = "Skin")
	FEquipmentPartMesh Replacement;

	/** Sockets used by child mounts and gameplay muzzle providers. */
	UPROPERTY(EditDefaultsOnly, Category = "Skin")
	TArray<FName> RequiredSockets;
};

UCLASS(BlueprintType)
class UE_API UEquipmentSkinDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	[[nodiscard]] virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(TEXT("EquipmentSkin"), GetFName()); }
	UPROPERTY(EditDefaultsOnly, Category = "Skin")
	TArray<FEquipmentSkinPart> Parts;
#if WITH_EDITOR
	[[nodiscard]] virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};

#undef UE_API
