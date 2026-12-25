#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Input/EquipmentInputBinderComponent.h"
#include "Input/EquipmentInputConfig.h"
#include "InputAction.h"
#include "InputTriggers.h"
#include "Misc/AutomationTest.h"
#include "Tests/EquipmentTestWorld.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FEquipmentInputBinderSpec, "Equipment.Common.InputBinder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentInputBinderSpec)

void FEquipmentInputBinderSpec::Define()
{
	It("cancels only its own held presses across rebind, configuration swap and unbind", [this]()
	{
		auto* Registry{ UEquipmentGlobalSystemRegistry::Get() };
		UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
		UWorld* const World{ FixtureWorld.World };
		if (!TestNotNull(TEXT("Test world"), World)) { return; }
		auto* Pawn{ World->SpawnActor<APawn>() };
		auto* Player{ World->SpawnActor<APlayerController>() };
		if (!TestNotNull(TEXT("Pawn"), Pawn) || !TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Registry"), Registry))
		{
			return;
		}
		const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
		const FGameplayTag Point{ EquipmentTags::RejectReason_InvalidSlot.GetTag() };
		const FGameplayTag Primary{ EquipmentTags::RejectReason_NoAvailablePoint.GetTag() };
		const FGameplayTag Secondary{ EquipmentTags::RejectReason_InvalidPoint.GetTag() };
		auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		Manager->SetSlotConfigsForTest({ { Slot, {} } });
		Manager->RegisterComponent();
		auto* Binder{ NewObject<UEquipmentInputBinderComponent>(Pawn) };
		Binder->RegisterComponent();
		Pawn->DispatchBeginPlay();
		Player->SetPlayer(NewObject<ULocalPlayer>(Registry->GetOuter()));
		Player->Possess(Pawn);
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = Point;
		Def->WieldingRule.EquipDuration = 0.0f;
		Manager->AddEquipment({ Def, Slot, true });

		auto* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
		for (const FGameplayTag Input : { Primary, Secondary })
		{
			auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
			Rule.InputTag = Input;
			Rule.Targets.Add({ Point, EquipmentTags::Action_Reload.GetTag() });
			Rule.bDispatchHeld = true;
		}
		Manager->SetInputRoutingPolicy(Policy);
		auto* Action{ NewObject<UInputAction>() };
		auto* Config{ NewObject<UEquipmentInputConfig>() };
		Config->InputActions.Add({ Action, Primary });
		auto* First{ NewObject<UEnhancedInputComponent>(Pawn) };
		auto* Second{ NewObject<UEnhancedInputComponent>(Pawn) };
		Binder->SetInputConfig(Config);
		Binder->BindInputActions(First);
		const FInputActionInstance Data{ Action };
		const auto Send{ [&](UEnhancedInputComponent* Component, ETriggerEvent Event)
		{
			for (const auto& Binding : Component->GetActionEventBindings())
			{
				if (Binding->GetTriggerEvent() == Event)
				{
					Binding->Clone()->Execute(Data);
					return;
				}
			}
			AddError(TEXT("Missing input binding"));
		} };
		if (!TestEqual(TEXT("Three bound edges"), First->GetActionEventBindings().Num(), 3))
		{
			return;
		}
		auto StaleStart{ First->GetActionEventBindings()[0]->Clone() };
		const auto& Routes{ Manager->GetActiveInputRoutes() };
		Manager->HandleRawInput(Secondary, EEquipmentInputEvent::Pressed);
		Send(First, ETriggerEvent::Started);
		TestEqual(TEXT("Both routes held"), Routes.Num(), 2);
		Binder->BindInputActions(Second);
		TestTrue(TEXT("Old callbacks removed"), First->GetActionEventBindings().IsEmpty());
		StaleStart->Execute(Data);
		TestFalse(TEXT("Rebinding cancels and ignores stale callbacks"), Routes.Contains(Primary));
		TestTrue(TEXT("Other source preserved"), Routes.Contains(Secondary));
		Manager->HandleRawInput(Secondary, EEquipmentInputEvent::Released);

		Send(Second, ETriggerEvent::Started);
		TestTrue(TEXT("New bindings active"), Routes.Contains(Primary));
		auto* Replacement{ NewObject<UEquipmentInputConfig>() };
		Replacement->InputActions.Add({ Action, Secondary });
		Binder->SetInputConfig(Replacement);
		TestTrue(TEXT("Config change cancels the old tag"), Routes.IsEmpty());
		Send(Second, ETriggerEvent::Started);
		TestTrue(TEXT("Replacement tag active"), Routes.Contains(Secondary));
		Send(Second, ETriggerEvent::Completed);
		TestTrue(TEXT("Normal release"), Routes.IsEmpty());
		Send(Second, ETriggerEvent::Started);
		Send(Second, ETriggerEvent::Canceled);
		TestTrue(TEXT("Normal cancellation"), Routes.IsEmpty());

		Send(Second, ETriggerEvent::Started);
		Manager->HandleRawInput(Secondary, EEquipmentInputEvent::Pressed);
		Binder->UnbindInputActions();
		TestTrue(TEXT("Newer press on same tag survives"), Routes.Contains(Secondary));
		Manager->HandleRawInput(Secondary, EEquipmentInputEvent::Released);
		Binder->BindInputActions(Second);
		Send(Second, ETriggerEvent::Started);
		Binder->UnbindInputActions();
		Binder->UnbindInputActions();
		TestTrue(TEXT("Unbind leaves no held route"), Routes.IsEmpty());
		TestTrue(TEXT("Bindings removed"), Second->GetActionEventBindings().IsEmpty());

		auto* Continuous{ NewObject<UEquipmentInputConfig>() };
		Continuous->InputActions.Add({ Action, Primary, /*bReacquireWhileHeld=*/true });
		Binder->SetInputConfig(Continuous);
		Binder->BindInputActions(Second);
		Send(Second, ETriggerEvent::Triggered);
		if (!TestTrue(TEXT("Continuous action starts a press"), Routes.Contains(Primary))) { return; }
		const uint64 FirstPress{ Routes.FindChecked(Primary).PressId };
		Send(Second, ETriggerEvent::Triggered);
		TestTrue(TEXT("Holding keeps the same press"), Routes.Contains(Primary) && Routes.FindChecked(Primary).PressId == FirstPress);

		Manager->RequestUnequipSlot(Slot);
		Send(Second, ETriggerEvent::Triggered);
		TestTrue(TEXT("No target while stowed"), Routes.IsEmpty());
		Manager->RequestEquipSlot(Slot, Point);
		Send(Second, ETriggerEvent::Triggered);
		TestTrue(TEXT("Ready target gets a fresh route"),
			Routes.Contains(Primary) && Routes.FindChecked(Primary).PressId != FirstPress);
		Send(Second, ETriggerEvent::Completed);
		TestTrue(TEXT("Release ends the reacquired press"), Routes.IsEmpty());

		const uint64 OtherPress{ Manager->BeginInputPress(Primary) };
		Send(Second, ETriggerEvent::Triggered);
		Send(Second, ETriggerEvent::Canceled);
		TestTrue(TEXT("A held binding never takes another source's press"),
			OtherPress && Routes.Contains(Primary) && Routes.FindChecked(Primary).PressId == OtherPress);
		Manager->HandleRawInput(Primary, EEquipmentInputEvent::Released);
		Binder->UnbindInputActions();
	});
}

#endif
