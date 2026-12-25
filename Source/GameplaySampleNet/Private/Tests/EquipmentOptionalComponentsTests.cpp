#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Components/EquipmentComponent_Animation.h"
#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Components/EquipmentComponent_Cosmetics.h"
#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/EquipmentComponent_Recoil.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Sound.h"
#include "Components/EquipmentComponent_Spread.h"
#include "EquipmentComponent.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentNetworkTestTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentStatTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "NativeGameplayTags.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/EquipmentTestManager.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerTypes.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentOptionalComponentsTest, "GameplaySampleNet.Equipment.OptionalComponents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentOptionalComponentsTest::RunTest(const FString& Parameters)
{
	using namespace EquipmentNetworkTests;
	auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };

	// Reuse the network fixture's authored trigger, magazine, projectile, GAS, reload input and HUD.
	// No asset registration, spawned actors, controller, device, world or viewport is needed.
	auto* All{ NewObject<UEquipmentNetworkTestDefinition>() };
	All->Configure();
	auto& Components{ All->Components };
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Animation>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AttachmentMesh>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Cosmetics>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_EquipmentActor>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Metadata>();
	// This headless definition uses the authored transform without referencing a mesh socket.
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Muzzle>().SocketName = NAME_None;
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>();
	Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();
	auto& Stats{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_StatModifiers>() };
	auto& Rate{ Stats.Modifiers.AddDefaulted_GetRef() };
	Rate.StatTag = EquipmentTags::Stat_TriggerRate;
	Rate.Value = 2.0f;

	const auto Exercise{ [&](const FString& Case, const int32 Only, const int32 Omit)
	{
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->AllowedSlotTags = All->AllowedSlotTags;
		Def->WieldingRule = All->WieldingRule;
		for (int32 Index{}; Index < Components.Num(); ++Index)
		{
			if ((Only == INDEX_NONE || Index == Only) && Index != Omit)
			{
				Def->Components.Add(Components[Index]);
			}
		}
		FDataValidationContext Validation;
		TestTrue(Case + TEXT(" reports Valid"), Def->IsDataValid(Validation) == EDataValidationResult::Valid);
		TestEqual(Case + TEXT(" validates"), Validation.GetNumErrors(), 0u);

		auto* Manager{ UE::Equipment::Tests::MakeTestManager({ Slot }, Registry) };
		TestNull(Case + TEXT(" no automatic reload component"), UEquipmentReloadCoordinatorComponent::Find(Manager));
		Manager->SetWorldTimeOverrideForTest(10.0);
		auto* Item{ Manager->AddEquipment({ Def, Slot, true }) };
		if (!TestNotNull(Case + TEXT(" slots"), Item)) { return; }
		Manager->CompleteTransitionForTest(Slot);
		TestFalse(Case + TEXT(" no staged reload without a coordinator"), Item->CanReloadResource({}));
		FEquipmentReloadStepResult NoReload;
		TestFalse(Case + TEXT(" unavailable reload is safe"), Item->BeginReload({}, Item->AllocateReloadRequest(0), NoReload));
		TestTrue(Case + TEXT(" equips"), Item->IsReadyForUse());
		for (int32 Index{}; Index < Def->GetNumComponents(); ++Index)
		{
			const auto* Config{ Def->GetComponentAt(Index).GetPtr() };
			TestTrue(Case + TEXT(" replicated state"), Item->GetReplicatedStateView(Index).GetScriptStruct() == Config->GetReplicatedStateType());
			TestTrue(Case + TEXT(" local state"), Item->GetLocalStateView(Index).GetScriptStruct() == Config->GetLocalStateType());
		}

		const bool bTrigger{ Def->FindComponent<FEquipmentComponent_TriggerMode>() != nullptr };
		FEquipmentTriggerOutput Trigger;
		TestEqual(Case + TEXT(" trigger"), Item->DispatchTrigger({ NAME_None, 0 }, { EEquipmentTriggerStep::Press, 10.0 }, Trigger), bTrigger);
		if (bTrigger)
		{
			TestTrue(Case + TEXT(" trigger intent"), Trigger.Event.Type == EEquipmentTriggerEventType::Trigger);
			TestTrue(Case + TEXT(" cancel trigger"), Item->DispatchTrigger({ NAME_None, 0 }, { EEquipmentTriggerStep::Cancel, 10.0 }, Trigger));
		}
		const bool bPool{ Def->FindComponent<FEquipmentComponent_Resource>() != nullptr };
		FEquipmentResourceQuery Balance;
		TestTrue(Case + TEXT(" balance"), Item->QueryBalance(Magazine, Balance)
			== (bPool ? EEquipmentPaymentResult::Ready : EEquipmentPaymentResult::Absent));
		TestTrue(Case + TEXT(" exact debit"), Item->TryDebitExact(Magazine, 1.0f)
			== (bPool ? EEquipmentPaymentResult::Committed : EEquipmentPaymentResult::Absent));
		if (bPool)
		{
			TestTrue(Case + TEXT(" one round left"), Item->QueryResourceInfo(Magazine, Balance) && Balance.CurrentAmount == 1.0f);
		}
		FEquipmentProjectileTraceParams Probe;
		TestEqual(Case + TEXT(" projectile trace"), Item->QueryProjectileTraceParams(Probe), Def->FindComponent<FEquipmentComponent_Projectile>() != nullptr);
		TestEqual(Case + TEXT(" rate"), Item->EvaluateStat(EquipmentTags::Stat_TriggerRate, 1.0f),
			Def->FindComponent<FEquipmentComponent_StatModifiers>() ? 3.0f : 1.0f);
		Item->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
		Item->NotifyShotFired();
		TestEqual(Case + TEXT(" shot sequence"), Item->GetShotState().Sequence, 1);
		TestNull(Case + TEXT(" no visual actor requested"), Item->GetPrimaryVisualActor());
		TestTrue(Case + TEXT(" unslots"), Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped));
		TestNull(Case + TEXT(" cleared"), Manager->GetSlotInstance(Slot));
	} };

	Exercise(TEXT("Empty"), Components.Num(), INDEX_NONE);
	Exercise(TEXT("Complete"), INDEX_NONE, INDEX_NONE);
	for (int32 Index{}; Index < Components.Num(); ++Index)
	{
		const FString Name{ Components[Index].GetScriptStruct()->GetName() };
		Exercise(TEXT("Only ") + Name, Index, INDEX_NONE);
		Exercise(TEXT("Without ") + Name, INDEX_NONE, Index);
	}
	return true;
}

#endif
