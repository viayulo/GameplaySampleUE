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
#include "UObject/SoftObjectPtr.h"

#include "AssetDefinition_ProjectileConfigAsset.generated.h"

class FFeedbackContext;
class UClass;
class UObject;
struct FAssetData;

UCLASS()
class UAssetDefinition_ProjectileConfigAsset : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;
	[[nodiscard]] virtual FLinearColor GetAssetColor() const override;
	[[nodiscard]] virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
};

UCLASS()
class UProjectileConfigAssetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UProjectileConfigAssetFactory();

	[[nodiscard]] virtual FString GetDefaultNewAssetName() const override;
	[[nodiscard]] virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};
