#include "EquipmentDefinition.h"

#include "Containers/Set.h"

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentLocalValues.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentTypes.h"
#include "StructUtils/StructView.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectBaseUtility.h"

#if WITH_EDITOR
#include "EquipmentResourceBinding.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentDefinition)

const FPrimaryAssetType UEquipmentDefinition::PrimaryAssetType(TEXT("EquipmentDefinition"));

#if WITH_EDITOR
void UEquipmentDefinition::ValidateComponentAt(int32 Index, FDataValidationContext& Context) const
{
	const auto Entry{ GetComponentAt(Index) };
	if (const auto* Component{ Entry.GetPtr() })
	{
		Component->ValidateComponent(Index, Context);
		if (const auto* Type{ Component->GetLocalReadModelType() }; Type &&
			(!Type->IsChildOf(FEquipmentLocalReadModel::StaticStruct()) || !UE::Equipment::Local::ValidType(Type)))
		{
			Context.AddError(INVTEXT("Local read models must contain values only."));
		}
		if (const auto* Registry{ UEquipmentGlobalSystemRegistry::Get() })
		{
			if (const auto* System{ Registry->FindGlobalSystemFor(Entry.GetScriptStruct(), false) })
			{
				System->ValidateBinding(*this, Index, Context);
			}
		}
	}
}

UEquipmentDefinition::FOnValidateEquipmentDefinition& UEquipmentDefinition::OnValidateDefinition()
{
	static FOnValidateEquipmentDefinition Validators;
	return Validators;
}
#endif

TConstStructView<FEquipmentComponent> UEquipmentDefinition::GetComponentAt(const int32 Index) const
{
	if (!Components.IsValidIndex(Index) || !Components[Index].IsValid())
	{
		return TConstStructView<FEquipmentComponent>();
	}
	return TConstStructView<FEquipmentComponent>(Components[Index]);
}

FName UEquipmentDefinition::GetComponentPersistenceId(const int32 Index) const
{
	const auto View{ GetComponentAt(Index) };
	const FEquipmentComponent* Component{ View.GetPtr() };
	if (!Component || Component->GetStatePersistence() == EEquipmentStatePersistence::None)
	{
		return NAME_None;
	}
	const FName Id{ Component->GetPersistenceId() };
	return Id.IsNone() ? View.GetScriptStruct()->GetFName() : Id;
}

int32 UEquipmentDefinition::FindPersistentComponentIndex(const FSoftObjectPath& ComponentType, const FName PersistenceId) const
{
	if (PersistenceId.IsNone())
	{
		return INDEX_NONE;
	}

	int32 Match{ INDEX_NONE };
	for (int32 Index{ 0 }; Index < Components.Num(); ++Index)
	{
		const auto View{ GetComponentAt(Index) };
		if (!View.IsValid() || FSoftObjectPath(View.GetScriptStruct()) != ComponentType
			|| GetComponentPersistenceId(Index) != PersistenceId)
		{
			continue;
		}
		if (Match != INDEX_NONE)
		{
			return INDEX_NONE;
		}
		Match = Index;
	}
	return Match;
}

int32 UEquipmentDefinition::ResolveComponentIndex(const UScriptStruct* ComponentType, const FEquipmentComponentSelector& Selector) const
{
	if (!ComponentType) { return INDEX_NONE; }
	if (Selector.ComponentId.IsNone()) { return FindComponentIndex(ComponentType, Selector.Occurrence); }

	int32 Match{ INDEX_NONE };
	for (int32 Index{}; Index < Components.Num(); ++Index)
	{
		const auto View{ GetComponentAt(Index) };
		if (View.IsValid() && View.GetScriptStruct()->IsChildOf(ComponentType)
			&& View->GetComponentId() == Selector.ComponentId)
		{
			if (Match != INDEX_NONE) { return INDEX_NONE; }
			Match = Index;
		}
	}
	return Match;
}

int32 UEquipmentDefinition::FindComponentIndex(const UScriptStruct* ComponentType, const int32 Occurrence) const
{
	if (!ComponentType || Occurrence < 0)
	{
		return INDEX_NONE;
	}

	int32 MatchCount = 0;
	for (int32 Index = 0; Index < Components.Num(); ++Index)
	{
		const UScriptStruct* ScriptStruct = Components[Index].GetScriptStruct();
		if (ScriptStruct && ScriptStruct->IsChildOf(ComponentType))
		{
			if (MatchCount == Occurrence)
			{
				return Index;
			}
			++MatchCount;
		}
	}

	return INDEX_NONE;
}

FPrimaryAssetId UEquipmentDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

#if WITH_EDITOR
void UEquipmentDefinition::ValidateComponentSelector(FDataValidationContext& Context, const FString& FieldPath,
	const UScriptStruct* ComponentType, const FEquipmentComponentSelector& Selector) const
{
	if (!Selector.IsValid())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("%s has a negative component occurrence."), *FieldPath)));
	}
	else if (Selector.ComponentId.IsNone())
	{
		if (FindComponentIndex(ComponentType, 1) != INDEX_NONE)
		{
			Context.AddWarning(FText::FromString(FString::Printf(
				TEXT("%s selects %s by occurrence among multiple candidates. Assign a ComponentId to preserve the binding on reorder."),
				*FieldPath, *GetNameSafe(ComponentType))));
		}
	}
	else if (ResolveComponentIndex(ComponentType, Selector) == INDEX_NONE)
	{
		Context.AddWarning(FText::FromString(FString::Printf(
			TEXT("%s cannot uniquely bind %s with ComponentId '%s'. This feature will be inactive."),
			*FieldPath, *GetNameSafe(ComponentType), *Selector.ComponentId.ToString())));
	}
}

void UEquipmentDefinition::ValidateResourceBinding(FDataValidationContext& Context, const FString& FieldPath,
	const FGameplayTag ResourceId, const bool bRequireReload) const
{
	if (!ResourceId.IsValid() && !bRequireReload)
	{
		return;
	}
	const auto* Registry{ UEquipmentGlobalSystemRegistry::Get() };
	const auto Match{ UE::Equipment::Private::FResourceBinding::Find(*this, ResourceId,
		[Registry](int32, FConstStructView Data)
		{
			return Registry ? Registry->FindGlobalSystemFor(Data.GetScriptStruct(), /*bWarnIfMissing=*/false) : nullptr;
		}) };
	const FString Label{ ResourceId.IsValid() ? ResourceId.ToString() : TEXT("primary resource") };
	if (Match.DuplicateIndex != INDEX_NONE)
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("%s matches both Components[%d] and Components[%d] for '%s'. Assign unique resource IDs."),
			*FieldPath, Match.Index, Match.DuplicateIndex, *Label)));
	}
	else if (!Match.GlobalSystem)
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("%s has no matching resource for '%s' on this definition."), *FieldPath, *Label)));
	}
	else if (bRequireReload && (!Match.GlobalSystem->AsReloadHandler()
		|| !Match.GlobalSystem->AsReloadHandler()->SupportsReloadBinding(GetComponentAt(Match.Index))))
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("%s selects Components[%d] ('%s'), which cannot be manually reloaded."), *FieldPath, Match.Index, *Label)));
	}
}

EDataValidationResult UEquipmentDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	auto MarkInvalid = [&Result]()
	{
		Result = EDataValidationResult::Invalid;
	};

	TSet<FGameplayTag> SlotTags;
	for (const auto& Slot : AttachmentSlots)
	{
		if (!Slot.SlotTag.IsValid() || SlotTags.Contains(Slot.SlotTag) || (Slot.bRequired && Slot.DefaultPart.IsNull()))
		{
			Context.AddError(FText::FromString(TEXT("Attachment slots need unique valid tags and a default when required.")));
			MarkInvalid();
		}
		SlotTags.Add(Slot.SlotTag);
		if (!Slot.DefaultPart.IsNull())
		{
			const auto* Part{ Slot.DefaultPart.LoadSynchronous() };
			if (!Part || Part == this || Part->PartRole == EEquipmentPartRole::RootOrStandalone
				|| (!Slot.AllowedPartQuery.IsEmpty() && !Slot.AllowedPartQuery.Matches(Part->PartTags)))
			{
				Context.AddError(FText::FromString(TEXT("Incompatible default attachment.")));
				MarkInvalid();
			}
		}
	}
	if (PartRole == EEquipmentPartRole::RootOrStandalone && AllowedSlotTags.IsEmpty())
	{
		Context.AddWarning(FText::FromString(TEXT("AllowedSlotTags is empty; this definition cannot be placed into any slot automatically.")));
	}

	if (WieldingRule.bWieldable)
	{
		if (!WieldingRule.PreferredWieldingPoint.IsValid())
		{
			Context.AddError(FText::FromString(TEXT("WieldingRule.bWieldable is true, so PreferredWieldingPoint must be valid.")));
			MarkInvalid();
		}

		if (WieldingRule.EquipDuration < 0.0f)
		{
			Context.AddError(FText::FromString(TEXT("WieldingRule.EquipDuration must be >= 0.")));
			MarkInvalid();
		}

		if (WieldingRule.UnequipDuration < 0.0f)
		{
			Context.AddError(FText::FromString(TEXT("WieldingRule.UnequipDuration must be >= 0.")));
			MarkInvalid();
		}

		if (WieldingRule.PreferredWieldingPoint.IsValid()
			&& WieldingRule.AdditionalOccupiedPoints.HasTagExact(WieldingRule.PreferredWieldingPoint))
		{
			Context.AddError(FText::FromString(TEXT("WieldingRule.AdditionalOccupiedPoints must not include PreferredWieldingPoint.")));
			MarkInvalid();
		}

		if (WieldingRule.PreferredWieldingPoint.IsValid()
			&& WieldingRule.AlternateWieldingPoints.HasTagExact(WieldingRule.PreferredWieldingPoint))
		{
			Context.AddWarning(FText::FromString(TEXT("WieldingRule.AlternateWieldingPoints duplicates PreferredWieldingPoint.")));
		}
	}

	const UEquipmentGlobalSystemRegistry* Registry = UEquipmentGlobalSystemRegistry::Get();
	TMap<const UScriptStruct*, int32> SingletonFamilies;

	for (int32 Index = 0; Index < Components.Num(); ++Index)
	{
		const TInstancedStruct<FEquipmentComponent>& Entry = Components[Index];
		if (!Entry.IsValid())
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("Components[%d] is empty or invalid."), Index)));
			MarkInvalid();
			continue;
		}

		const UScriptStruct* ComponentStruct = Entry.GetScriptStruct();
		const FEquipmentComponent* Component{ Entry.GetPtr<FEquipmentComponent>() };
		if (const auto* Family{ Component ? Component->GetSingletonFamily() : nullptr })
		{
			if (const auto* First{ SingletonFamilies.Find(Family) })
			{
				Context.AddError(FText::FromString(FString::Printf(
					TEXT("Components[%d] and Components[%d] both belong to singleton family %s."),
					*First, Index, *Family->GetName())));
				MarkInvalid();
			}
			else
			{
				SingletonFamilies.Add(Family, Index);
			}
		}
		if (Component && Component->RequiresGlobalSystem() && Registry && !Registry->FindGlobalSystemFor(ComponentStruct))
		{
			Context.AddWarning(FText::FromString(FString::Printf(
				TEXT("Components[%d] (%s) has no resolvable UEquipmentGlobalSystem."),
				Index,
				*GetNameSafe(ComponentStruct))));
		}

		if (Component)
		{
			const FName AuthoredId{ Component->GetComponentId() };
			if (!AuthoredId.IsNone())
			{
				for (int32 Other{}; Other < Index; ++Other)
				{
					const auto Candidate{ GetComponentAt(Other) };
					if (Candidate.IsValid() && Candidate.GetScriptStruct() == ComponentStruct && Candidate->GetComponentId() == AuthoredId)
					{
						Context.AddError(FText::FromString(FString::Printf(
							TEXT("Components[%d] and Components[%d] (%s) share ComponentId '%s'."),
							Other, Index, *GetNameSafe(ComponentStruct), *AuthoredId.ToString())));
						break;
					}
				}
			}
			if (Component->GetStatePersistence() != EEquipmentStatePersistence::None)
			{
				const FName Id{ GetComponentPersistenceId(Index) };
				if (FindPersistentComponentIndex(FSoftObjectPath(ComponentStruct), Id) != Index)
				{
					Context.AddError(FText::FromString(FString::Printf(
						TEXT("Components[%d] (%s) has duplicate persistence ID '%s'. Assign distinct IDs within this type."),
						Index, *GetNameSafe(ComponentStruct), *Id.ToString())));
				}
			}
			ValidateComponentAt(Index, Context);
		}
	}

	if (LocalSystemPreset)
	{
		LocalSystemPreset->ValidateSchedule(Context, this);
	}
	OnValidateDefinition().Broadcast(*this, Context);

	if (Context.GetNumErrors() > 0)
	{
		Result = EDataValidationResult::Invalid;
	}
	else if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif // WITH_EDITOR
