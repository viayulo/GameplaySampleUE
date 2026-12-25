#include "ProjectileGASEffectTrait.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "ProjectileGASLog.h"
#include "StructUtils/SharedStruct.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif

void UProjectileGASEffectTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(&World);
	if (!ensure(EntitySubsystem))
	{
		UE_LOG(LogMassProjectileGAS, Error, TEXT("UProjectileGASEffectTrait::BuildTemplate failed: UMassEntitySubsystem missing."));
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	const FConstSharedStruct SharedConfig = EntityManager.GetOrCreateConstSharedFragment(EffectConfig);
	BuildContext.AddConstSharedFragment(SharedConfig);
}

bool UProjectileGASEffectTrait::ValidateGameplayEffectHasNoCues(const UGameplayEffect* EffectDef, FString* OutError)
{
	if (!EffectDef)
	{
		return true;
	}

	if (!EffectDef->GameplayCues.IsEmpty())
	{
		if (OutError)
		{
			*OutError = FString::Printf(
				TEXT("GameplayEffect '%s' contains %d GameplayCue entry(ies). Projectile damage GameplayEffects must not carry GameplayCues."),
				*GetNameSafe(EffectDef),
				EffectDef->GameplayCues.Num());
		}
		return false;
	}

	return true;
}

bool UProjectileGASEffectTrait::ValidateEffects(TArray<FString>& OutErrors) const
{
	bool bAllValid = true;
	auto CheckClass = [&OutErrors, &bAllValid](const TSubclassOf<UGameplayEffect>& EffectClass)
	{
		if (!EffectClass)
		{
			return;
		}
		if (const UGameplayEffect* CDO = EffectClass->GetDefaultObject<UGameplayEffect>())
		{
			FString ErrorMsg;
			if (!ValidateGameplayEffectHasNoCues(CDO, &ErrorMsg))
			{
				OutErrors.Add(MoveTemp(ErrorMsg));
				bAllValid = false;
			}
		}
	};

	CheckClass(EffectConfig.ImpactEffectClass);
	CheckClass(EffectConfig.DetonationEffectClass);
	CheckClass(EffectConfig.AreaEnterEffectClass);
	CheckClass(EffectConfig.AreaPulseEffectClass);
	CheckClass(EffectConfig.AreaExitEffectClass);
	for (const TSubclassOf<UGameplayEffect>& ExtraClass : EffectConfig.AdditionalEffectClasses)
	{
		CheckClass(ExtraClass);
	}

	return bAllValid;
}

#if WITH_EDITOR
EDataValidationResult UProjectileGASEffectTrait::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	TArray<FString> Errors;
	if (!ValidateEffects(Errors))
	{
		for (const FString& Err : Errors)
		{
			Context.AddError(FText::FromString(Err));
		}
		Result = EDataValidationResult::Invalid;
	}
	else if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}
	return Result;
}
#endif
