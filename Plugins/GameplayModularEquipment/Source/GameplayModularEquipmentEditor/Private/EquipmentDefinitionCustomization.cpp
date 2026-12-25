#include "EquipmentDefinitionCustomization.h"

#include "Containers/UnrealString.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "PropertyHandle.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EquipmentDefinitionCustomization"

TSharedRef<IDetailCustomization> FEquipmentDefinitionCustomization::MakeInstance()
{
	return MakeShared<FEquipmentDefinitionCustomization>();
}

void FEquipmentDefinitionCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	CachedDetailLayout = &DetailLayout;

	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailLayout.GetObjectsBeingCustomized(Objects);
	if (Objects.Num() != 1)
	{
		return;
	}

	const UEquipmentDefinition* Definition = Cast<UEquipmentDefinition>(Objects[0].Get());
	if (!Definition)
	{
		return;
	}

	const TSharedPtr<IPropertyHandle> ComponentsHandle = DetailLayout.GetProperty(
		GET_MEMBER_NAME_CHECKED(UEquipmentDefinition, Components),
		UEquipmentDefinition::StaticClass());
	if (ComponentsHandle.IsValid())
	{
		ComponentsHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FEquipmentDefinitionCustomization::OnComponentsChanged));
		ComponentsHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FEquipmentDefinitionCustomization::OnComponentsChanged));
	}

	IDetailCategoryBuilder& Category = DetailLayout.EditCategory(
		TEXT("GlobalSystemResolution"),
		LOCTEXT("GlobalSystemResolutionCategory", "Equipment Systems"),
		ECategoryPriority::Uncommon);

	const auto PresetHandle{ DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UEquipmentDefinition, LocalSystemPreset)) };
	if (PresetHandle->IsValidHandle())
	{
		PresetHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FEquipmentDefinitionCustomization::OnComponentsChanged));
	}
	if (const auto* Preset{ Definition->LocalSystemPreset.Get() })
	{
		TArray<FGameplayTag> Stages;
		for (const auto& Entry : Preset->Steps) { Stages.AddUnique(Entry.StageTag); }
		for (const FGameplayTag Stage : Stages)
		{
			const bool bReverse{ FEquipmentLocalStageTraits::Resolve(Stage).bReverseOrder };
			for (int32 Position{}; Position < Preset->Steps.Num(); ++Position)
			{
				const int32 Index{ bReverse ? Preset->Steps.Num() - Position - 1 : Position };
				const auto& Step{ Preset->Steps[Index] };
				if (Step.StageTag != Stage) { continue; }
				TArray<int32> Bindings;
				const bool bAvailable{ Step.Bind(*Definition, Bindings) };
				TArray<FString> Arguments;
				TArray<FEquipmentLocalRequirement> Requirements;
				if (bAvailable) { Step.System.Get().DescribeInputs(Requirements); }
				for (int32 Input{}; Input < Bindings.Num(); ++Input)
				{
					const int32 Binding{ Bindings[Input] };
					const auto& Requirement{ Requirements[Input] };
					if (Requirement.Selector.Scope != EEquipmentSelectorScope::DeclaringNode)
					{
						const auto* Label{ Requirement.Selector.Scope == EEquipmentSelectorScope::ExecutionHost
							? TEXT("Execution host") : TEXT("Effective in partition") };
						Arguments.Add(FString::Printf(TEXT("%s / %s (bound on attachment)"), Label, *GetNameSafe(Requirement.Type)));
						continue;
					}
					if (Binding == INDEX_NONE)
					{
						Arguments.Add(LOCTEXT("OptionalInput", "optional input absent").ToString());
						continue;
					}
					const auto View{ Definition->GetComponentAt(Binding) };
					const auto* Model{ View->GetLocalReadModelType() };
					Arguments.Add(FString::Printf(TEXT("[%d] %s / %s / %s"), Binding,
						*GetNameSafe(View.GetScriptStruct()), *View->GetComponentId().ToString(),
						Model ? *Model->GetName() : TEXT("presence")));
				}
				const FText Status{ !bAvailable ? LOCTEXT("Skipped", "Skipped (missing input or incompatible step)")
					: Arguments.IsEmpty() ? LOCTEXT("Bound", "Ready") : FText::FromString(FString::Join(Arguments, TEXT(", "))) };
				Category.AddCustomRow(LOCTEXT("LocalSystems", "Local systems"))
					.WholeRowContent()
					[
						SNew(STextBlock)
						.AutoWrapText(true)
						.Text(FText::Format(LOCTEXT("LocalStep", "{0} / Step {1} / {2}  {3}"),
							FText::FromName(Stage.GetTagName()), FText::AsNumber(Index + 1),
							FText::FromString(GetNameSafe(Step.System.GetScriptStruct())), Status))
					];
			}
		}
	}

	const UEquipmentGlobalSystemRegistry* Registry = UEquipmentGlobalSystemRegistry::Get();
	const int32 NumComponents = Definition->GetNumComponents();
	if (NumComponents == 0)
	{
		Category.AddCustomRow(LOCTEXT("NoComponentsFilter", "No Components"))
			.WholeRowContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoComponentsText", "No components configured."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	for (int32 Index = 0; Index < NumComponents; ++Index)
	{
		const TConstStructView<FEquipmentComponent> CompView = Definition->GetComponentAt(Index);
		if (!CompView.IsValid())
		{
			Category.AddCustomRow(LOCTEXT("InvalidComponentFilter", "Invalid Component"))
				.NameContent()
				[
					SNew(STextBlock)
					.Text(FText::Format(LOCTEXT("CompIndexName", "[{0}] <Unset>"), FText::AsNumber(Index)))
				]
				.ValueContent()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("InvalidComponentValue", "Empty component entry"))
					.ColorAndOpacity(FLinearColor::Red)
				];
			continue;
		}

		const UScriptStruct* CompStruct = CompView.GetScriptStruct();
		const FEquipmentComponent* Comp = CompView.GetPtr();
		const bool bRequiresGlobalSystem{ !Comp || Comp->RequiresGlobalSystem() };
		const UEquipmentGlobalSystem* GlobalSystem{ Registry ? Registry->FindGlobalSystemFor(CompStruct, bRequiresGlobalSystem) : nullptr };
		const UScriptStruct* RepStateType = Comp ? Comp->GetReplicatedStateType() : nullptr;
		const UScriptStruct* LocalStateType = Comp ? Comp->GetLocalStateType() : nullptr;

		const FText NameText = FText::Format(
			Comp && Comp->GetSingletonFamily() ? LOCTEXT("SingletonRowName", "[{0}] {1} [Singleton]") : LOCTEXT("CompRowName", "[{0}] {1}"),
			FText::AsNumber(Index),
			FText::FromString(CompStruct->GetName()));

		const FText ValueText = GlobalSystem
			? FText::Format(
				LOCTEXT("CompRowValueResolved", "{0} (prio {1}) | Rep: {2} | Local: {3}"),
				FText::FromString(GlobalSystem->GetClass()->GetName()),
				FText::AsNumber(GlobalSystem->GetPriority()),
				FText::FromString(RepStateType ? RepStateType->GetName() : TEXT("none")),
				FText::FromString(LocalStateType ? LocalStateType->GetName() : TEXT("none")))
			: FText::Format(
				bRequiresGlobalSystem
					? LOCTEXT("CompRowValueMissing", "<no global system> | Rep: {0} | Local: {1}")
					: LOCTEXT("CompRowValueDataOnly", "Data only | Rep: {0} | Local: {1}"),
				FText::FromString(RepStateType ? RepStateType->GetName() : TEXT("none")),
				FText::FromString(LocalStateType ? LocalStateType->GetName() : TEXT("none")));

		Category.AddCustomRow(NameText)
			.NameContent()
			[
				SNew(STextBlock)
				.Text(NameText)
			]
			.ValueContent()
			.MinDesiredWidth(350.0f)
			[
				SNew(STextBlock)
				.Text(ValueText)
				.ColorAndOpacity((GlobalSystem || !bRequiresGlobalSystem) ? FSlateColor::UseForeground() : FSlateColor(FLinearColor::Red))
			];
	}
}

void FEquipmentDefinitionCustomization::OnComponentsChanged()
{
	if (CachedDetailLayout)
	{
		CachedDetailLayout->ForceRefreshDetails();
	}
}

#undef LOCTEXT_NAMESPACE
