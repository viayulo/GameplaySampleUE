#include "GameplayMassProjectileEditorModule.h"

#include "Brushes/SlateImageBrush.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/StructuredLog.h"
#include "Modules/ModuleManager.h"
#include "ProjectileEditorToolsLibrary.h"
#include "ProjectileLog.h"
#include "ProjectileNetConfigRegistry.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

IMPLEMENT_MODULE(FGameplayMassProjectileEditorModule, GameplayMassProjectileEditor)

void FGameplayMassProjectileEditorModule::StartupModule()
{
	if (const TSharedPtr<IPlugin> Plugin{ IPluginManager::Get().FindPlugin(TEXT("GameplayMassProjectile")) })
	{
		AssetStyle = MakeShared<FSlateStyleSet>(FName{ TEXT("GameplayMassProjectileEditorStyle") });
		AssetStyle->SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources/Icons"));
		AssetStyle->Set(TEXT("ClassIcon.ProjectileConfigAsset"), new FSlateVectorImageBrush{
			AssetStyle->RootToContentDir(TEXT("ProjectileConfigAsset_16.svg")), CoreStyleConstants::Icon16x16 });
		AssetStyle->Set(TEXT("ClassThumbnail.ProjectileConfigAsset"), new FSlateVectorImageBrush{
			AssetStyle->RootToContentDir(TEXT("ProjectileConfigAsset_64.svg")), CoreStyleConstants::Icon64x64 });
		FSlateStyleRegistry::RegisterSlateStyle(*AssetStyle);
	}
	else
	{
		UE_LOGFMT(LogMassProjectile, Warning, "Could not find GameplayMassProjectile to register Projectile Config icons.");
	}

	IConsoleManager& Console = IConsoleManager::Get();

	RegisteredCommands.Add(Console.RegisterConsoleCommand(
		TEXT("mp.Editor.ValidateProjectileConfigs"),
		TEXT("Validates UProjectileNetConfigRegistry and all sample projectile configs."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			TArray<FString> Errors;
			const bool bRegOk = UProjectileEditorToolsLibrary::ValidateNetConfigRegistry(UProjectileNetConfigRegistry::GetDefaultRegistry(), Errors);
			const bool bSamplesOk = UProjectileEditorToolsLibrary::ValidateSampleContent(Errors);
			for (const FString& Err : Errors)
			{
				UE_LOG(LogMassProjectile, Error, TEXT("[Validate] %s"), *Err);
			}
			UE_LOG(LogMassProjectile, Display, TEXT("mp.Editor.ValidateProjectileConfigs: Registry=%s Samples=%s (%d error(s))."),
				bRegOk ? TEXT("OK") : TEXT("FAIL"),
				bSamplesOk ? TEXT("OK") : TEXT("FAIL"),
				Errors.Num());
		}),
		ECVF_Default));

	RegisteredCommands.Add(Console.RegisterConsoleCommand(
		TEXT("mp.Editor.RegenerateNetRegistry"),
		TEXT("Regenerates UProjectileNetConfigRegistry deterministically. Pass --dry-run to preview without modifying."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const bool bDryRun = Args.Contains(TEXT("--dry-run"));
			TArray<FString> Report;
			const int32 Count = UProjectileEditorToolsLibrary::RegenerateNetConfigRegistry(
				UProjectileNetConfigRegistry::GetMutableDefaultRegistry(),
				{},
				bDryRun,
				Report);
			for (const FString& Line : Report)
			{
				UE_LOG(LogMassProjectile, Display, TEXT("[RegenRegistry] %s"), *Line);
			}
			UE_LOG(LogMassProjectile, Display, TEXT("mp.Editor.RegenerateNetRegistry: %d config(s) %s."),
				Count,
				bDryRun ? TEXT("previewed") : TEXT("registered"));
		}),
		ECVF_Default));

	RegisteredCommands.Add(Console.RegisterConsoleCommand(
		TEXT("mp.Editor.GenerateSampleContent"),
		TEXT("Generates GameplayMassProjectile sample assets under /GameplayMassProjectile/Samples/. Pass --dry-run to preview."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const bool bDryRun = Args.Contains(TEXT("--dry-run"));
			TArray<FString> Report;
			const bool bOk = UProjectileEditorToolsLibrary::GenerateSampleContent(bDryRun, Report);
			for (const FString& Line : Report)
			{
				UE_LOG(LogMassProjectile, Display, TEXT("[GenerateSamples] %s"), *Line);
			}
			UE_LOG(LogMassProjectile, Display, TEXT("mp.Editor.GenerateSampleContent: %s."), bOk ? TEXT("SUCCESS") : TEXT("FAILED"));
		}),
		ECVF_Default));
}

void FGameplayMassProjectileEditorModule::ShutdownModule()
{
	IConsoleManager& Console = IConsoleManager::Get();
	for (IConsoleObject* Cmd : RegisteredCommands)
	{
		if (Cmd)
		{
			Console.UnregisterConsoleObject(Cmd);
		}
	}
	RegisteredCommands.Reset();

	if (AssetStyle)
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*AssetStyle);
		AssetStyle.Reset();
	}
}
