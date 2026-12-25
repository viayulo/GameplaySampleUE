#include "EquipmentCosmeticSmokeCommandlet.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "Editor.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerTypes.h"
#include "EquipmentCamoDefinition.h"
#include "EquipmentSkinDefinition.h"
#include "Logging/LogMacros.h"
#include "Logging/StructuredLog.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogEquipmentCookTest, Log, All);

int32 UEquipmentCosmeticSmokeCommandlet::Main(const FString& Params)
{
	FString Mode;
	FString Key;
	FString RegistryFile;
	FGuid Id;
	if (!FParse::Value(*Params, TEXT("Key="), Key) || !FGuid::ParseExact(Key, EGuidFormats::Digits, Id)
		|| !Id.IsValid() || !FParse::Value(*Params, TEXT("Mode="), Mode)) return 1;
	const FString Folder{ TEXT("/Game/EquipmentSmoke_") + Id.ToString(EGuidFormats::Digits) };
	const bool bVerify{ Mode == TEXT("Verify") };
	FAssetRegistryState Cooked;
	if (bVerify && (!FParse::Value(*Params, TEXT("Registry="), RegistryFile)
		|| !FAssetRegistryState::LoadFromDisk(*RegistryFile, FAssetRegistryLoadOptions{}, Cooked)))
	{
		UE_LOGFMT(LogEquipmentCookTest, Error, "Could not read cooked registry {File}", RegistryFile);
		return 1;
	}
	auto& Assets{ UAssetManager::Get() };
	for (auto* Class : { UEquipmentSkinDefinition::StaticClass(), UEquipmentCamoDefinition::StaticClass() })
	{
		const FName Type{ Class == UEquipmentSkinDefinition::StaticClass() ? TEXT("EquipmentSkin") : TEXT("EquipmentCamo") };
		const FString Name{ Type.ToString() + TEXT("_") + Id.ToString(EGuidFormats::Digits) };
		const FString PackageName{ Folder / Name };
		const FSoftObjectPath ObjectPath{ PackageName + TEXT(".") + Name };
		const FPrimaryAssetId Expected{ Type, FName(*Name) };
		UE_LOGFMT(LogEquipmentCookTest, Display, "{Mode} {Package}", Mode, PackageName);
		if (Mode == TEXT("Preview") || Mode == TEXT("Prepare"))
		{
			if (FPackageName::DoesPackageExist(PackageName)) return 1;
			if (Mode == TEXT("Preview")) continue;
			auto* Package{ CreatePackage(*PackageName) };
			auto* Fixture{ NewObject<UObject>(Package, Class, FName(*Name), RF_Public | RF_Standalone) };
			FAssetRegistryModule::AssetCreated(Fixture);
			const FString File{ FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()) };
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			if (!UPackage::SavePackage(Package, Fixture, *File, Args)) return 1;
		}
		else if (bVerify)
		{
			const FPrimaryAssetTypeInfo Info{ Type, Class, false, false };
			Assets.ScanPathsForPrimaryAssets(Type, { Folder }, &Info);
			const auto* Data{ Cooked.GetAssetByObjectPath(ObjectPath) };
			const auto Path{ Assets.GetPrimaryAssetPath(Expected) };
			if (Path != ObjectPath || !Path.TryLoad() || !Data || Data->AssetClassPath != Class->GetClassPathName()
				|| Assets.GetPrimaryAssetIdForData(*Data) != Expected)
			{
				UE_LOGFMT(LogEquipmentCookTest, Error, "Failed primary asset lookup for {Id}, resolved path {Path}, cooked record present {Present}",
					Expected.ToString(), Path.ToString(), Data != nullptr);
				return 1;
			}
			UE_LOGFMT(LogEquipmentCookTest, Display, "Resolved cooked primary asset {Id}", Expected.ToString());
		}
		else if (Mode == TEXT("Cleanup"))
		{
			if (!FPackageName::DoesPackageExist(PackageName)) continue;
			auto* Fixture{ ObjectPath.TryLoad() };
			auto* EditorAssets{ GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr };
			if (!EditorAssets || !Fixture || Fixture->GetClass() != Class || Fixture->GetPrimaryAssetId() != Expected
				|| Fixture->GetPathName() != ObjectPath.ToString() || !EditorAssets->DeleteLoadedAsset(Fixture)) return 1;
		}
		else return 1;
	}
	return 0;
}
