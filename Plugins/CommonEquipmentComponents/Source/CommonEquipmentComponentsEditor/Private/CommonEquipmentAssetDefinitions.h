#pragma once

#include "EquipmentDataAssetEditor.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPtr.h"

#include "CommonEquipmentAssetDefinitions.generated.h"

struct FAssetData;

UCLASS()
class UAssetDefinition_EquipmentInputConfig : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentInputConfigFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentInputConfigFactory();
};

UCLASS()
class UAssetDefinition_EquipmentRecoilProfile : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentRecoilProfileFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentRecoilProfileFactory();
};

UCLASS()
class UAssetDefinition_EquipmentSpreadProfile : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentSpreadProfileFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentSpreadProfileFactory();
};

UCLASS()
class UAssetDefinition_EquipmentSkinDefinition : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentSkinDefinitionFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentSkinDefinitionFactory();
};

UCLASS()
class UAssetDefinition_EquipmentCamoDefinition : public UAssetDefinition_EquipmentDataAsset
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	[[nodiscard]] virtual FText GetAssetDisplayName() const override;
	[[nodiscard]] virtual FText GetAssetDescription(const FAssetData& AssetData) const override;

protected:
	[[nodiscard]] virtual const FEquipmentAssetSection& GetAssetSection() const override;
};

UCLASS()
class UEquipmentCamoDefinitionFactory : public UEquipmentDataAssetFactory
{
	GENERATED_BODY()

public:
	UEquipmentCamoDefinitionFactory();
};
