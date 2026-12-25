#include "Misc/AutomationTest.h"
#include "Tests/ProjectileEditorTestHelpers.h"

#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"

EDataValidationResult UProjectileEditorTestFailingTrait::IsDataValid(FDataValidationContext& Context) const
{
	Context.AddError(FText::FromString(TEXT("Intentional Editor test trait validation failure.")));
	return EDataValidationResult::Invalid;
}
#endif

#if WITH_AUTOMATION_TESTS

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetTypeCategories.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Factories/Factory.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "MassEntityConfigAsset.h"
#include "Math/Vector.h"
#include "Misc/AssetCategoryPath.h"
#include "Misc/PackageName.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_GameplayBurst.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraTypes.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileNDCSchema.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileConfigAsset.h"
#include "ProjectileConfigValidator.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileEditorToolsLibrary.h"
#include "ProjectileFXTrait.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateIconFinder.h"
#include "Templates/Casts.h"
#include "Tests/AutomationCommon.h"
#include "Textures/SlateIcon.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::MassProjectileEditor::Tests
{
	static UNiagaraDataChannelAsset* CreateTransientNDC(FName AssetName, bool bGameplayBurst)
	{
		UNiagaraDataChannelAsset* Asset = NewObject<UNiagaraDataChannelAsset>(GetTransientPackage(), AssetName, RF_Transient);
		UNiagaraDataChannel* Channel = bGameplayBurst
			? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_GameplayBurst>(Asset, NAME_None, RF_Transient))
			: static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Global>(Asset, NAME_None, RF_Transient));

		FObjectProperty* DataChannelProp = FindFieldChecked<FObjectProperty>(UNiagaraDataChannelAsset::StaticClass(), TEXT("DataChannel"));
		DataChannelProp->SetObjectPropertyValue_InContainer(Asset, Channel);
		return Asset;
	}

	static UMassEntityConfigAsset* MakeConfig(FName Name)
	{
		return NewObject<UMassEntityConfigAsset>(GetTransientPackage(), Name, RF_Transient);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEditorConfigAssetTest,
	"GameplayMassProjectile.Editor.ProjectileConfigAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileEditorConfigAssetTest::RunTest(const FString& Parameters)
{
	UClass* const AssetClass{ UProjectileConfigAsset::StaticClass() };
	const UAssetDefinition* const Definition{ UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(AssetClass) };
	TestTrue(TEXT("Projectile Config has its own definition"), Definition && Definition->GetAssetClass().Get() == AssetClass);

	const TArray<UFactory*> Factories{ IAssetTools::Get().GetNewAssetFactories().FilterByPredicate(
		[AssetClass](const UFactory* Factory) { return Factory->GetSupportedClass() == AssetClass; }) };
	if (!TestEqual(TEXT("One Projectile Config creation entry"), Factories.Num(), 1))
	{
		return false;
	}
	UFactory* const Factory{ NewObject<UFactory>(GetTransientPackage(), Factories[0]->GetClass()) };
	TestTrue(TEXT("Menu uses the definition's display name"),
		Definition && Factory->GetDisplayName().EqualTo(Definition->GetAssetDisplayName()));
	TestEqual(TEXT("Default Projectile Config name"), Factory->GetDefaultNewAssetName(), FString{ TEXT("P_New") });
	TestEqual(TEXT("Gameplay category"), Factory->GetMenuCategories(), static_cast<uint32>(EAssetTypeCategories::Gameplay));
	const TArray<FAssetCategoryPath> Paths{ Factory->GetAssetMenuPathsForCategory(TEXT("Gameplay")) };
	if (TestEqual(TEXT("One Gameplay menu path"), Paths.Num(), 1))
	{
		TArray<FCategoryPath> SubCategories;
		Paths[0].GetSubCategoriesInfo(SubCategories);
		TestEqual(TEXT("Projectile section name"), Paths[0].GetSubCategory(), FName{ TEXT("Projectile") });
		TestTrue(TEXT("Projectile is a section directly under Gameplay"),
			SubCategories.Num() == 1 && SubCategories[0].GetCategoryMenuType() == ECategoryMenuType::Section);
	}

	UProjectileConfigAsset* const Created{ Cast<UProjectileConfigAsset>(Factory->FactoryCreateNew(
		AssetClass, GetTransientPackage(), NAME_None, RF_Transient, nullptr, nullptr)) };
	if (TestNotNull(TEXT("Factory creates a Projectile Config"), Created))
	{
		TestEqual(TEXT("Only one starting trait"), Created->GetConfig().GetTraits().Num(), 1);
		TestNotNull(TEXT("Starts with Projectile Core"), Created->FindTrait(UProjectileCoreTrait::StaticClass()));
		UProjectileConfigValidator* const Validator{ NewObject<UProjectileConfigValidator>() };
		FDataValidationContext Context;
		TestEqual(TEXT("New config is valid"), Validator->ValidateLoadedAsset({}, Created, Context), EDataValidationResult::Valid);
		TestEqual(TEXT("Unrelated Mass config is ignored"),
			Validator->ValidateLoadedAsset({}, NewObject<UMassEntityConfigAsset>(), Context), EDataValidationResult::NotValidated);
		TestEqual(TEXT("Empty Projectile Config still needs Core"),
			Validator->ValidateLoadedAsset({}, NewObject<UProjectileConfigAsset>(), Context), EDataValidationResult::Invalid);
	}

	auto CheckIcon = [this](const FSlateIcon& Icon, const TCHAR* StyleName, const TCHAR* Filename)
	{
		TestEqual(TEXT("Projectile style key"), Icon.GetStyleName(), FName{ StyleName });
		if (const FSlateBrush* const Brush{ Icon.GetOptionalIcon() }; TestNotNull(StyleName, Brush))
		{
			TestEqual(TEXT("Vector brush"), Brush->GetImageType(), ESlateBrushImageType::Vector);
			const FString Path{ Brush->GetResourceName().ToString() };
			TestTrue(Filename, Path.EndsWith(Filename) && IFileManager::Get().FileExists(*Path));
		}
	};
	CheckIcon(FSlateIconFinder::FindIconForClass(AssetClass),
		TEXT("ClassIcon.ProjectileConfigAsset"), TEXT("ProjectileConfigAsset_16.svg"));
	CheckIcon(FSlateIconFinder::FindCustomIconForClass(AssetClass, TEXT("ClassThumbnail")),
		TEXT("ClassThumbnail.ProjectileConfigAsset"), TEXT("ProjectileConfigAsset_64.svg"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEditorGlobalNDCSystemTest,
	"GameplayMassProjectile.Editor.GlobalNDCSystem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FProjectileEditorGlobalNDCSystemTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileEditor::Tests;
	FTestWorldWrapper TestWorld{};
	if (!TestWorld.CreateTestWorld(EWorldType::Game) || !TestWorld.BeginPlayInTestWorld()) return false;
	UWorld* World{TestWorld.GetTestWorld()};
	auto* Registry{World->GetSubsystem<UProjectileFXRegistry>()};
	auto* Projectiles{World->GetSubsystem<UProjectileWorldSubsystem>()};
	if (!TestNotNull(TEXT("FX registry"), Registry) || !TestNotNull(TEXT("Projectiles"), Projectiles)) return false;

	// Use a compiled CPU emitter so activation and completion exercise real Niagara components.
	auto* System{NewObject<UNiagaraSystem>(GetTransientPackage(), NAME_None, RF_Transient)};
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	auto* Emitter{NewObject<UNiagaraEmitter>(GetTransientPackage(), NAME_None, RF_Transient)};
	UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, true);
	FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
	System->RequestCompile(true);
	System->WaitForCompilationComplete(true);
	if (!TestTrue(TEXT("Transient system compiled"), System->IsValid())) return false;
	TestTrue(TEXT("Transient system ready to run"), System->IsReadyToRun());

	auto* Body{LoadObject<UNiagaraDataChannelAsset>(nullptr,
		TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Body.NDC_Projectile_Body"))};
	auto* Trail{LoadObject<UNiagaraDataChannelAsset>(nullptr,
		TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Trail.NDC_Projectile_Trail"))};
	if (!TestNotNull(TEXT("Body NDC"), Body) || !TestNotNull(TEXT("Trail NDC"), Trail)) return false;
	const uint16 BodyIndex{Registry->RegisterChannel(Body, EProjectileNDCChannelKind::Body)};
	const uint16 TrailIndex{Registry->RegisterChannel(Trail, EProjectileNDCChannelKind::Trail)};
	const auto* BodyChannel{Registry->GetChannel(BodyIndex)};
	const auto* TrailChannel{Registry->GetChannel(TrailIndex)};
	if (!TestNotNull(TEXT("Body channel"), BodyChannel) || !TestNotNull(TEXT("Trail channel"), TrailChannel)) return false;
	Projectiles->SetSimulateDedicatedServerForTests(true);
	Registry->RegisterGlobalSystem(TrailIndex, System);
	TestFalse(TEXT("Dedicated servers skip readers"), TrailChannel->GlobalSystem.IsValid());
	Projectiles->SetSimulateDedicatedServerForTests(false);

	const auto Readers = [World, System]()
	{
		TArray<UNiagaraComponent*> Components;
		World->GetWorldSettings()->GetComponents(Components);
		return Components.FilterByPredicate([System](const UNiagaraComponent* Component)
		{
			return Component->GetAsset() == System && Component->IsRegistered();
		});
	};

	auto* Config{MakeConfig(NAME_None)};
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileCoreTrait>(Config));
	auto* FX{NewObject<UProjectileFXTrait>(Config)};
	FX->BodyMode = EProjectileBodyMode::NDCParticle;
	FX->BodyNDC = Body;
	FX->TrailNDC = Trail;
	FX->BodyNDCSystem = System;
	FX->TrailNDCSystem = System;
	Config->GetMutableConfig().AddTrait(*FX);
	TArray<FString> Errors;
	TestTrue(TEXT("Body and trail can share a reader"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Config, Errors));
	Config->GetOrCreateEntityTemplate(*World);
	TestWorld.TickTestWorld();
	TestTrue(TEXT("Registration alone leaves the world empty"), Readers().IsEmpty());
	TestTrue(TEXT("Body gained a reader"), BodyChannel->GlobalSystem == System);
	TestTrue(TEXT("Trail gained a reader"), TrailChannel->GlobalSystem == System);

	FProjectileLaunchRequest Request{};
	Request.Config = Config;
	Request.Direction = FVector::ForwardVector;
	TestTrue(TEXT("First launch"), Projectiles->LaunchProjectile(Request).IsValid());
	TestWorld.TickTestWorld();
	TestEqual(TEXT("Body write"), Registry->GetChannelStats(BodyIndex).WriteCallsThisFrame, 1);
	TestEqual(TEXT("Trail write"), Registry->GetChannelStats(TrailIndex).WriteCallsThisFrame, 1);
	const auto First{Readers()};
	if (!TestEqual(TEXT("One component for both channels"), First.Num(), 1)) return false;
	TestTrue(TEXT("Reader is transient and active"), First[0]->HasAnyFlags(RF_Transient) && First[0]->IsActive());
	TestFalse(TEXT("Reader avoids distance culling at the origin"), First[0]->GetAllowScalability());
	First[0]->DeactivateImmediate();
	TestTrue(TEXT("Second launch"), Projectiles->LaunchProjectile(Request).IsValid());
	TestWorld.TickTestWorld();
	TestTrue(TEXT("The next write restarts the same reader"), Readers() == First && First[0]->IsActive());

	First[0]->DestroyComponent();
	auto* Placed{World->SpawnActor<ANiagaraActor>()};
	if (!TestNotNull(TEXT("Placed Niagara actor"), Placed)) return false;
	Placed->GetNiagaraComponent()->SetAsset(System);
	Placed->GetNiagaraComponent()->Activate();
	TestWorld.TickTestWorld();
	TestTrue(TEXT("An active placement prevents a duplicate"), Readers().IsEmpty() && Placed->GetNiagaraComponent()->IsActive());
	Placed->Destroy();
	TestWorld.TickTestWorld();
	TestEqual(TEXT("Writing after the placement disappears restores the reader"), Readers().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEditorTraitAndFXChannelValidationTest,
	"GameplayMassProjectile.Editor.TraitAndFXChannelValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileEditorTraitAndFXChannelValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileEditor::Tests;

	TArray<FString> Errors;

	// 1. Missing UProjectileCoreTrait.
	{
		UMassEntityConfigAsset* Cfg = MakeConfig(TEXT("EditorMissingCore"));
		UProjectileBallisticsTrait* Bal = NewObject<UProjectileBallisticsTrait>(Cfg, NAME_None, RF_Transient);
		Cfg->GetMutableConfig().AddTrait(*Bal);

		Errors.Reset();
		TestTrue(TEXT("HasAnyProjectileTrait detects Ballistics trait"), UProjectileConfigValidator::HasAnyProjectileTrait(Cfg));
		TestFalse(TEXT("Missing Core trait fails validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestTrue(TEXT("Error message emitted for missing Core trait"), Errors.Num() >= 1);
	}

	// 2. Sticky FallWithInheritedVelocity without Ballistics.
	{
		UMassEntityConfigAsset* Cfg = MakeConfig(TEXT("EditorStickyNoBallistics"));
		UProjectileCoreTrait* Core = NewObject<UProjectileCoreTrait>(Cfg, NAME_None, RF_Transient);
		UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(Cfg, NAME_None, RF_Transient);
		Sticky->StickyConfig.DetachPolicy = EProjectileDetachPolicy::FallWithInheritedVelocity;
		Cfg->GetMutableConfig().AddTrait(*Core);
		Cfg->GetMutableConfig().AddTrait(*Sticky);

		Errors.Reset();
		TestFalse(TEXT("FallWithInheritedVelocity without Ballistics fails validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestTrue(TEXT("At least one error emitted"), Errors.Num() >= 1);

		// Adding Ballistics makes it valid.
		UProjectileBallisticsTrait* Bal = NewObject<UProjectileBallisticsTrait>(Cfg, NAME_None, RF_Transient);
		Cfg->GetMutableConfig().AddTrait(*Bal);
		Errors.Reset();
		TestTrue(TEXT("FallWithInheritedVelocity with Ballistics passes validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors) && Errors.IsEmpty());
	}

	// 3. FX BodyMode asset presence checks (NDCParticle missing BodyNDC, ISM missing BodyMesh).
	{
		UMassEntityConfigAsset* Cfg = MakeConfig(TEXT("EditorFXMissingBodyNDC"));
		Cfg->GetMutableConfig().AddTrait(*NewObject<UProjectileCoreTrait>(Cfg, NAME_None, RF_Transient));
		UProjectileFXTrait* FX = NewObject<UProjectileFXTrait>(Cfg, NAME_None, RF_Transient);
		FX->BodyMode = EProjectileBodyMode::NDCParticle;
		Cfg->GetMutableConfig().AddTrait(*FX);

		Errors.Reset();
		TestFalse(TEXT("NDCParticle without BodyNDC fails validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));

		FX->BodyMode = EProjectileBodyMode::ISM;
		Errors.Reset();
		TestFalse(TEXT("ISM without BodyMesh fails validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
	}

	// 4. FX NDC channel type mismatches (Global in ImpactNDC, GameplayBurst in TrailNDC, GameplayBurst in BodyNDC).
	{
		UNiagaraDataChannelAsset* GlobalNDC = CreateTransientNDC(TEXT("EditorGlobalNDC"), false);
		UNiagaraDataChannelAsset* GameplayBurstNDC = CreateTransientNDC(TEXT("EditorGameplayBurstNDC"), true);

		UMassEntityConfigAsset* Cfg = MakeConfig(TEXT("EditorFXBadChannels"));
		Cfg->GetMutableConfig().AddTrait(*NewObject<UProjectileCoreTrait>(Cfg, NAME_None, RF_Transient));
		UProjectileFXTrait* FX = NewObject<UProjectileFXTrait>(Cfg, NAME_None, RF_Transient);
		FX->BodyMode = EProjectileBodyMode::NDCParticle;
		FX->ImpactNDC = GlobalNDC;         // Wrong: must be GameplayBurst
		FX->TrailNDC = GameplayBurstNDC;   // Wrong: must be Global
		FX->BodyNDC = GameplayBurstNDC;    // Wrong: must be Global
		Cfg->GetMutableConfig().AddTrait(*FX);

		Errors.Reset();
		TestFalse(TEXT("Mismatched NDC channel types fail validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestEqual(TEXT("All 3 mismatched NDC slots reported"), Errors.Num(), 3);

		FX->ImpactNDC = GameplayBurstNDC;
		FX->TrailNDC = GlobalNDC;
		FX->BodyNDC = CreateTransientNDC(TEXT("EditorBodyNDC"), false);
		Errors.Reset();
		TestFalse(TEXT("Empty channel layouts fail validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestEqual(TEXT("Every missing variable reported"), Errors.Num(), 13);

		auto SetLayout = [](UNiagaraDataChannelAsset* Asset, EProjectileNDCChannelKind Kind) -> TArray<FNiagaraDataChannelVariable>&
		{
			auto* Property{FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"))};
			auto& Vars{*Property->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Asset->Get())};
			Vars = UE::MassProjectileEditor::RequiredNDCVariables(Kind);
			return Vars;
		};
		SetLayout(GameplayBurstNDC, EProjectileNDCChannelKind::Impact);
		SetLayout(GlobalNDC, EProjectileNDCChannelKind::Trail);
		auto& BodyVars{SetLayout(FX->BodyNDC.Get(), EProjectileNDCChannelKind::Body)};
		BodyVars[0].SetType(FNiagaraTypeHelper::GetTypeDef<int32>());
		Errors.Reset();
		TestFalse(TEXT("Body Location must be a Position"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestTrue(TEXT("Diagnostic identifies bad slot and variable"), Errors.Num() == 1
			&& Errors[0].Contains(TEXT("BodyNDC")) && Errors[0].Contains(TEXT("Location")));

		SetLayout(FX->BodyNDC.Get(), EProjectileNDCChannelKind::Body);
		Errors.Reset();
		TestTrue(TEXT("Complete NDC layouts pass validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors) && Errors.IsEmpty());

		FX->BodyNDCSystem = NewObject<UNiagaraSystem>(Cfg, NAME_None, RF_Transient);
		FX->TrailNDCSystem = FX->BodyNDCSystem;
		Errors.Reset();
		TestFalse(TEXT("An empty system cannot read either channel"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestEqual(TEXT("Both empty systems reported"), Errors.Num(), 2);
		FX->TrailNDC.Reset();
		Errors.Reset();
		TestFalse(TEXT("A trail system requires a channel"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestTrue(TEXT("The diagnostic identifies the missing channel"), Errors.ContainsByPredicate([](const FString& Error)
		{
			return Error.Contains(TEXT("TrailNDCSystem requires a TrailNDC"));
		}));
		FX->BodyNDCSystem.Reset();
		FX->TrailNDCSystem.Reset();
		FX->TrailNDC = GlobalNDC;

		auto* CellSizeProp{FindFieldChecked<FStructProperty>(UNiagaraDataChannel_GameplayBurst::StaticClass(), TEXT("CellSize"))};
		*CellSizeProp->ContainerPtrToValuePtr<FVector>(GameplayBurstNDC->Get()) = FVector(0.0, 2500.0, 2500.0);
		Errors.Reset();
		TestFalse(TEXT("Non-positive GameplayBurst CellSize fails validation"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
	}

	// 5. Per-trait IsDataValid forwarding (mirrors UProjectileGASEffectTrait integration without hard editor->GAS dep).
	{
		UMassEntityConfigAsset* Cfg = MakeConfig(TEXT("EditorFailingTraitCfg"));
		Cfg->GetMutableConfig().AddTrait(*NewObject<UProjectileCoreTrait>(Cfg, NAME_None, RF_Transient));
		Cfg->GetMutableConfig().AddTrait(*NewObject<UProjectileEditorTestFailingTrait>(Cfg, NAME_None, RF_Transient));

		Errors.Reset();
		TestFalse(TEXT("Trait IsDataValid error propagates through UProjectileConfigValidator"), UProjectileConfigValidator::ValidateProjectileConfigAsset(Cfg, Errors));
		TestTrue(TEXT("Forwarded error message present"), Errors.Num() >= 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEditorNetConfigRegistryValidationTest,
	"GameplayMassProjectile.Editor.NetConfigRegistryValidationAndRegeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileEditorNetConfigRegistryValidationTest::RunTest(const FString& Parameters)
{
	UProjectileNetConfigRegistry* TestRegistry = NewObject<UProjectileNetConfigRegistry>(GetTransientPackage(), TEXT("EditorTestRegistry"), RF_Transient);

	// 1. Validate flags null and duplicate entries.
	const FSoftObjectPath SampleSimplePath(TEXT("/GameplayMassProjectile/Samples/Configs/P_Simple.P_Simple"));
	TestRegistry->RegisteredConfigs.Add(TSoftObjectPtr<UMassEntityConfigAsset>());
	TestRegistry->RegisteredConfigs.Add(TSoftObjectPtr<UMassEntityConfigAsset>(SampleSimplePath));
	TestRegistry->RegisteredConfigs.Add(TSoftObjectPtr<UMassEntityConfigAsset>(SampleSimplePath));

	TArray<FString> Errors;
	TestFalse(TEXT("Registry with null and duplicate entries fails validation"),
		UProjectileEditorToolsLibrary::ValidateNetConfigRegistry(TestRegistry, Errors));
	TestTrue(TEXT("At least 2 errors (null + duplicate)"), Errors.Num() >= 2);

	// 2. Dry-run regeneration does not mutate RegisteredConfigs.
	const int32 PreDryRunCount = TestRegistry->RegisteredConfigs.Num();
	TArray<FString> DryReport;
	const int32 FoundCount = UProjectileEditorToolsLibrary::RegenerateNetConfigRegistry(
		TestRegistry,
		{TEXT("/GameplayMassProjectile/Samples/Configs")},
		/*bDryRun=*/true,
		DryReport);
	TestEqual(TEXT("Dry-run does not modify RegisteredConfigs"), TestRegistry->RegisteredConfigs.Num(), PreDryRunCount);
	TestEqual(TEXT("Discovered 6 sample projectile configs"), FoundCount, 6);

	// 3. Apply regeneration produces deterministic sorted indices across repeated runs.
	TArray<FString> ApplyReport1;
	const int32 Count1 = UProjectileEditorToolsLibrary::RegenerateNetConfigRegistry(
		TestRegistry,
		{TEXT("/GameplayMassProjectile/Samples/Configs")},
		/*bDryRun=*/false,
		ApplyReport1);
	TestEqual(TEXT("Apply pass 1 registered 6 configs"), Count1, 6);

	TArray<FString> PathsRun1;
	for (const TSoftObjectPtr<UMassEntityConfigAsset>& Entry : TestRegistry->RegisteredConfigs)
	{
		TestNotNull(TEXT("Sample uses the Projectile Config asset type"), Cast<UProjectileConfigAsset>(Entry.LoadSynchronous()));
		PathsRun1.Add(Entry.ToSoftObjectPath().ToString());
	}

	// Verify sorted ascending order.
	for (int32 i = 1; i < PathsRun1.Num(); ++i)
	{
		TestTrue(TEXT("Registry entries are deterministically sorted"), PathsRun1[i - 1] < PathsRun1[i]);
	}

	TArray<FString> ApplyReport2;
	UProjectileEditorToolsLibrary::RegenerateNetConfigRegistry(
		TestRegistry,
		{TEXT("/GameplayMassProjectile/Samples/Configs")},
		/*bDryRun=*/false,
		ApplyReport2);

	TestEqual(TEXT("Repeated regeneration keeps identical count"), TestRegistry->RegisteredConfigs.Num(), PathsRun1.Num());
	for (int32 i = 0; i < PathsRun1.Num(); ++i)
	{
		TestEqual(TEXT("Repeated regeneration preserves exact index ordering"),
			TestRegistry->RegisteredConfigs[i].ToSoftObjectPath().ToString(),
			PathsRun1[i]);
	}

	Errors.Reset();
	TestTrue(TEXT("Regenerated registry passes validation with 0 errors"),
		UProjectileEditorToolsLibrary::ValidateNetConfigRegistry(TestRegistry, Errors) && Errors.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileEditorSampleAssetsValidationTest,
	"GameplayMassProjectile.Editor.SampleAssetsLoadAndValidateCleanly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileEditorSampleAssetsValidationTest::RunTest(const FString& Parameters)
{
	// 1. Validate all 6 sample configs through UProjectileConfigValidator.
	TArray<FString> Errors;
	TestTrue(TEXT("All 6 sample projectile configs load and validate cleanly"),
		UProjectileEditorToolsLibrary::ValidateSampleContent(Errors) && Errors.IsEmpty());

	// 2. Verify NDC sample assets exist with expected GameplayBurst/Global types.
	const UNiagaraDataChannelAsset* ImpactNDC = Cast<UNiagaraDataChannelAsset>(StaticLoadObject(
		UNiagaraDataChannelAsset::StaticClass(), nullptr, TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Impact.NDC_Projectile_Impact")));
	const UNiagaraDataChannelAsset* TrailNDC = Cast<UNiagaraDataChannelAsset>(StaticLoadObject(
		UNiagaraDataChannelAsset::StaticClass(), nullptr, TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Trail.NDC_Projectile_Trail")));
	const UNiagaraDataChannelAsset* BodyNDC = Cast<UNiagaraDataChannelAsset>(StaticLoadObject(
		UNiagaraDataChannelAsset::StaticClass(), nullptr, TEXT("/GameplayMassProjectile/Samples/FX/NDC_Projectile_Body.NDC_Projectile_Body")));
	const UNiagaraSystem* SampleSys = Cast<UNiagaraSystem>(StaticLoadObject(
		UNiagaraSystem::StaticClass(), nullptr, TEXT("/GameplayMassProjectile/Samples/FX/NS_Projectile_Sample.NS_Projectile_Sample")));

	TestNotNull(TEXT("Impact NDC loaded"), ImpactNDC);
	TestNotNull(TEXT("Trail NDC loaded"), TrailNDC);
	TestNotNull(TEXT("Body NDC loaded"), BodyNDC);
	TestNotNull(TEXT("NS_Projectile_Sample loaded"), SampleSys);

	if (ImpactNDC && ImpactNDC->Get())
	{
		TestTrue(TEXT("Impact NDC is GameplayBurst"), ImpactNDC->Get()->IsA<UNiagaraDataChannel_GameplayBurst>());
	}
	if (TrailNDC && TrailNDC->Get())
	{
		TestTrue(TEXT("Trail NDC is Global"), TrailNDC->Get()->IsA<UNiagaraDataChannel_Global>());
	}
	if (BodyNDC && BodyNDC->Get())
	{
		TestTrue(TEXT("Body NDC is Global"), BodyNDC->Get()->IsA<UNiagaraDataChannel_Global>());
	}

	// 3. Verify L_ProjectileTestRange.umap exists on disk.
	const FString MapFilename = FPackageName::LongPackageNameToFilename(
		TEXT("/GameplayMassProjectile/Samples/Maps/L_ProjectileTestRange"),
		FPackageName::GetMapPackageExtension());
	TestTrue(TEXT("L_ProjectileTestRange.umap exists on disk"), IFileManager::Get().FileExists(*MapFilename));

	return true;
}

#endif // WITH_AUTOMATION_TESTS
