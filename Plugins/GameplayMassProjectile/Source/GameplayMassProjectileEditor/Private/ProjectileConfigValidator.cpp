#include "ProjectileConfigValidator.h"
#include "AssetRegistry/AssetData.h"
#include "Internationalization/Text.h"
#include "Logging/TokenizedMessage.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityTraitBase.h"
#include "Misc/DataValidation.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_GameplayBurst.h"
#include "NiagaraSystem.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileConfigAsset.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFXTrait.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileNDCSchema.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraTypes.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "Templates/Casts.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectileEditor::Private
{
	[[nodiscard]] static bool IsProjectileConfig(const UMassEntityConfigAsset* ConfigAsset)
	{
		// A dedicated config still requires validation after its last trait is removed.
		return ConfigAsset && (ConfigAsset->IsA<UProjectileConfigAsset>()
			|| UProjectileConfigValidator::HasAnyProjectileTrait(ConfigAsset));
	}

	[[nodiscard]] static bool IsProjectileTraitClass(const UClass* TraitClass)
	{
		if (!TraitClass)
		{
			return false;
		}
		if (TraitClass->IsChildOf(UProjectileCoreTrait::StaticClass())
			|| TraitClass->IsChildOf(UProjectileBallisticsTrait::StaticClass())
			|| TraitClass->IsChildOf(UProjectileStickyTrait::StaticClass())
			|| TraitClass->IsChildOf(UProjectileFXTrait::StaticClass()))
		{
			return true;
		}
		if (const UPackage* ClassPackage = TraitClass->GetOuterUPackage())
		{
			const FString PackageName = ClassPackage->GetName();
			if (PackageName.StartsWith(TEXT("/Script/GameplayMassProjectile")))
			{
				return true;
			}
		}
		return false;
	}
}

bool UProjectileConfigValidator::HasAnyProjectileTrait(const UMassEntityConfigAsset* ConfigAsset)
{
	if (!ConfigAsset)
	{
		return false;
	}

	const FMassEntityConfig& Config = ConfigAsset->GetConfig();
	for (const UMassEntityTraitBase* Trait : Config.GetTraits())
	{
		if (Trait && UE::MassProjectileEditor::Private::IsProjectileTraitClass(Trait->GetClass()))
		{
			return true;
		}
	}

	return Config.FindTrait(UProjectileCoreTrait::StaticClass()) != nullptr
		|| Config.FindTrait(UProjectileBallisticsTrait::StaticClass()) != nullptr
		|| Config.FindTrait(UProjectileStickyTrait::StaticClass()) != nullptr
		|| Config.FindTrait(UProjectileFXTrait::StaticClass()) != nullptr;
}

bool UProjectileConfigValidator::ValidateProjectileConfigAsset(const UMassEntityConfigAsset* ConfigAsset, TArray<FString>& OutErrors)
{
	if (!ConfigAsset)
	{
		OutErrors.Add(TEXT("Projectile config asset is null."));
		return false;
	}

	const FString AssetName = GetNameSafe(ConfigAsset);
	const FMassEntityConfig& Config = ConfigAsset->GetConfig();
	const int32 InitialErrorCount = OutErrors.Num();

	// 1. UProjectileCoreTrait required whenever any projectile trait is present.
	const UProjectileCoreTrait* CoreTrait = Cast<UProjectileCoreTrait>(Config.FindTrait(UProjectileCoreTrait::StaticClass()));
	if (!CoreTrait)
	{
		OutErrors.Add(FString::Printf(
			TEXT("[%s] Missing required UProjectileCoreTrait."),
			*AssetName));
	}

	// 2. Sticky FallWithInheritedVelocity requires UProjectileBallisticsTrait.
	if (const UProjectileStickyTrait* StickyTrait = Cast<UProjectileStickyTrait>(Config.FindTrait(UProjectileStickyTrait::StaticClass())))
	{
		if (StickyTrait->StickyConfig.DetachPolicy == EProjectileDetachPolicy::FallWithInheritedVelocity
			&& Config.FindTrait(UProjectileBallisticsTrait::StaticClass()) == nullptr)
		{
			OutErrors.Add(FString::Printf(
				TEXT("[%s] UProjectileStickyTrait uses DetachPolicy::FallWithInheritedVelocity, which requires UProjectileBallisticsTrait."),
				*AssetName));
		}
	}

	// 3. FX trait asset presence and NDC channel types.
	if (const UProjectileFXTrait* FXTrait = Cast<UProjectileFXTrait>(Config.FindTrait(UProjectileFXTrait::StaticClass())))
	{
		if (FXTrait->BodyMode == EProjectileBodyMode::NDCParticle && FXTrait->BodyNDC.IsNull())
		{
			OutErrors.Add(FString::Printf(
				TEXT("[%s] UProjectileFXTrait has BodyMode=NDCParticle but BodyNDC is unset."),
				*AssetName));
		}
		else if (FXTrait->BodyMode == EProjectileBodyMode::ISM && FXTrait->BodyMesh.IsNull())
		{
			OutErrors.Add(FString::Printf(
				TEXT("[%s] UProjectileFXTrait has BodyMode=ISM but BodyMesh is unset."),
				*AssetName));
		}

		auto ValidateNDCChannel = [&AssetName, &OutErrors](
			const TSoftObjectPtr<UNiagaraDataChannelAsset>& ChannelPtr,
			const TCHAR* SlotName,
			EProjectileNDCChannelKind Kind,
			const UClass* ExpectedChannelClass,
			const TCHAR* ExpectedTypeLabel)
		{
			if (ChannelPtr.IsNull())
			{
				return;
			}
			const UNiagaraDataChannelAsset* NDCAsset = ChannelPtr.LoadSynchronous();
			if (!NDCAsset || !NDCAsset->Get())
			{
				OutErrors.Add(FString::Printf(
					TEXT("[%s] UProjectileFXTrait::%s failed to load UNiagaraDataChannelAsset '%s'."),
					*AssetName,
					SlotName,
					*ChannelPtr.ToString()));
				return;
			}
			if (!NDCAsset->Get()->IsA(ExpectedChannelClass))
			{
				OutErrors.Add(FString::Printf(
					TEXT("[%s] UProjectileFXTrait::%s ('%s') must use %s, but uses %s."),
					*AssetName,
					SlotName,
					*GetNameSafe(NDCAsset),
					ExpectedTypeLabel,
					*GetNameSafe(NDCAsset->Get()->GetClass())));
				return;
			}

			if (const auto* GameplayBurst{Cast<UNiagaraDataChannel_GameplayBurst>(NDCAsset->Get())};
				GameplayBurst && GameplayBurst->GetGridCellSize().GetMin() <= 0.0)
			{
				OutErrors.Add(FString::Printf(TEXT("[%s] %s requires positive GameplayBurst CellSize."), *AssetName, SlotName));
			}

			const auto Variables{NDCAsset->Get()->GetVariables()};
			for (const auto& Required : UE::MassProjectileEditor::RequiredNDCVariables(Kind))
			{
				const auto* Actual{Variables.FindByPredicate([&Required](const FNiagaraDataChannelVariable& Var)
				{
					return Var.GetName() == Required.GetName();
				})};
				if (!Actual || Actual->GetType() != Required.GetType())
				{
					OutErrors.Add(FString::Printf(TEXT("[%s] %s requires %s (%s), found %s."),
						*AssetName, SlotName, *Required.GetName().ToString(), *Required.GetType().GetName(),
						Actual ? *Actual->GetType().GetName() : TEXT("no matching variable")));
				}
			}
		};

		ValidateNDCChannel(FXTrait->ImpactNDC, TEXT("ImpactNDC"), EProjectileNDCChannelKind::Impact, UNiagaraDataChannel_GameplayBurst::StaticClass(), TEXT("UNiagaraDataChannel_GameplayBurst"));
		ValidateNDCChannel(FXTrait->TrailNDC, TEXT("TrailNDC"), EProjectileNDCChannelKind::Trail, UNiagaraDataChannel_Global::StaticClass(), TEXT("UNiagaraDataChannel_Global"));
		ValidateNDCChannel(FXTrait->BodyNDC, TEXT("BodyNDC"), EProjectileNDCChannelKind::Body, UNiagaraDataChannel_Global::StaticClass(), TEXT("UNiagaraDataChannel_Global"));

		const auto ValidateReader = [&](const TSoftObjectPtr<UNiagaraSystem>& Ref, const TCHAR* Slot)
		{
			if (Ref.IsNull()) return;
			const UNiagaraSystem* System{Ref.LoadSynchronous()};
			if (!System)
			{
				OutErrors.Add(FString::Printf(TEXT("[%s] Failed to load %s '%s'."), *AssetName, Slot, *Ref.ToString()));
			}
			else if (System->GetNumEmitters() == 0)
			{
				OutErrors.Add(FString::Printf(TEXT("[%s] %s '%s' has no emitters."), *AssetName, Slot, *Ref.ToString()));
			}
		};
		if (FXTrait->BodyMode == EProjectileBodyMode::NDCParticle)
		{
			ValidateReader(FXTrait->BodyNDCSystem, TEXT("BodyNDCSystem"));
		}
		if (!FXTrait->TrailNDCSystem.IsNull() && FXTrait->TrailNDC.IsNull())
		{
			OutErrors.Add(FString::Printf(TEXT("[%s] TrailNDCSystem requires a TrailNDC."), *AssetName));
		}
		ValidateReader(FXTrait->TrailNDCSystem, TEXT("TrailNDCSystem"));
	}

	// 4. Forward per-trait IsDataValid (automatically catches UProjectileGASEffectTrait no-cues rule without a hard GAS dependency).
	for (const UMassEntityTraitBase* Trait : Config.GetTraits())
	{
		if (!Trait)
		{
			continue;
		}
		FDataValidationContext TraitContext;
		const EDataValidationResult TraitResult = Trait->IsDataValid(TraitContext);
		if (TraitResult == EDataValidationResult::Invalid || TraitContext.GetNumErrors() > 0)
		{
			TArray<FText> Warnings;
			TArray<FText> Errors;
			TraitContext.SplitIssues(Warnings, Errors);
			if (Errors.IsEmpty())
			{
				OutErrors.Add(FString::Printf(
					TEXT("[%s] Trait '%s' failed IsDataValid."),
					*AssetName,
					*GetNameSafe(Trait)));
			}
			else
			{
				for (const FText& ErrText : Errors)
				{
					OutErrors.Add(FString::Printf(
						TEXT("[%s] %s"),
						*AssetName,
						*ErrText.ToString()));
				}
			}
		}
	}

	return OutErrors.Num() == InitialErrorCount;
}

bool UProjectileConfigValidator::CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const
{
	const UMassEntityConfigAsset* ConfigAsset = Cast<UMassEntityConfigAsset>(InObject);
	return UE::MassProjectileEditor::Private::IsProjectileConfig(ConfigAsset);
}

EDataValidationResult UProjectileConfigValidator::ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& Context)
{
	const UMassEntityConfigAsset* ConfigAsset = Cast<UMassEntityConfigAsset>(InAsset);
	if (!UE::MassProjectileEditor::Private::IsProjectileConfig(ConfigAsset))
	{
		return EDataValidationResult::NotValidated;
	}

	TArray<FString> Errors;
	if (!ValidateProjectileConfigAsset(ConfigAsset, Errors))
	{
		for (const FString& Err : Errors)
		{
			AssetFails(InAsset, FText::FromString(Err));
		}
		return EDataValidationResult::Invalid;
	}

	AssetPasses(InAsset);
	return EDataValidationResult::Valid;
}
