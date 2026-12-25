#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimNotify_EquipmentEvent.h"
#include "Components/EquipmentComponent_Animation.h"
#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Sound.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "GameplayTagsManager.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Input/EquipmentInputConfig.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Templates/SharedPointer.h"
#include "Trigger/TriggerMode_Auto.h"
#include "Trigger/TriggerMode_AutoUnstoppable.h"
#include "Trigger/TriggerMode_Binary.h"
#include "Trigger/TriggerMode_Burst.h"
#include "Trigger/TriggerMode_ChargeAndAutoRelease.h"
#include "Trigger/TriggerMode_ChargeAndWaitForRelease.h"
#include "Trigger/TriggerMode_SemiAuto.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace
{
	TSharedPtr<IPropertyHandle> FindCommonPropertyHandle(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FName PropertyName)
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
			if (const TSharedPtr<IPropertyHandle> Found{ FindCommonPropertyHandle(Children, PropertyName) }; Found.IsValid())
			{
				return Found;
			}
		}
		return nullptr;
	}
} // namespace

BEGIN_DEFINE_SPEC(FEquipmentCommonGameplayTagFiltersSpec, "Equipment.Editor.GameplayTagFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentCommonGameplayTagFiltersSpec)

void FEquipmentCommonGameplayTagFiltersSpec::Define()
{
	It("declares expected gameplay tag category metadata on Common, UI, Projectile, and AI properties", [this]()
	{
		const auto CheckPropertyMeta = [this](const UStruct* const Owner, const TCHAR* const PropertyName,
			const TCHAR* const ExpectedCategories)
		{
			if (!TestNotNull(FString::Printf(TEXT("Owner for %s"), PropertyName), Owner))
			{
				return;
			}
			const FProperty* const Prop{ Owner->FindPropertyByName(PropertyName) };
			const FString Label{ FString::Printf(TEXT("%s::%s"), *Owner->GetName(), PropertyName) };
			if (!TestNotNull(Label + TEXT(" exists"), Prop))
			{
				return;
			}
			TestEqual(Label + TEXT(" Categories"), Prop->GetMetaData(TEXT("Categories")), FString{ ExpectedCategories });
		};

		// CommonEquipmentComponents
		CheckPropertyMeta(UAnimNotify_EquipmentEvent::StaticClass(), TEXT("EventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(UAnimNotify_EquipmentEvent::StaticClass(), TEXT("TargetWieldingPoint"), TEXT("Equipment.WieldingPoint"));
		CheckPropertyMeta(FEquipmentComponent_Animation::StaticStruct(), TEXT("AnimLayersByWieldingPoint"), TEXT("Equipment.WieldingPoint"));
		CheckPropertyMeta(FEquipmentComponent_Animation::StaticStruct(), TEXT("ReloadStageAnimations"), TEXT("Equipment.ReloadStage"));
		CheckPropertyMeta(FEquipmentComponent_Animation::StaticStruct(), TEXT("EmptyReloadStageAnimations"), TEXT("Equipment.ReloadStage"));
		CheckPropertyMeta(FEquipmentComponent_Animation::StaticStruct(), TEXT("ReloadResourceIdFilter"), TEXT("Equipment.Resource"));
		CheckPropertyMeta(FEquipmentComponent_EquipmentActor::StaticStruct(), TEXT("AttachPointOverride"), TEXT("Equipment.WieldingPoint,Equipment.HolsterPoint"));
		CheckPropertyMeta(FEquipmentComponent_EquipmentActor::StaticStruct(), TEXT("AttachEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FEquipmentComponent_Muzzle::StaticStruct(), TEXT("MuzzleChannelTag"), TEXT("Equipment.Muzzle"));
		CheckPropertyMeta(FEquipmentComponent_Resource::StaticStruct(), TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
		CheckPropertyMeta(FEquipmentComponent_Resource::StaticStruct(), TEXT("ReserveResourceTag"), TEXT(""));
		CheckPropertyMeta(FEquipmentComponent_Resource::StaticStruct(), TEXT("ChangedEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FEquipmentComponent_Resource::StaticStruct(), TEXT("EmptyEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FEquipmentComponent_Resource::StaticStruct(), TEXT("OverheatChangedEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FEquipmentComponent_Sound::StaticStruct(), TEXT("Entries"), TEXT("Equipment.Stage"));
		CheckPropertyMeta(FEquipmentComponent_Metadata::StaticStruct(), TEXT("MetadataTags"), TEXT(""));
		CheckPropertyMeta(FEquipmentComponent_Spread::StaticStruct(), TEXT("AimingTag"), TEXT(""));
		CheckPropertyMeta(FEquipmentInputActionMapping::StaticStruct(), TEXT("InputTag"), TEXT("Input"));

		// Common trigger modes
		CheckPropertyMeta(FTriggerMode_Auto::StaticStruct(), TEXT("SpoolStartEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_Auto::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_Auto::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_AutoUnstoppable::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_AutoUnstoppable::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_Binary::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_Binary::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_Burst::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_Burst::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_ChargeAndAutoRelease::StaticStruct(), TEXT("ChargeFailedEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_ChargeAndAutoRelease::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_ChargeAndAutoRelease::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_ChargeAndWaitForRelease::StaticStruct(), TEXT("ChargeReadyEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_ChargeAndWaitForRelease::StaticStruct(), TEXT("ChargeFailedEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_ChargeAndWaitForRelease::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_ChargeAndWaitForRelease::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));
		CheckPropertyMeta(FTriggerMode_SemiAuto::StaticStruct(), TEXT("TriggerEventTag"), TEXT("Equipment.Event"));
		CheckPropertyMeta(FTriggerMode_SemiAuto::StaticStruct(), TEXT("TelemetryTypeTag"), TEXT("Equipment.Telemetry"));

		// CommonEquipmentUI
		if (const UStruct* const HudComp{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentUI.EquipmentComponent_HUD")) })
		{
			CheckPropertyMeta(HudComp, TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
		}
		if (const UStruct* const HudVm{ FindObject<UClass>(nullptr, TEXT("/Script/CommonEquipmentUI.EquipmentHUDViewModel")) })
		{
			CheckPropertyMeta(HudVm, TEXT("ReloadPrompts"), TEXT("Equipment.Interaction.Reload"));
		}

		// CommonEquipmentProjectile & CommonEquipmentProjectileGAS
		if (const UStruct* const ProjComp{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentProjectile.EquipmentComponent_Projectile")) })
		{
			CheckPropertyMeta(ProjComp, TEXT("GroupTag"), TEXT(""));
		}
		if (const UStruct* const ProjGasComp{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentProjectileGAS.EquipmentComponent_ProjectileGAS")) })
		{
			CheckPropertyMeta(ProjGasComp, TEXT("DamageSetByCallerTag"), TEXT("SetByCaller"));
			TArray<TSharedPtr<FGameplayTagNode>> SetByCallerRoots;
			UGameplayTagsManager::Get().GetFilteredGameplayRootTags(TEXT("SetByCaller"), SetByCallerRoots);
			if (TestEqual(TEXT("SetByCaller resolves to a single filtered root"), SetByCallerRoots.Num(), 1))
			{
				TestEqual(TEXT("SetByCaller root tag name"), SetByCallerRoots[0]->GetCompleteTagName(), FName{ TEXT("SetByCaller") });
			}
		}

		// CommonEquipmentAI
		if (const UStruct* const AiTarget{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentAITarget")) })
		{
			CheckPropertyMeta(AiTarget, TEXT("SlotTag"), TEXT("Equipment.Slot"));
			CheckPropertyMeta(AiTarget, TEXT("ModuleSlotPath"), TEXT("AttachSlot"));
		}
		if (const UStruct* const CondResource{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeCondition_ResourceCheckInstanceData")) })
		{
			CheckPropertyMeta(CondResource, TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
		}
		if (const UStruct* const CondReady{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeCondition_SlotReadyInstanceData")) })
		{
			CheckPropertyMeta(CondReady, TEXT("RequiredWieldingPoint"), TEXT("Equipment.WieldingPoint"));
		}
		if (const UStruct* const EvalStatus{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeEvaluator_SlotStatusInstanceData")) })
		{
			CheckPropertyMeta(EvalStatus, TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
			CheckPropertyMeta(EvalStatus, TEXT("ForwardedEventTags"), TEXT("Equipment.Event"));
			CheckPropertyMeta(EvalStatus, TEXT("ActiveWieldingPoint"), TEXT("Equipment.WieldingPoint"));
		}
		if (const UStruct* const TaskEquip{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeTask_EquipSlotInstanceData")) })
		{
			CheckPropertyMeta(TaskEquip, TEXT("SlotTag"), TEXT("Equipment.Slot"));
			CheckPropertyMeta(TaskEquip, TEXT("PreferredPoint"), TEXT("Equipment.WieldingPoint"));
		}
		if (const UStruct* const TaskTrigger{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeTask_PullTriggerInstanceData")) })
		{
			CheckPropertyMeta(TaskTrigger, TEXT("InputTag"), TEXT("Input"));
			CheckPropertyMeta(TaskTrigger, TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
		}
		if (const UStruct* const TaskReload{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeTask_ReloadInstanceData")) })
		{
			CheckPropertyMeta(TaskReload, TEXT("ResourceIdTag"), TEXT("Equipment.Resource"));
			CheckPropertyMeta(TaskReload, TEXT("ReloadInputTag"), TEXT("Input"));
		}
		if (const UStruct* const TaskModule{ FindObject<UScriptStruct>(nullptr, TEXT("/Script/CommonEquipmentAI.EquipmentStateTreeTask_SetActiveModuleInstanceData")) })
		{
			CheckPropertyMeta(TaskModule, TEXT("SlotTag"), TEXT("Equipment.Slot"));
			CheckPropertyMeta(TaskModule, TEXT("ModuleSlotPath"), TEXT("AttachSlot"));
		}
	});

	It("resolves Categories on TMap<FGameplayTag, NonTag> keys through property handles", [this]()
	{
		FPropertyEditorModule& PropertyEditor{ FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")) };
		const TSharedPtr<FStructOnScope> StructData{ MakeShared<FStructOnScope>(FEquipmentComponent_Animation::StaticStruct()) };
		auto* const AnimConfig{ reinterpret_cast<FEquipmentComponent_Animation*>(StructData->GetStructMemory()) };
		AnimConfig->AnimLayersByWieldingPoint.Add(FGameplayTag{}, nullptr);

		const TSharedRef<IPropertyRowGenerator> Generator{ PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs{}) };
		Generator->SetStructure(StructData);

		const TSharedPtr<IPropertyHandle> MapHandle{ FindCommonPropertyHandle(Generator->GetRootTreeNodes(), TEXT("AnimLayersByWieldingPoint")) };
		if (TestTrue(TEXT("Found AnimLayersByWieldingPoint handle"), MapHandle.IsValid() && MapHandle->AsMap().IsValid()))
		{
			const TSharedRef<IPropertyHandle> ValueHandle{ MapHandle->AsMap()->GetElement(0) };
			const TSharedPtr<IPropertyHandle> KeyHandle{ ValueHandle->GetKeyHandle() };
			if (TestTrue(TEXT("Found AnimLayersByWieldingPoint key handle"), KeyHandle.IsValid()))
			{
				TestEqual(TEXT("AnimLayersByWieldingPoint key categories"),
					UGameplayTagsManager::Get().GetCategoriesMetaFromPropertyHandle(KeyHandle),
					FString{ TEXT("Equipment.WieldingPoint") });
			}
		}
	});
}

#endif
