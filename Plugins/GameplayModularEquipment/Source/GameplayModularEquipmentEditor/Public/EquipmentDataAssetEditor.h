#pragma once

#include "AssetDefinitionDefault.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Factories/Factory.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"
#include "Misc/AssetCategoryPath.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentDataAssetEditor.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTEDITOR_API

class FFeedbackContext;
class UClass;
class UObject;

/** A Content Browser heading and the asset type color shared by its entries. */
struct FEquipmentAssetSection
{
	UE_API FEquipmentAssetSection(const FText& Label, FColor InColor);

	FAssetCategoryPath Path;
	FLinearColor Color;
};

/** Common Content Browser appearance for equipment assets across editor modules. */
UCLASS(Abstract, MinimalAPI)
class UAssetDefinition_EquipmentDataAsset : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual FLinearColor GetAssetColor() const override;
	[[nodiscard]] UE_API virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;

protected:
	/** Return a persistent section so the category view stays valid. Defaults to Core. */
	[[nodiscard]] UE_API virtual const FEquipmentAssetSection& GetAssetSection() const;
	[[nodiscard]] static UE_API const FEquipmentAssetSection& GetInputSection();
};

/** Creates a data asset directly from the Equipment menu. Subclasses set SupportedClass. */
UCLASS(Abstract, MinimalAPI)
class UEquipmentDataAssetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UE_API UEquipmentDataAssetFactory();

	[[nodiscard]] UE_API virtual FString GetDefaultNewAssetName() const override;

	[[nodiscard]] UE_API virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};

#undef UE_API
