#include "AssetDefinition_ProjectileConfigAsset.h"

#include "AssetDefinition.h"
#include "ProjectileConfigAsset.h"
#include "ProjectileCoreTrait.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_ProjectileConfigAsset)

#define LOCTEXT_NAMESPACE "AssetDefinition_ProjectileConfigAsset"

TSoftClassPtr<UObject> UAssetDefinition_ProjectileConfigAsset::GetAssetClass() const
{
	return UProjectileConfigAsset::StaticClass();
}

FText UAssetDefinition_ProjectileConfigAsset::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "Projectile Config");
}

FText UAssetDefinition_ProjectileConfigAsset::GetAssetDescription(const FAssetData& AssetData) const
{
	return LOCTEXT("Description", "Set speed, lifetime and collision. Add traits for ricochet, homing and other behaviors.");
}

FLinearColor UAssetDefinition_ProjectileConfigAsset::GetAssetColor() const
{
	return FColor{ 255, 113, 67 };
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_ProjectileConfigAsset::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[]{
		{ EAssetCategoryPaths::Gameplay, LOCTEXT("Projectile", "Projectile"), ECategoryMenuType::Section }
	};
	return Categories;
}

UProjectileConfigAssetFactory::UProjectileConfigAssetFactory()
{
	SupportedClass = UProjectileConfigAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

FString UProjectileConfigAssetFactory::GetDefaultNewAssetName() const
{
	return TEXT("P_New");
}

UObject* UProjectileConfigAssetFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName,
	EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UProjectileConfigAsset* const Asset{ NewObject<UProjectileConfigAsset>(InParent, InClass, InName, Flags) };
	Asset->AddTrait(UProjectileCoreTrait::StaticClass());
	return Asset;
}

#undef LOCTEXT_NAMESPACE
