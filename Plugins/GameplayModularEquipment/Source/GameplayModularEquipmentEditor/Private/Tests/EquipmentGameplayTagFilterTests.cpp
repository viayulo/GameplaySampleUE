#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentReloadTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStatTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagsManager.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Templates/SharedPointer.h"
#include "Trigger/TriggerMode_Instant.h"
#include "Trigger/TriggerMode_Safety.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace
{
	TSharedPtr<IPropertyHandle> FindPropertyHandle(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FName PropertyName)
	{
		for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
		{
			if (const TSharedPtr<IPropertyHandle> Handle{ Node->CreatePropertyHandle() };
				Handle.IsValid() && Handle->GetProperty() && Handle->GetProperty()->GetFName() == PropertyName)
			{
				return Handle;
			}
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, /*bInIgnoreVisibility=*/true);
			if (const TSharedPtr<IPropertyHandle> Found{ FindPropertyHandle(Children, PropertyName) }; Found.IsValid())
			{
				return Found;
			}
		}
		return nullptr;
	}
} // namespace

BEGIN_DEFINE_SPEC(FEquipmentCoreGameplayTagFiltersSpec, "Equipment.Core.Editor.GameplayTagFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentCoreGameplayTagFiltersSpec)

void FEquipmentCoreGameplayTagFiltersSpec::Define()
{
	It("registers explicit native root tags that narrow filtered root queries", [this]()
	{
		const UGameplayTagsManager& TagsManager{ UGameplayTagsManager::Get() };
		const FGameplayTag RootTags[]
		{
			EquipmentTags::WieldingPoint,
			EquipmentTags::HolsterPoint,
			EquipmentTags::Slot,
			EquipmentTags::AttachSlot,
			EquipmentTags::Part,
			EquipmentTags::Resource,
			EquipmentTags::Muzzle,
			EquipmentTags::Event,
			EquipmentTags::Telemetry,
			EquipmentTags::ReloadStage,
			EquipmentTags::Interaction_Reload,
			EquipmentTags::ReloadObject,
			EquipmentTags::Stat,
			EquipmentTags::Stage,
			EquipmentTags::Action,
			EquipmentTags::Input
		};

		for (const FGameplayTag& RootTag : RootTags)
		{
			const FString TagString{ RootTag.ToString() };
			if (!TestTrue(TagString + TEXT(" is valid"), RootTag.IsValid()))
			{
				continue;
			}

			TArray<TSharedPtr<FGameplayTagNode>> FilteredRoots;
			TagsManager.GetFilteredGameplayRootTags(TagString, FilteredRoots);
			if (TestEqual(TagString + TEXT(" resolves to a single filtered root"), FilteredRoots.Num(), 1))
			{
				TestEqual(TagString + TEXT(" filtered root matches tag"),
					FilteredRoots[0]->GetCompleteTagName(), RootTag.GetTagName());
			}
		}

		TArray<TSharedPtr<FGameplayTagNode>> AttachPointRoots;
		TagsManager.GetFilteredGameplayRootTags(TEXT("Equipment.WieldingPoint,Equipment.HolsterPoint"), AttachPointRoots);
		if (TestEqual(TEXT("Composite attach point filter resolves two roots"), AttachPointRoots.Num(), 2))
		{
			TestEqual(TEXT("First attach point root"),
				AttachPointRoots[0]->GetCompleteTagName(), EquipmentTags::WieldingPoint.GetTag().GetTagName());
			TestEqual(TEXT("Second attach point root"),
				AttachPointRoots[1]->GetCompleteTagName(), EquipmentTags::HolsterPoint.GetTag().GetTagName());
		}
	});

	It("declares expected gameplay tag category metadata on core, GAS, and XR properties", [this]()
	{
		struct FExpectedPropertyFilter
		{
			const UStruct* Owner;
			const TCHAR* PropertyName;
			const TCHAR* MetaKey;
			const TCHAR* ExpectedValue;
		};

		const FExpectedPropertyFilter CoreChecks[]
		{
			{ FEquipmentInputRouteTarget::StaticStruct(), TEXT("WieldingPointTag"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentInputRouteTarget::StaticStruct(), TEXT("EquipmentActionTag"), TEXT("Categories"), TEXT("EquipmentAction") },
			{ FEquipmentInputRouteRule::StaticStruct(), TEXT("InputTag"), TEXT("Categories"), TEXT("Input") },
			{ FEquipmentInputRouteRule::StaticStruct(), TEXT("OccupiedPointsQuery"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentEvent::StaticStruct(), TEXT("EventTag"), TEXT("Categories"), TEXT("Equipment.Event") },
			{ FEquipmentWieldingRule::StaticStruct(), TEXT("PreferredWieldingPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentWieldingRule::StaticStruct(), TEXT("AlternateWieldingPoints"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentWieldingRule::StaticStruct(), TEXT("AdditionalOccupiedPoints"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentWieldingRule::StaticStruct(), TEXT("HolsterPoint"), TEXT("Categories"), TEXT("Equipment.HolsterPoint") },
			{ FEquipmentSlotConfig::StaticStruct(), TEXT("SlotTag"), TEXT("Categories"), TEXT("Equipment.Slot") },
			{ FEquipmentSlotConfig::StaticStruct(), TEXT("HolsterPointOverride"), TEXT("Categories"), TEXT("Equipment.HolsterPoint") },
			{ FEquipmentAttachTargetConfig::StaticStruct(), TEXT("PointTag"), TEXT("Categories"), TEXT("Equipment.WieldingPoint,Equipment.HolsterPoint") },
			{ UEquipmentDefinition::StaticClass(), TEXT("PartTags"), TEXT("Categories"), TEXT("Equipment.Part") },
			{ UEquipmentDefinition::StaticClass(), TEXT("BlockedAttachSlotTags"), TEXT("Categories"), TEXT("AttachSlot") },
			{ UEquipmentDefinition::StaticClass(), TEXT("AllowedSlotTags"), TEXT("Categories"), TEXT("Equipment.Slot") },
			{ FEquipmentAttachmentSlotConfig::StaticStruct(), TEXT("SlotTag"), TEXT("Categories"), TEXT("AttachSlot") },
			{ FEquipmentAttachmentSlotConfig::StaticStruct(), TEXT("AllowedPartQuery"), TEXT("Categories"), TEXT("Equipment.Part") },
			{ FEquipmentAttachPartParams::StaticStruct(), TEXT("AttachSlotTag"), TEXT("Categories"), TEXT("AttachSlot") },
			{ FEquipmentAttachedPartRecord::StaticStruct(), TEXT("AttachSlotTag"), TEXT("Categories"), TEXT("AttachSlot") },
			{ FEquipmentDefaultLoadoutEntry::StaticStruct(), TEXT("SlotTag"), TEXT("Categories"), TEXT("Equipment.Slot") },
			{ FEquipmentDefaultLoadoutEntry::StaticStruct(), TEXT("PreferredWieldingPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentSnapshotEntry::StaticStruct(), TEXT("SlotTag"), TEXT("Categories"), TEXT("Equipment.Slot") },
			{ FEquipmentSnapshotEntry::StaticStruct(), TEXT("WieldingPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentSnapshotEntry::StaticStruct(), TEXT("ActiveModuleSlotPath"), TEXT("Categories"), TEXT("AttachSlot") },
			{ FEquipmentAddParams::StaticStruct(), TEXT("SlotTag"), TEXT("Categories"), TEXT("Equipment.Slot") },
			{ FEquipmentAddParams::StaticStruct(), TEXT("PreferredWieldingPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint") },
			{ FEquipmentReloadBinding::StaticStruct(), TEXT("EquipmentActionTag"), TEXT("Categories"), TEXT("EquipmentAction") },
			{ FEquipmentReloadBinding::StaticStruct(), TEXT("ResourceIdTag"), TEXT("Categories"), TEXT("Equipment.Resource") },
			{ FEquipmentReloadBinding::StaticStruct(), TEXT("InteractionTag"), TEXT("Categories"), TEXT("Equipment.Interaction.Reload") },
			{ FEquipmentReloadStageDefinition::StaticStruct(), TEXT("StageTag"), TEXT("Categories"), TEXT("Equipment.ReloadStage") },
			{ FEquipmentReloadStageDefinition::StaticStruct(), TEXT("InteractionTag"), TEXT("Categories"), TEXT("Equipment.Interaction.Reload") },
			{ FEquipmentReloadStageDefinition::StaticStruct(), TEXT("FinishLoopTag"), TEXT("Categories"), TEXT("Equipment.Interaction.Reload") },
			{ FEquipmentShotSettings::StaticStruct(), TEXT("MuzzleChannelTag"), TEXT("Categories"), TEXT("Equipment.Muzzle") },
			{ FEquipmentStatModifier::StaticStruct(), TEXT("StatTag"), TEXT("Categories"), TEXT("Equipment.Stat") },
			{ FEquipmentLocalStep::StaticStruct(), TEXT("StageTag"), TEXT("Categories"), TEXT("Equipment.Stage") },
			{ FTriggerMode_Instant::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Categories"), TEXT("Equipment.Event") },
			{ FTriggerMode_Instant::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Categories"), TEXT("Equipment.Telemetry") },
			{ FTriggerMode_Safety::StaticStruct(), TEXT("BlockedEventTag"), TEXT("Categories"), TEXT("Equipment.Event") },
			{ FTriggerMode_Safety::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Categories"), TEXT("Equipment.Telemetry") }
		};

		const auto CheckPropertyMeta = [this](const UStruct* const Owner, const TCHAR* const PropertyName,
			const TCHAR* const MetaKey, const TCHAR* const ExpectedValue)
		{
			if (!TestNotNull(FString::Printf(TEXT("Owner for %s"), PropertyName), Owner))
			{
				return;
			}
			const FProperty* const Prop{ Owner->FindPropertyByName(PropertyName) };
			const FString Label{ FString::Printf(TEXT("%s::%s (%s)"), *Owner->GetName(), PropertyName, MetaKey) };
			if (!TestNotNull(Label + TEXT(" exists"), Prop))
			{
				return;
			}
			const FString Actual{ Prop->GetMetaData(MetaKey) };
			TestEqual(Label, Actual, FString{ ExpectedValue });
		};

		for (const FExpectedPropertyFilter& Check : CoreChecks)
		{
			CheckPropertyMeta(Check.Owner, Check.PropertyName, Check.MetaKey, Check.ExpectedValue);
		}

		if (const UStruct* const AbilityBase{ FindObject<UClass>(nullptr, TEXT("/Script/GameplayModularEquipmentGAS.GameplayAbility_Equipment")) })
		{
			CheckPropertyMeta(AbilityBase, TEXT("PointToCooldownTag"), TEXT("KeyCategories"), TEXT("Equipment.WieldingPoint"));
			CheckPropertyMeta(AbilityBase, TEXT("PointToCooldownTag"), TEXT("Categories"), TEXT(""));
			CheckPropertyMeta(AbilityBase, TEXT("BaseCooldownTags"), TEXT("Categories"), TEXT(""));
		}
		if (const UStruct* const ReloadAbility{ FindObject<UClass>(nullptr, TEXT("/Script/GameplayModularEquipmentGAS.GameplayAbility_EquipmentReload")) })
		{
			CheckPropertyMeta(ReloadAbility, TEXT("ReloadResourceIdTag"), TEXT("Categories"), TEXT("Equipment.Resource"));
		}
		if (const UStruct* const TriggerAbility{ FindObject<UClass>(nullptr, TEXT("/Script/GameplayModularEquipmentGAS.GameplayAbility_EquipmentTrigger")) })
		{
			CheckPropertyMeta(TriggerAbility, TEXT("TriggerLockResourceIdTag"), TEXT("Categories"), TEXT("Equipment.Resource"));
			CheckPropertyMeta(TriggerAbility, TEXT("TriggerResourceIdTag"), TEXT("Categories"), TEXT("Equipment.Resource"));
			CheckPropertyMeta(TriggerAbility, TEXT("TriggerBlockingTags"), TEXT("Categories"), TEXT(""));
		}
		if (const UStruct* const AbilityEntry{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/GameplayModularEquipmentGAS.EquipmentAbilityEntry")) })
		{
			CheckPropertyMeta(AbilityEntry, TEXT("ActionTag"), TEXT("Categories"), TEXT("EquipmentAction"));
		}
		if (const UStruct* const ReloadAnchor{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/GameplayModularEquipmentXR.EquipmentReloadAnchor")) })
		{
			CheckPropertyMeta(ReloadAnchor, TEXT("Action"), TEXT("Categories"), TEXT("Equipment.Interaction.Reload"));
			CheckPropertyMeta(ReloadAnchor, TEXT("ObjectType"), TEXT("Categories"), TEXT("Equipment.ReloadObject"));
			CheckPropertyMeta(ReloadAnchor, TEXT("WeaponType"), TEXT("Categories"), TEXT("Equipment.Part"));
		}
		if (const UStruct* const ReloadTracking{ FindObject<UClass>(nullptr, TEXT("/Script/GameplayModularEquipmentXR.EquipmentReloadTracking")) })
		{
			CheckPropertyMeta(ReloadTracking, TEXT("OffHandPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint"));
			CheckPropertyMeta(ReloadTracking, TEXT("DominantPoint"), TEXT("Categories"), TEXT("Equipment.WieldingPoint"));
		}
	});

	It("resolves Categories on routing policy handles and KeyCategories only on PointToCooldownTag keys", [this]()
	{
		FPropertyEditorModule& PropertyEditor{ FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")) };
		const UGameplayTagsManager& TagsManager{ UGameplayTagsManager::Get() };

		// 1. Verify UEquipmentInputRoutingPolicy nested property handles
		UEquipmentInputRoutingPolicy* const Policy{ NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage()) };
		FEquipmentInputRouteRule& Rule{ Policy->Rules.AddDefaulted_GetRef() };
		Rule.Targets.AddDefaulted();

		const TSharedRef<IPropertyRowGenerator> PolicyGenerator{ PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs{}) };
		PolicyGenerator->SetObjects({ Policy });

		const TSharedPtr<IPropertyHandle> RulesHandle{ FindPropertyHandle(PolicyGenerator->GetRootTreeNodes(), TEXT("Rules")) };
		if (TestTrue(TEXT("Found Rules handle"), RulesHandle.IsValid() && RulesHandle->AsArray().IsValid()))
		{
			const TSharedRef<IPropertyHandle> RuleHandle{ RulesHandle->AsArray()->GetElement(0) };
			const TSharedPtr<IPropertyHandle> InputTagHandle{ RuleHandle->GetChildHandle(TEXT("InputTag")) };
			const TSharedPtr<IPropertyHandle> QueryHandle{ RuleHandle->GetChildHandle(TEXT("OccupiedPointsQuery")) };
			const TSharedPtr<IPropertyHandle> TargetsHandle{ RuleHandle->GetChildHandle(TEXT("Targets")) };

			if (TestTrue(TEXT("Found InputTag handle"), InputTagHandle.IsValid()))
			{
				TestEqual(TEXT("InputTag handle categories"), TagsManager.GetCategoriesMetaFromPropertyHandle(InputTagHandle), FString{ TEXT("Input") });
			}
			if (TestTrue(TEXT("Found OccupiedPointsQuery handle"), QueryHandle.IsValid()))
			{
				TestEqual(TEXT("OccupiedPointsQuery handle categories"), TagsManager.GetCategoriesMetaFromPropertyHandle(QueryHandle), FString{ TEXT("Equipment.WieldingPoint") });
			}
			if (TestTrue(TEXT("Found Targets handle"), TargetsHandle.IsValid() && TargetsHandle->AsArray().IsValid()))
			{
				const TSharedRef<IPropertyHandle> TargetHandle{ TargetsHandle->AsArray()->GetElement(0) };
				const TSharedPtr<IPropertyHandle> WieldingHandle{ TargetHandle->GetChildHandle(TEXT("WieldingPointTag")) };
				const TSharedPtr<IPropertyHandle> ActionHandle{ TargetHandle->GetChildHandle(TEXT("EquipmentActionTag")) };
				if (TestTrue(TEXT("Found WieldingPointTag handle"), WieldingHandle.IsValid()))
				{
					TestEqual(TEXT("WieldingPointTag handle categories"), TagsManager.GetCategoriesMetaFromPropertyHandle(WieldingHandle), FString{ TEXT("Equipment.WieldingPoint") });
				}
				if (TestTrue(TEXT("Found EquipmentActionTag handle"), ActionHandle.IsValid()))
				{
					TestEqual(TEXT("EquipmentActionTag handle categories"), TagsManager.GetCategoriesMetaFromPropertyHandle(ActionHandle), FString{ TEXT("EquipmentAction") });
				}
			}
		}

		// 2. Verify PointToCooldownTag KeyCategories hook constrains keys only
		UClass* const ReloadAbilityClass{ FindObject<UClass>(nullptr, TEXT("/Script/GameplayModularEquipmentGAS.GameplayAbility_EquipmentReload")) };
		if (TestNotNull(TEXT("GameplayAbility_EquipmentReload class loaded"), ReloadAbilityClass))
		{
			UObject* const AbilityInstance{ NewObject<UObject>(GetTransientPackage(), ReloadAbilityClass) };
			FMapProperty* const MapProp{ CastField<FMapProperty>(ReloadAbilityClass->FindPropertyByName(TEXT("PointToCooldownTag"))) };
			if (TestNotNull(TEXT("PointToCooldownTag map property exists"), MapProp))
			{
				FScriptMapHelper MapHelper{ MapProp, MapProp->ContainerPtrToValuePtr<void>(AbilityInstance) };
				MapHelper.AddDefaultValue_Invalid_NeedsRehash();
				MapHelper.Rehash();

				const TSharedRef<IPropertyRowGenerator> AbilityGenerator{ PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs{}) };
				AbilityGenerator->SetObjects({ AbilityInstance });

				const TSharedPtr<IPropertyHandle> MapHandle{ FindPropertyHandle(AbilityGenerator->GetRootTreeNodes(), TEXT("PointToCooldownTag")) };
				if (TestTrue(TEXT("Found PointToCooldownTag handle"), MapHandle.IsValid() && MapHandle->AsMap().IsValid()))
				{
					const TSharedRef<IPropertyHandle> ValueHandle{ MapHandle->AsMap()->GetElement(0) };
					const TSharedPtr<IPropertyHandle> KeyHandle{ ValueHandle->GetKeyHandle() };
					if (TestTrue(TEXT("Found PointToCooldownTag key handle"), KeyHandle.IsValid()))
					{
						TestEqual(TEXT("PointToCooldownTag key categories"),
							TagsManager.GetCategoriesMetaFromPropertyHandle(KeyHandle), FString{ TEXT("Equipment.WieldingPoint") });
					}
					TestEqual(TEXT("PointToCooldownTag value categories remain unfiltered"),
						TagsManager.GetCategoriesMetaFromPropertyHandle(ValueHandle), FString{});
				}
			}
		}
	});
}

#endif
