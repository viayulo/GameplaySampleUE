#include "ProjectileEditorToolsLibrary.h"
#include "Algo/Sort.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Set.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "Factories/WorldFactory.h"
#include "GameFramework/PlayerStart.h"
#include "Logging/LogMacros.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityTraitBase.h"
#include "Misc/FeedbackContext.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_GameplayBurst.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileConfigAsset.h"
#include "ProjectileConfigValidator.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileNDCSchema.h"
#include "ProjectileFXTrait.h"
#include "ProjectileGuidanceTrait.h"
#include "ProjectileLog.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetManager.h"
#include "ProjectilePenetrationTrait.h"
#include "ProjectileRicochetTrait.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "Templates/Casts.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::MassProjectileEditor::Samples
{
	static constexpr const TCHAR* ImpactNDCPath = TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Impact");
	static constexpr const TCHAR* TrailNDCPath = TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Trail");
	static constexpr const TCHAR* BodyNDCPath = TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Body");
	static constexpr const TCHAR* SampleNiagaraSystemPath = TEXT("/GameplayMassProjectile/Samples/FX/NS_Projectile_Sample");
	static constexpr const TCHAR* TestRangeMapPath = TEXT("/GameplayMassProjectile/Samples/Maps/L_ProjectileTestRange");

	static constexpr const TCHAR* ConfigSimplePath = TEXT("/GameplayMassProjectile/Samples/Configs/P_Simple");
	static constexpr const TCHAR* ConfigBallisticPath = TEXT("/GameplayMassProjectile/Samples/Configs/P_Ballistic");
	static constexpr const TCHAR* ConfigRicochetPenPath = TEXT("/GameplayMassProjectile/Samples/Configs/P_RicochetPenetration");
	static constexpr const TCHAR* ConfigStickyExpPath = TEXT("/GameplayMassProjectile/Samples/Configs/P_StickyExplosive");
	static constexpr const TCHAR* ConfigGuidedPath = TEXT("/GameplayMassProjectile/Samples/Configs/P_GuidedMissile");
	static constexpr const TCHAR* ConfigFXShowcasePath = TEXT("/GameplayMassProjectile/Samples/Configs/P_FXShowcase");

	[[nodiscard]] static FString GetObjectNameFromPackagePath(const FString& PackagePath)
	{
		return FPackageName::GetShortName(PackagePath);
	}

	[[nodiscard]] static FString GetSoftObjectPathString(const FString& PackagePath)
	{
		const FString ShortName = GetObjectNameFromPackagePath(PackagePath);
		return FString::Printf(TEXT("%s.%s"), *PackagePath, *ShortName);
	}

	static bool SavePackageToDisk(UPackage* Package, UObject* Asset, bool bIsMap, TArray<FString>& OutReport)
	{
		if (!Package || !Asset)
		{
			OutReport.Add(TEXT("ERROR: SavePackageToDisk received null Package or Asset."));
			return false;
		}

		Package->MarkPackageDirty();
		const FString Extension = bIsMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), Extension);

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		SaveArgs.Error = GWarn;

		const bool bSaved = UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
		OutReport.Add(FString::Printf(TEXT("%s: %s (%s)"), bSaved ? TEXT("SAVED") : TEXT("ERROR_SAVE"), *Package->GetName(), *Filename));
		return bSaved;
	}

	[[nodiscard]] static UNiagaraDataChannelAsset* CreateOrUpdateNDCAsset(
		const FString& PackagePath,
		EProjectileNDCChannelKind Kind,
		bool bUseGameplayBurst,
		TArray<FString>& OutReport)
	{
		const FString AssetName = GetObjectNameFromPackagePath(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			OutReport.Add(FString::Printf(TEXT("ERROR: Failed to create package '%s'."), *PackagePath));
			return nullptr;
		}
		Package->FullyLoad();

		UNiagaraDataChannelAsset* Asset = FindObject<UNiagaraDataChannelAsset>(Package, *AssetName);
		const bool bIsNew = (Asset == nullptr);
		if (bIsNew)
		{
			Asset = NewObject<UNiagaraDataChannelAsset>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		}

		UNiagaraDataChannel* Channel = bUseGameplayBurst
			? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_GameplayBurst>(Asset, NAME_None, RF_Transactional))
			: static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Global>(Asset, NAME_None, RF_Transactional));

		FArrayProperty* ChannelVarsProp = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"));
		*ChannelVarsProp->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel) = RequiredNDCVariables(Kind);

		FObjectProperty* DataChannelProp = FindFieldChecked<FObjectProperty>(UNiagaraDataChannelAsset::StaticClass(), TEXT("DataChannel"));
		DataChannelProp->SetObjectPropertyValue_InContainer(Asset, Channel);

		Channel->GetLayoutInfo();

		if (bIsNew)
		{
			FAssetRegistryModule::AssetCreated(Asset);
		}
		SavePackageToDisk(Package, Asset, false, OutReport);
		return Asset;
	}

	[[nodiscard]] static UNiagaraSystem* CreateOrUpdateSampleNiagaraSystem(const FString& PackagePath, TArray<FString>& OutReport)
	{
		const FString AssetName = GetObjectNameFromPackagePath(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			OutReport.Add(FString::Printf(TEXT("ERROR: Failed to create package '%s'."), *PackagePath));
			return nullptr;
		}
		Package->FullyLoad();

		UNiagaraSystem* System = FindObject<UNiagaraSystem>(Package, *AssetName);
		const bool bIsNew = (System == nullptr);
		if (bIsNew)
		{
			System = NewObject<UNiagaraSystem>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
			UNiagaraSystemFactoryNew::InitializeSystem(System, true);
			FAssetRegistryModule::AssetCreated(System);
		}

		SavePackageToDisk(Package, System, false, OutReport);
		return System;
	}

	static void ClearConfigTraits(UMassEntityConfigAsset* ConfigAsset)
	{
		if (!ConfigAsset)
		{
			return;
		}

		if (FArrayProperty* TraitsProp = FindFieldChecked<FArrayProperty>(FMassEntityConfig::StaticStruct(), TEXT("Traits")))
		{
			FScriptArrayHelper Helper(TraitsProp, TraitsProp->ContainerPtrToValuePtr<void>(&ConfigAsset->GetMutableConfig()));
			Helper.EmptyValues();
		}
	}

	template <typename TSetupFunc>
	[[nodiscard]] static UMassEntityConfigAsset* CreateOrUpdateConfigAsset(
		const FString& PackagePath,
		TSetupFunc&& SetupFunc,
		TArray<FString>& OutReport)
	{
		const FString AssetName = GetObjectNameFromPackagePath(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			OutReport.Add(FString::Printf(TEXT("ERROR: Failed to create package '%s'."), *PackagePath));
			return nullptr;
		}
		Package->FullyLoad();

		UMassEntityConfigAsset* ConfigAsset = FindObject<UMassEntityConfigAsset>(Package, *AssetName);
		const bool bIsNew = (ConfigAsset == nullptr);
		if (bIsNew)
		{
			ConfigAsset = NewObject<UProjectileConfigAsset>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		}
		else
		{
			ClearConfigTraits(ConfigAsset);
		}

		SetupFunc(ConfigAsset);

		if (bIsNew)
		{
			FAssetRegistryModule::AssetCreated(ConfigAsset);
		}
		SavePackageToDisk(Package, ConfigAsset, false, OutReport);
		return ConfigAsset;
	}

	[[nodiscard]] static bool CreateOrUpdateTestRangeMap(const FString& PackagePath, TArray<FString>& OutReport)
	{
		const FString MapName = GetObjectNameFromPackagePath(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			OutReport.Add(FString::Printf(TEXT("ERROR: Failed to create map package '%s'."), *PackagePath));
			return false;
		}

		UWorldFactory* WorldFactory = NewObject<UWorldFactory>();
		WorldFactory->WorldType = EWorldType::Inactive;
		WorldFactory->bInformEngineOfWorld = false;
		WorldFactory->bCreateWorldPartition = false;

		UWorld* SampleWorld = Cast<UWorld>(WorldFactory->FactoryCreateNew(
			UWorld::StaticClass(),
			Package,
			*MapName,
			RF_Public | RF_Standalone,
			nullptr,
			GWarn));
		if (!SampleWorld)
		{
			OutReport.Add(FString::Printf(TEXT("ERROR: Failed to create sample world '%s'."), *PackagePath));
			return false;
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SampleWorld->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(-300.0, 0.0, 120.0), FRotator::ZeroRotator, SpawnParams);
		SampleWorld->SpawnActor<AProjectileNetManager>(AProjectileNetManager::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);

		FAssetRegistryModule::AssetCreated(SampleWorld);
		const bool bSaved = SavePackageToDisk(Package, SampleWorld, true, OutReport);
		SampleWorld->DestroyWorld(false);
		return bSaved;
	}
}

bool UProjectileEditorToolsLibrary::ValidateNetConfigRegistry(const UProjectileNetConfigRegistry* Registry, TArray<FString>& OutErrors)
{
	if (!Registry)
	{
		OutErrors.Add(TEXT("UProjectileNetConfigRegistry is null."));
		return false;
	}

	const int32 InitialErrorCount = OutErrors.Num();
	if (Registry->RegisteredConfigs.Num() > static_cast<int32>(UProjectileNetConfigRegistry::TransientIndexFlag))
	{
		OutErrors.Add(FString::Printf(
			TEXT("RegisteredConfigs count (%d) exceeds maximum indexable network limit (%u)."),
			Registry->RegisteredConfigs.Num(),
			UProjectileNetConfigRegistry::TransientIndexFlag));
	}

	TSet<FString> SeenPaths;
	for (int32 Index = 0; Index < Registry->RegisteredConfigs.Num(); ++Index)
	{
		const TSoftObjectPtr<UMassEntityConfigAsset>& Entry = Registry->RegisteredConfigs[Index];
		if (Entry.IsNull())
		{
			OutErrors.Add(FString::Printf(TEXT("RegisteredConfigs[%d] is null/unset."), Index));
			continue;
		}

		const FString CanonicalPath = Entry.ToSoftObjectPath().ToString();
		bool bDuplicate = false;
		SeenPaths.Add(CanonicalPath, &bDuplicate);
		if (bDuplicate)
		{
			OutErrors.Add(FString::Printf(TEXT("RegisteredConfigs[%d] duplicates path '%s'."), Index, *CanonicalPath));
			continue;
		}

		const UMassEntityConfigAsset* ConfigAsset = Entry.LoadSynchronous();
		if (!ConfigAsset)
		{
			OutErrors.Add(FString::Printf(TEXT("RegisteredConfigs[%d] failed to load '%s'."), Index, *CanonicalPath));
			continue;
		}

		// The final result includes all errors collected in OutErrors.
		(void)UProjectileConfigValidator::ValidateProjectileConfigAsset(ConfigAsset, OutErrors);
	}

	return OutErrors.Num() == InitialErrorCount;
}

int32 UProjectileEditorToolsLibrary::RegenerateNetConfigRegistry(
	UProjectileNetConfigRegistry* Registry,
	const TArray<FString>& ScanPaths,
	bool bDryRun,
	TArray<FString>& OutReport)
{
	if (!Registry)
	{
		OutReport.Add(TEXT("ERROR: Registry is null."));
		return 0;
	}

	TArray<FString> EffectivePaths = ScanPaths;
	if (EffectivePaths.IsEmpty())
	{
		EffectivePaths.Add(TEXT("/Game"));
		EffectivePaths.Add(TEXT("/GameplayMassProjectile"));
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.ScanPathsSynchronous(EffectivePaths, true);

	FARFilter Filter;
	Filter.ClassPaths.Add(UMassEntityConfigAsset::StaticClass()->GetClassPathName());
	Filter.ClassPaths.Add(UProjectileConfigAsset::StaticClass()->GetClassPathName());
	Filter.bRecursivePaths = true;
	for (const FString& Path : EffectivePaths)
	{
		Filter.PackagePaths.Add(FName(*Path));
	}

	TArray<FAssetData> FoundAssets;
	AssetRegistry.GetAssets(Filter, FoundAssets);

	TArray<FSoftObjectPath> ValidPaths;
	ValidPaths.Reserve(FoundAssets.Num());
	for (const FAssetData& Data : FoundAssets)
	{
		const UMassEntityConfigAsset* ConfigAsset = Cast<UMassEntityConfigAsset>(Data.GetAsset());
		if (ConfigAsset && ConfigAsset->GetConfig().FindTrait(UProjectileCoreTrait::StaticClass()) != nullptr)
		{
			ValidPaths.Add(Data.GetSoftObjectPath());
		}
	}

	Algo::Sort(ValidPaths, [](const FSoftObjectPath& A, const FSoftObjectPath& B)
	{
		return A.ToString() < B.ToString();
	});

	for (int32 Index = 0; Index < ValidPaths.Num(); ++Index)
	{
		OutReport.Add(FString::Printf(
			TEXT("%s [%d] %s"),
			bDryRun ? TEXT("DRYRUN") : TEXT("REGISTER"),
			Index,
			*ValidPaths[Index].ToString()));
	}

	if (!bDryRun)
	{
		Registry->Modify();
		Registry->RegisteredConfigs.Reset(ValidPaths.Num());
		for (const FSoftObjectPath& Path : ValidPaths)
		{
			Registry->RegisteredConfigs.Add(TSoftObjectPtr<UMassEntityConfigAsset>(Path));
		}
	}

	return ValidPaths.Num();
}

TArray<FString> UProjectileEditorToolsLibrary::GetSampleConfigPackagePaths()
{
	return {
		UE::MassProjectileEditor::Samples::ConfigSimplePath,
		UE::MassProjectileEditor::Samples::ConfigBallisticPath,
		UE::MassProjectileEditor::Samples::ConfigRicochetPenPath,
		UE::MassProjectileEditor::Samples::ConfigStickyExpPath,
		UE::MassProjectileEditor::Samples::ConfigGuidedPath,
		UE::MassProjectileEditor::Samples::ConfigFXShowcasePath
	};
}

bool UProjectileEditorToolsLibrary::GenerateSampleContent(bool bDryRun, TArray<FString>& OutReport)
{
	using namespace UE::MassProjectileEditor::Samples;

	const TArray<FString> PlannedAssets = {
		ImpactNDCPath,
		TrailNDCPath,
		BodyNDCPath,
		SampleNiagaraSystemPath,
		ConfigSimplePath,
		ConfigBallisticPath,
		ConfigRicochetPenPath,
		ConfigStickyExpPath,
		ConfigGuidedPath,
		ConfigFXShowcasePath,
		TestRangeMapPath
	};

	if (bDryRun)
	{
		for (const FString& AssetPath : PlannedAssets)
		{
			OutReport.Add(FString::Printf(TEXT("DRYRUN: Would generate %s"), *AssetPath));
		}
		return true;
	}

	UNiagaraDataChannelAsset* ImpactNDC = CreateOrUpdateNDCAsset(ImpactNDCPath, EProjectileNDCChannelKind::Impact, /*bUseGameplayBurst=*/true, OutReport);
	UNiagaraDataChannelAsset* TrailNDC = CreateOrUpdateNDCAsset(TrailNDCPath, EProjectileNDCChannelKind::Trail, /*bUseGameplayBurst=*/false, OutReport);
	UNiagaraDataChannelAsset* BodyNDC = CreateOrUpdateNDCAsset(BodyNDCPath, EProjectileNDCChannelKind::Body, /*bUseGameplayBurst=*/false, OutReport);
	UNiagaraSystem* SampleSystem = CreateOrUpdateSampleNiagaraSystem(SampleNiagaraSystemPath, OutReport);

	bool bAllOk = (ImpactNDC != nullptr) && (TrailNDC != nullptr) && (BodyNDC != nullptr) && (SampleSystem != nullptr);

	auto AddCore = [](UMassEntityConfigAsset* Asset, float Speed, float MaxLifetime = 5.0f, float MaxRange = 50000.0f)
	{
		UProjectileCoreTrait* Core = NewObject<UProjectileCoreTrait>(Asset, NAME_None, RF_Transactional);
		Core->CoreConfig.InitialSpeed = Speed;
		Core->CoreConfig.MaxLifetime = MaxLifetime;
		Core->CoreConfig.MaxRange = MaxRange;
		Asset->GetMutableConfig().AddTrait(*Core);
	};

	// 1. Simple
	bAllOk &= CreateOrUpdateConfigAsset(ConfigSimplePath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 3000.0f);
	}, OutReport) != nullptr;

	// 2. Ballistic
	bAllOk &= CreateOrUpdateConfigAsset(ConfigBallisticPath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 4500.0f);
		UProjectileBallisticsTrait* Ballistics = NewObject<UProjectileBallisticsTrait>(Asset, NAME_None, RF_Transactional);
		Ballistics->BallisticsConfig.GravityScale = 1.0f;
		Ballistics->BallisticsConfig.DragCoefficient = 0.0001f;
		Asset->GetMutableConfig().AddTrait(*Ballistics);
	}, OutReport) != nullptr;

	// 3. Ricochet + Penetration
	bAllOk &= CreateOrUpdateConfigAsset(ConfigRicochetPenPath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 6000.0f);
		UProjectileBallisticsTrait* Ballistics = NewObject<UProjectileBallisticsTrait>(Asset, NAME_None, RF_Transactional);
		Ballistics->BallisticsConfig.GravityScale = 1.0f;
		Asset->GetMutableConfig().AddTrait(*Ballistics);

		UProjectileRicochetTrait* Ricochet = NewObject<UProjectileRicochetTrait>(Asset, NAME_None, RF_Transactional);
		Ricochet->RicochetConfig.MaxBounces = 2;
		Ricochet->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		Ricochet->RicochetConfig.SpeedRetention = 0.8f;
		Asset->GetMutableConfig().AddTrait(*Ricochet);

		UProjectilePenetrationTrait* Penetration = NewObject<UProjectilePenetrationTrait>(Asset, NAME_None, RF_Transactional);
		Penetration->InitialPower = 150.0f;
		Penetration->EnergyLossPerCm = 1.0f;
		Penetration->MinExitSpeed = 500.0f;
		Asset->GetMutableConfig().AddTrait(*Penetration);
	}, OutReport) != nullptr;

	// 4. Sticky + Explosive
	bAllOk &= CreateOrUpdateConfigAsset(ConfigStickyExpPath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 2500.0f, 8.0f);
		UProjectileBallisticsTrait* Ballistics = NewObject<UProjectileBallisticsTrait>(Asset, NAME_None, RF_Transactional);
		Ballistics->BallisticsConfig.GravityScale = 1.0f;
		Asset->GetMutableConfig().AddTrait(*Ballistics);

		UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(Asset, NAME_None, RF_Transactional);
		Sticky->StickyConfig.bStickToMovingActors = true;
		Sticky->StickyConfig.DetachPolicy = EProjectileDetachPolicy::FallWithInheritedVelocity;
		Asset->GetMutableConfig().AddTrait(*Sticky);

		UProjectileDetonationTrait* Detonation = NewObject<UProjectileDetonationTrait>(Asset, NAME_None, RF_Transactional);
		Detonation->DetonationConfig.ExplosionRadius = 350.0f;
		Detonation->DetonationConfig.bDetonateOnExpiry = true;
		Detonation->DetonationConfig.bDetonateOnTerminalImpact = false;
		Asset->GetMutableConfig().AddTrait(*Detonation);
	}, OutReport) != nullptr;

	// 5. Guided Missile
	bAllOk &= CreateOrUpdateConfigAsset(ConfigGuidedPath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 2000.0f, 10.0f, 100000.0f);
		UProjectileGuidanceTrait* Guidance = NewObject<UProjectileGuidanceTrait>(Asset, NAME_None, RF_Transactional);
		Guidance->GuidanceConfig.GuidanceLaw = EProjectileGuidanceLaw::ProportionalNavigation;
		Guidance->GuidanceConfig.NavigationConstant = 3.5f;
		Guidance->GuidanceConfig.TurnRateDegPerSec = 180.0f;
		Asset->GetMutableConfig().AddTrait(*Guidance);

		UProjectileDetonationTrait* Detonation = NewObject<UProjectileDetonationTrait>(Asset, NAME_None, RF_Transactional);
		Detonation->DetonationConfig.ExplosionRadius = 400.0f;
		Detonation->DetonationConfig.bDetonateOnTerminalImpact = true;
		Asset->GetMutableConfig().AddTrait(*Detonation);
	}, OutReport) != nullptr;

	// 6. FX Showcase
	bAllOk &= CreateOrUpdateConfigAsset(ConfigFXShowcasePath, [&](UMassEntityConfigAsset* Asset)
	{
		AddCore(Asset, 5000.0f);
		UProjectileBallisticsTrait* Ballistics = NewObject<UProjectileBallisticsTrait>(Asset, NAME_None, RF_Transactional);
		Ballistics->BallisticsConfig.GravityScale = 0.5f;
		Asset->GetMutableConfig().AddTrait(*Ballistics);

		UProjectileFXTrait* FX = NewObject<UProjectileFXTrait>(Asset, NAME_None, RF_Transactional);
		FX->BodyMode = EProjectileBodyMode::NDCParticle;
		FX->BodyNDC = TSoftObjectPtr<UNiagaraDataChannelAsset>(FSoftObjectPath(GetSoftObjectPathString(BodyNDCPath)));
		FX->TrailNDC = TSoftObjectPtr<UNiagaraDataChannelAsset>(FSoftObjectPath(GetSoftObjectPathString(TrailNDCPath)));
		FX->ImpactNDC = TSoftObjectPtr<UNiagaraDataChannelAsset>(FSoftObjectPath(GetSoftObjectPathString(ImpactNDCPath)));
		Asset->GetMutableConfig().AddTrait(*FX);
	}, OutReport) != nullptr;

	bAllOk &= CreateOrUpdateTestRangeMap(TestRangeMapPath, OutReport);
	return bAllOk;
}

bool UProjectileEditorToolsLibrary::ValidateSampleContent(TArray<FString>& OutErrors)
{
	const int32 InitialErrors = OutErrors.Num();
	for (const FString& PackagePath : GetSampleConfigPackagePaths())
	{
		const FString SoftPath = UE::MassProjectileEditor::Samples::GetSoftObjectPathString(PackagePath);
		const UMassEntityConfigAsset* ConfigAsset = Cast<UMassEntityConfigAsset>(StaticLoadObject(UMassEntityConfigAsset::StaticClass(), nullptr, *SoftPath));
		if (!ConfigAsset)
		{
			OutErrors.Add(FString::Printf(TEXT("Failed to load sample config '%s'."), *SoftPath));
			continue;
		}
		// The final result includes all errors collected in OutErrors.
		(void)UProjectileConfigValidator::ValidateProjectileConfigAsset(ConfigAsset, OutErrors);
	}
	return OutErrors.Num() == InitialErrors;
}
