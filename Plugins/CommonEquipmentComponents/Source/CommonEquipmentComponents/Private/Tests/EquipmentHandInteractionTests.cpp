#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/EquipmentComponent_HandInteraction.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EquipmentActorTestTypes.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Hands/EquipmentHandInteractionComponent.h"
#include "Misc/AutomationTest.h"
#include "Tests/EquipmentTestWorld.h"
#include "TimerManager.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerTypes.h"
#include "Trigger/TriggerMode_Instant.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace UE::CommonEquipment::HandTests
{
	using EHand = EEquipmentHand;
	using ERole = EEquipmentHandRole;
	using EUse = EEquipmentHandUse;
	using EStatus = EEquipmentHandReservationStatus;

	struct FFixture
	{
		UE::Equipment::Tests::FScopedTestWorld Scope;
		APawn* Pawn{ Scope.World->SpawnActor<APawn>() };
		UEquipmentManagerComponent* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		UEquipmentHandInteractionComponent* Hands{ NewObject<UEquipmentHandInteractionComponent>(Pawn) };
		UEquipmentReloadCoordinatorComponent* Reload{ NewObject<UEquipmentReloadCoordinatorComponent>(Pawn) };
		FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped };
		FGameplayTag OtherSlot{ EquipmentTags::RemoveReason_Consumed };
		FGameplayTag Point{ EquipmentTags::RejectReason_InvalidSlot };
		FGameplayTag CarryPoint{ EquipmentTags::AttachSlot_Stock };

		FFixture()
		{
			Manager->SetSlotConfigsForTest({ { Slot, {} }, { OtherSlot, {} } });
			Hands->RegisterComponent();
			Reload->RegisterComponent();
			Manager->RegisterComponent();
			Pawn->DispatchBeginPlay();
			Manager->ApplyLoadout();
		}

		[[nodiscard]] UEquipmentDefinition* Definition(bool bHandsFree = false, float Duration = 0.f)
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->WieldingRule.PreferredWieldingPoint = Point;
			auto& Config{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HandInteraction>() };
			auto& Normal{ Config.HoldingModes.AddDefaulted_GetRef() };
			Normal.Name = TEXT("Normal");
			auto& One{ Config.HoldingModes.AddDefaulted_GetRef() };
			One.Name = TEXT("One");
			One.HandUse = EUse::ControlOnly;
			One.EnterDuration = Duration;
			auto& Carry{ Config.HoldingModes.AddDefaulted_GetRef() };
			Carry.Name = TEXT("Carry");
			Carry.HandUse = EUse::SupportOnly;
			Carry.LeftControl.AttachPoint = CarryPoint;
			Carry.LeftControl.AttachOffset.SetLocation(FVector{ 0., 0., 7. });
			Carry.Capabilities.bCanFire = false;
			Carry.Capabilities.bCanAim = false;
			Carry.Capabilities.bCanReload = false;
			if (bHandsFree)
			{
				auto& Sling{ Config.HoldingModes.AddDefaulted_GetRef() };
				Sling.Name = TEXT("Sling");
				Sling.HandUse = EUse::HandsFree;
				Sling.Capabilities.bCanFire = false;
			}
			return Def;
		}

		[[nodiscard]] UEquipmentInstance* Equip(UEquipmentDefinition* Def)
		{
			auto* Item{ Manager->AddEquipment({ Def, Slot, false }) };
			Manager->RequestEquipSlot(Slot);
			return Item;
		}
	};
}

BEGIN_DEFINE_SPEC(FEquipmentHandsSpec, "Equipment.Common.HandInteraction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentHandsSpec)

void FEquipmentHandsSpec::Define()
{
	using namespace UE::CommonEquipment::HandTests;
	using FHands = UEquipmentHandInteractionComponent;

	It("reserves a physical hand across stances and restores the same equipped visual", [this]()
	{
		FFixture F;
		auto* Normal{ NewObject<USceneComponent>(F.Pawn) };
		auto* Carry{ NewObject<USceneComponent>(F.Pawn) };
		F.Pawn->SetRootComponent(Normal);
		Normal->RegisterComponent();
		Carry->RegisterComponent();
		const auto DefaultTarget{ F.Manager->RegisterAttachTarget(F.Point, { Normal }) };
		const auto CarryTarget{ F.Manager->RegisterAttachTarget(F.CarryPoint, { Carry }) };
		TestTrue(TEXT("Targets registered"), DefaultTarget.IsValid() && CarryTarget.IsValid());
		auto* Def{ F.Definition() };
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_EquipmentActor>().ActorClass = ATestEquipmentVisualActor::StaticClass();
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>().SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
		auto& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
		Pool.InitialAmount = 5.f;
		Pool.bInfiniteReserve = true;
		auto* Item{ F.Manager->AddEquipment({ Def, F.Slot, false }) };
		if (!TestNotNull(TEXT("Item"), Item)) { return; }
		auto* Actor{ Item->GetPrimaryVisualActor() };
		if (!TestNotNull(TEXT("Visual"), Actor)) { return; }
		auto* Root{ NewObject<USceneComponent>(Actor) };
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		F.Manager->RequestEquipSlot(F.Slot);
		FEquipmentHoldingState State;
		if (!TestTrue(TEXT("Participating"), FHands::GetHoldingState(Item, State))) { return; }
		TestTrue(TEXT("Normal stance"), State.LeftHand == ERole::Support && State.RightHand == ERole::Control);
		TestTrue(TEXT("Reload initially possible"), Item->CanReloadResource({}));
		const auto Handle{ F.Hands->RequestHands({}) };
		TestTrue(TEXT("Granted"), F.Hands->GetReservationStatus(Handle) == EStatus::Granted);
		TestTrue(TEXT("Support released"), FHands::GetHoldingState(Item, State) && State.LeftHand == ERole::Free && State.RightHand == ERole::Control);
		TestTrue(TEXT("Change stance with a live reservation"), F.Hands->SetControlHand(EHand::Left));
		TestTrue(TEXT("Control released"), FHands::GetHoldingState(Item, State) && State.LeftHand == ERole::Free && State.RightHand == ERole::Support);
		TestTrue(TEXT("Carry attachment"), Root->GetAttachParent() == Carry && Root->GetRelativeLocation().Equals(FVector{ 0., 0., 7. }));
		TestTrue(TEXT("Carry restrictions"), !State.Capabilities.bCanAim && !Item->CanReloadResource({}) && Item->IsTriggerInhibited());
		FEquipmentTriggerOutput Out;
		TestTrue(TEXT("Blocked before firing"), Item->DispatchTrigger({}, {}, Out) && Out.Event.Type == EEquipmentTriggerEventType::Blocked);
		TestTrue(TEXT("Stays equipped"), Item->IsReadyForUse() && Item->GetPrimaryVisualActor() == Actor);
		TestTrue(TEXT("Release"), F.Hands->ReleaseHands(Handle));
		TestTrue(TEXT("Restored left control"), FHands::GetHoldingState(Item, State) && State.LeftHand == ERole::Control && State.RightHand == ERole::Support);
		TestTrue(TEXT("Original attachment"), Root->GetAttachParent() == Normal && Root->GetRelativeLocation().IsNearlyZero());
		TestTrue(TEXT("Can fire again"), Item->DispatchTrigger({}, {}, Out) && Out.Event.Type == EEquipmentTriggerEventType::Trigger);
		TestTrue(TEXT("Reload starts"), F.Reload->StartNativeReload(Item, {}));
		TestFalse(TEXT("No physical swap mid-reload"), F.Hands->SetControlHand(EHand::Right));
		TestTrue(TEXT("No reservation mid-reload"), F.Hands->GetReservationStatus(F.Hands->RequestHands({})) == EStatus::Invalid);
	});

	It("rejects incompatible changes atomically and respects priority and handle ownership", [this]()
	{
		FFixture F;
		auto* Item{ F.Equip(F.Definition()) };
		if (!TestNotNull(TEXT("Item"), Item)) { return; }
		FEquipmentHandRequest Request;
		Request.bAllowGripTransition = false;
		TestTrue(TEXT("No forced transition"), F.Hands->GetReservationStatus(F.Hands->RequestHands(Request)) == EStatus::Invalid);
		Request.bAllowGripTransition = true;
		const auto Left{ F.Hands->RequestHands(Request) };
		TestTrue(TEXT("No equal priority preemption"), F.Hands->GetReservationStatus(F.Hands->RequestHands(Request)) == EStatus::Invalid);
		Request.Hands = EEquipmentHands::Both;
		Request.Priority = 5;
		TestTrue(TEXT("No hands-free mode"), F.Hands->GetReservationStatus(F.Hands->RequestHands(Request)) == EStatus::Invalid);
		TestTrue(TEXT("Preserves reservation"), F.Hands->GetReservationStatus(Left) == EStatus::Granted);
		Request.Hands = EEquipmentHands::Right;
		Request.bAllowCarry = false;
		TestTrue(TEXT("No forced carry"), F.Hands->GetReservationStatus(F.Hands->RequestHands(Request)) == EStatus::Invalid);
		Request.bAllowCarry = true;
		const auto Right{ F.Hands->RequestHands(Request) };
		TestTrue(TEXT("Higher priority wins indirect conflict"), F.Hands->GetReservationStatus(Right) == EStatus::Granted);
		TestFalse(TEXT("Stale handle"), F.Hands->ReleaseHands(Left));
		auto* Other{ NewObject<FHands>(F.Scope.World->SpawnActor<APawn>()) };
		const auto Foreign{ Other->RequestHands(Request) };
		TestFalse(TEXT("Wrong component"), Other->ReleaseHands(Right));
		TestTrue(TEXT("Independent request"), Other->ReleaseHands(Foreign));
		TestTrue(TEXT("Release current handle"), F.Hands->ReleaseHands(Right));
		TestFalse(TEXT("No double release"), F.Hands->ReleaseHands(Right));
	});

	It("solves multiple roots and recomputes against the current equipment on release", [this]()
	{
		FFixture F;
		auto* First{ F.Equip(F.Definition(true)) };
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_EmptySlot;
		auto& Fixed{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HandInteraction>() };
		Fixed.ControlHandPolicy = EEquipmentControlHandPolicy::AlwaysRight;
		auto& Mode{ Fixed.HoldingModes.AddDefaulted_GetRef() };
		Mode.Name = TEXT("Fixed");
		Mode.HandUse = EUse::ControlOnly;
		auto* Second{ F.Manager->AddEquipment({ Def, F.OtherSlot, false }) };
		F.Manager->RequestEquipSlot(F.OtherSlot);
		FEquipmentHoldingState State;
		TestTrue(TEXT("Backtracks to free the right hand"), FHands::GetHoldingState(First, State) && State.LeftHand == ERole::Support);
		TestTrue(TEXT("Fixed item controls right"), FHands::GetHoldingState(Second, State) && State.RightHand == ERole::Control);
		const auto Left{ F.Hands->RequestHands({}) };
		TestTrue(TEXT("Stays equipped hands free"), FHands::GetHoldingState(First, State) && State.Mode == TEXT("Sling"));
		F.Manager->RequestUnequipSlot(F.OtherSlot);
		TestFalse(TEXT("Stowed item removed"), FHands::GetHoldingState(Second, State));
		TestTrue(TEXT("Remaining hand reclaimed"), FHands::GetHoldingState(First, State) && State.RightHand == ERole::Control);
		FEquipmentHandRequest Request;
		Request.Hands = EEquipmentHands::Right;
		const auto Right{ F.Hands->RequestHands(Request) };
		TestTrue(TEXT("Concurrent reservations"), F.Hands->GetReservedHands() == EEquipmentHands::Both);
		TestTrue(TEXT("Independent release"), F.Hands->ReleaseHands(Left) && F.Hands->GetReservationStatus(Right) == EStatus::Granted);
		F.Manager->RequestUnequipSlot(F.Slot);
		TestTrue(TEXT("Release after stow"), F.Hands->ReleaseHands(Right));
		TestFalse(TEXT("No resurrected grip"), FHands::GetHoldingState(First, State));
	});

	It("delays grants until the transition completes and cancels pending grants safely", [this]()
	{
		FFixture F;
		auto* Item{ F.Equip(F.Definition(false, .1f)) };
		if (!TestNotNull(TEXT("Item"), Item)) { return; }
		const auto Cancelled{ F.Hands->RequestHands({}) };
		TestTrue(TEXT("Pending"), F.Hands->GetReservationStatus(Cancelled) == EStatus::Pending && Item->IsTriggerInhibited());
		TestTrue(TEXT("Cancelled"), F.Hands->ReleaseHands(Cancelled) && !Item->IsTriggerInhibited());
		const auto Live{ F.Hands->RequestHands({}) };
		TestTrue(TEXT("New request pending"), F.Hands->GetReservationStatus(Live) == EStatus::Pending);
		TestTrue(TEXT("One-shot timer armed"), F.Scope.World->GetTimerManager().IsTimerActive(F.Hands->TransitionTimer));
		// Isolated test worlds have no engine context. Advance the manager clock and invoke the timer callback.
		F.Manager->SetWorldTimeOverrideForTest(F.Manager->GetServerWorldTimeSeconds() + .2);
		F.Hands->CompleteTransitions();
		TestFalse(TEXT("Timer removed"), F.Hands->TransitionTimer.IsValid());
		TestTrue(TEXT("Obsolete handle stays invalid"), F.Hands->GetReservationStatus(Cancelled) == EStatus::Invalid);
		TestTrue(TEXT("Granted on time without an animation instance"), F.Hands->GetReservationStatus(Live) == EStatus::Granted);
		TestTrue(TEXT("Restored"), F.Hands->ReleaseHands(Live));
	});

	It("keeps compatible reservations when equipment changes", [this]()
	{
		FFixture F;
		const auto Left{ F.Hands->RequestHands({}) };
		FEquipmentHandRequest Other;
		Other.Hands = EEquipmentHands::Right;
		Other.Priority = 10;
		const auto Right{ F.Hands->RequestHands(Other) };
		auto* Def{ F.Definition() };
		auto& Modes{ Def->Components[0].GetMutable<FEquipmentComponent_HandInteraction>().HoldingModes };
		Modes.SetNum(2);
		if (!TestNotNull(TEXT("Item"), F.Equip(Def))) { return; }
		TestTrue(TEXT("Required right hand reclaimed"), F.Hands->GetReservationStatus(Right) == EStatus::Invalid);
		TestTrue(TEXT("Compatible lower priority grant retained"), F.Hands->GetReservationStatus(Left) == EStatus::Granted);
		TestTrue(TEXT("Alternative not supported"), !F.Hands->SetControlHand(EHand::Left));
		TestTrue(TEXT("Clean release"), F.Hands->ReleaseHands(Left));
	});

	It("keeps the first hand granted during a transition for the other hand", [this]()
	{
		FFixture F;
		auto* Def{ F.Definition(true) };
		Def->Components[0].GetMutable<FEquipmentComponent_HandInteraction>().HoldingModes.Last().EnterDuration = .3f;
		if (!TestNotNull(TEXT("Item"), F.Equip(Def))) { return; }
		const auto Left{ F.Hands->RequestHands({}) };
		FEquipmentHandRequest Other;
		Other.Hands = EEquipmentHands::Right;
		const auto Right{ F.Hands->RequestHands(Other) };
		TestTrue(TEXT("New hand pending"), F.Hands->GetReservationStatus(Right) == EStatus::Pending);
		TestTrue(TEXT("Existing grant retained"), F.Hands->GetReservationStatus(Left) == EStatus::Granted);
		TestTrue(TEXT("Cancel and release"), F.Hands->ReleaseHands(Right) && F.Hands->ReleaseHands(Left));
	});

	It("applies replicated choices without sharing authority handles or replacing equipment", [this]()
	{
		FFixture Server;
		FFixture Peer;
		auto* Def{ Server.Definition() };
		auto* Source{ Server.Equip(Def) };
		auto* Replica{ Peer.Equip(Def) };
		if (!TestNotNull(TEXT("Source"), Source) || !TestNotNull(TEXT("Replica"), Replica)) { return; }
		TestTrue(TEXT("Left stance"), Server.Hands->SetControlHand(EHand::Left));
		const auto Request{ Server.Hands->RequestHands({}) };
		Peer.Hands->Plan = Server.Hands->Plan;
		Peer.Hands->OnRep_Plan();
		FEquipmentHoldingState State;
		TestTrue(TEXT("Mirrored carry on peer"), FHands::GetHoldingState(Replica, State)
			&& State.LeftHand == ERole::Free && State.RightHand == ERole::Support && Replica->IsTriggerInhibited());
		TestTrue(TEXT("Authority identity stays local"), Peer.Hands->GetReservationStatus(Request) == EStatus::Invalid);
		TestTrue(TEXT("Server released"), Server.Hands->ReleaseHands(Request));
		Peer.Hands->Plan = Server.Hands->Plan;
		Peer.Hands->OnRep_Plan();
		TestTrue(TEXT("Restored on peer"), FHands::GetHoldingState(Replica, State) && State.LeftHand == ERole::Control
			&& !Replica->IsTriggerInhibited() && Replica->IsReadyForUse());
	});

#if WITH_EDITOR
	It("rejects empty, ambiguous and invalid definitions", [this]()
	{
		FEquipmentComponent_HandInteraction Config;
		FDataValidationContext Context;
		Config.ValidateComponent(0, Context);
		TestEqual(TEXT("Missing modes"), Context.GetNumErrors(), 1);
		auto& Mode{ Config.HoldingModes.AddDefaulted_GetRef() };
		Mode.Name = TEXT("Both");
		Config.ValidateComponent(0, Context);
		TestEqual(TEXT("Valid mode"), Context.GetNumErrors(), 1);
		auto& Duplicate{ Config.HoldingModes.AddDefaulted_GetRef() };
		Duplicate.Name = TEXT("Both");
		Duplicate.EnterDuration = -1.f;
		Config.ValidateComponent(0, Context);
		TestEqual(TEXT("Duplicate names, duplicate uses, invalid time"), Context.GetNumErrors(), 4);
	});
#endif
}

#endif
