#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Tests/EquipmentTestManager.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Abilities/GameplayAbility_Equipment.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "AbilitySystemComponent.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "Containers/Array.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGASTestTypes.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GameplayPrediction.h"
#include "Misc/AutomationTest.h"
#include "GlobalSystems/EquipmentAbilityGrantState.h"
#include "GlobalSystems/EquipmentGlobalSystem_AbilitySet.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "Templates/UnrealTemplate.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "Trigger/TriggerMode_Safety.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/EquipmentDebugTypes.h"
#endif

namespace UE::Equipment::GAS::Tests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_TestHaste, "Buff.Haste");

	// Deterministic tag fixtures from native EquipmentTags (avoids depending on project DefaultGameplayTags.ini).
	static FGameplayTag SlotRight() { return EquipmentTags::RemoveReason_Dropped.GetTag(); }
	static FGameplayTag SlotLeft() { return EquipmentTags::RemoveReason_Consumed.GetTag(); }
	static FGameplayTag PointRight() { return EquipmentTags::RejectReason_InvalidSlot.GetTag(); }
	static FGameplayTag PointLeft() { return EquipmentTags::RejectReason_EmptySlot.GetTag(); }
	static FGameplayTag InputPrimary() { return EquipmentTags::RejectReason_NoAvailablePoint.GetTag(); }
	static FGameplayTag InputSecondary() { return EquipmentTags::RejectReason_InvalidPoint.GetTag(); }
	static FGameplayTag ActionFire() { return EquipmentTags::RejectReason_RateLimited.GetTag(); }
	static FGameplayTag ActionAlt() { return EquipmentTags::RejectReason_Blocked.GetTag(); }
	static FGameplayTag BlockingTag() { return EquipmentTags::RemoveReason_OwnerDestroyed.GetTag(); }
	static FGameplayTag EffectGrantedTag() { return EquipmentTags::RemoveReason_Consumed.GetTag(); }
	static FGameplayTag TriggerEventTag() { return EquipmentTags::RejectReason_InvalidInstance.GetTag(); }

	struct FScopedGASWorld
	{
		UWorld* World = nullptr;
		APlayerController* Controller = nullptr;
		ATestGASCharacterPawn* Pawn = nullptr;
		UAbilitySystemComponent* ASC = nullptr;
		UEquipmentManagerComponent* Manager = nullptr;
		bool bHasWorldContext = false;

		explicit FScopedGASWorld(const FGameplayTag AdditionalSlot = {})
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			check(World);

			if (GEngine)
			{
				FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
				WorldContext.SetCurrentWorld(World);
				bHasWorldContext = true;
			}

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Pawn = World->SpawnActor<ATestGASCharacterPawn>(ATestGASCharacterPawn::StaticClass(), FTransform::Identity, SpawnParams);
			check(Pawn);

			Controller = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
			if (Controller)
			{
				if (GEngine)
				{
					ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, ULocalPlayer::StaticClass());
					Controller->SetPlayer(LocalPlayer);
				}
				Controller->Possess(Pawn);
			}

			ASC = Pawn->GetAbilitySystemComponent();
			check(ASC);
			ASC->InitAbilityActorInfo(Pawn, Pawn);

			Manager = Pawn->EquipmentManager;
			check(Manager);
			Manager->SetGlobalSystemRegistryOverrideForTest(UE::Equipment::Tests::MakeTestRegistry());

			// A standalone test world has no game mode to dispatch BeginPlay to the pawn.
			Pawn->DispatchBeginPlay();

			TickWorld(0.0f);

			TArray<FEquipmentSlotConfig> Slots{ { SlotRight(), {} } };
			if (AdditionalSlot.IsValid())
			{
				Slots.Add({ AdditionalSlot, {} });
			}
			Manager->SetSlotConfigsForTest(MoveTemp(Slots));
		}

		void TickWorld(const float DeltaTime) const
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, DeltaTime);
		}

		~FScopedGASWorld()
		{
			if (World)
			{
				if (Pawn)
				{
					Pawn->Destroy();
					Pawn = nullptr;
				}
				if (Controller)
				{
					Controller->Destroy();
					Controller = nullptr;
				}
				World->EndPlay(EEndPlayReason::Quit);
				if (bHasWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(World);
				}
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};

	static void ResetTestCounters()
	{
		UTestGASGameplayEffect_GrantTag::ConfigureForTest(EquipmentTags::RemoveReason_Consumed.GetTag());
		UTestEquipmentFireAbility::ConfigureTagsForTest();

		GRecordedFireCalls.Reset();
		GBasicAbilityActivateCount = 0;
		GBasicAbilityInputPressedCount = 0;
		GBasicAbilityInputReleasedCount = 0;
		GBasicAbilityEndCount = 0;
		GBasicAbilityLastWasCancelled = false;
		GBasicAbilityHoldUntilCancel = true;
		GSimulateFireCostAvailable = true;
		GFireCostCommittedCount = 0;
		GReloadStartedCount = 0;
		GReloadInterruptedCount = 0;
		GReloadStepCommittedCount = 0;
		GLastReloadStepSucceeded = false;
	}
} // namespace UE::Equipment::GAS::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAttachmentAbilityTest, "Equipment.GAS.AttachmentAbilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAttachmentAbilityTest::RunTest(const FString&)
{
	using namespace UE::Equipment::GAS::Tests;
	ResetTestCounters();
	FScopedGASWorld Env;
	auto* Rifle{ NewObject<UEquipmentDefinition>() };
	Rifle->WieldingRule.PreferredWieldingPoint = PointRight();
	Rifle->WieldingRule.EquipDuration = 0.f;
	auto* Module{ NewObject<UEquipmentDefinition>() };
	Module->PartRole = EEquipmentPartRole::IndependentSubEquipment;
	auto& Slot{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
	Slot.SlotTag = EquipmentTags::AttachSlot_Underbarrel;
	Slot.DefaultPart = Module;
	auto& Trigger{ Module->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
	Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
	auto& Set{ Module->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
	Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
	Set.Abilities.Add({ UTestGASAbility_FinishAfterDetach::StaticClass(), 1, {}, EEquipmentAbilityActivationPolicy::OnInputPressed, false });
	auto* Root{ Env.Manager->AddEquipment({ Rifle, SlotRight(), true }) };
	if (!TestNotNull(TEXT("Rifle"), Root) || !TestEqual(TEXT("Child grants"), Env.ASC->GetActivatableAbilities().Num(), 2)) return false;
	const auto Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
	TestFalse(TEXT("Inactive module cannot be activated directly"), Env.ASC->TryActivateAbility(Handle));
	TestTrue(TEXT("Switched"), Env.Manager->RequestSetActiveModule(Root, EquipmentTags::AttachSlot_Underbarrel.GetTag()));
	TestTrue(TEXT("Active module can fire"), Env.ASC->TryActivateAbility(Handle));
	TestTrue(TEXT("Independent host"), GRecordedFireCalls.Num() == 1
		&& GRecordedFireCalls[0].Instance == Root->GetEffectiveActiveModuleInstance());
	const auto Deferred{ Env.ASC->GetActivatableAbilities()[1].Handle };
	auto* Child{ Root->GetEffectiveActiveModuleInstance() };
	if (!TestTrue(TEXT("Non-cancelling ability started"), Env.ASC->TryActivateAbility(Deferred))) { return false; }
	auto* Running{ Cast<UTestGASAbility_FinishAfterDetach>(Env.ASC->FindAbilitySpecFromHandle(Deferred)->GetPrimaryInstance()) };
	if (!TestNotNull(TEXT("Running instance"), Running)) { return false; }
	TestTrue(TEXT("Detach"), Env.Manager->DetachPartFromEquipment(Root, EquipmentTags::AttachSlot_Underbarrel));
	TestNull(TEXT("Grant retired immediately"), UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*Env.ASC, Deferred));
	TestTrue(TEXT("Active cleanup retains the detached source"), Running->IsActive() && Running->GetEquipmentInstance() == Child);
	Running->Finish();
	TestNull(TEXT("Deferred grant removed on completion"), Env.ASC->FindAbilitySpecFromHandle(Deferred));
	TestNull(TEXT("Grant removed"), Env.ASC->FindAbilitySpecFromHandle(Handle));
	return true;
}

BEGIN_DEFINE_SPEC(
	FEquipmentAbilitySetSpec,
	"Equipment.GAS.AbilitySet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentAbilitySetSpec)

void FEquipmentAbilitySetSpec::Define()
{
	using namespace UE::Equipment::GAS::Tests;

	Describe("Grant, Revoke, and Input Forwarding", [this]()
	{
		It("preserves the original activation on a nested grant and never forwards release to a swapped-in spec", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Def{ NewObject<UEquipmentDefinition>() };
			auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.Abilities.Add({ UTestGASAbility_Basic::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
			auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
			if (!TestNotNull(TEXT("Item granted"), Item) || !TestEqual(TEXT("One spec"), Env.ASC->GetActivatableAbilities().Num(), 1))
			{
				return;
			}
			const auto Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
			FEquipmentGlobalContext Context{ *Item, Env.Manager };
			FEquipmentTestAccess::Bind(Context, 0);
			const auto Input{ [&](EEquipmentInputEvent Event)
			{
				GetDefault<UEquipmentGlobalSystem_AbilitySet>()->OnActionInput(Context, Def->GetComponentAt(0), ActionFire(), Event);
			} };
			Input(EEquipmentInputEvent::Pressed);
			auto* Ability{ Cast<UTestGASAbility_Basic>(Env.ASC->GetActivatableAbilities()[0].GetPrimaryInstance()) };
			if (!TestNotNull(TEXT("Primary instance"), Ability) || !TestTrue(TEXT("Active"), Ability->IsActive()))
			{
				return;
			}
			const auto Key{ Ability->GetCurrentActivationInfo().GetActivationPredictionKey() };
			int32 PressEvents{};
			Env.ASC->AbilityReplicatedEventDelegate(EAbilityGenericReplicatedEvent::InputPressed, Handle, Key)
				.AddLambda([&PressEvents]() { ++PressEvents; });
			FGameplayAbilitySpecHandle Other;
			Ability->OnTestPress = [&]()
			{
				Other = Env.ASC->GiveAbility(FGameplayAbilitySpec{ UTestGASAbility_Basic::StaticClass(), 1 });
				TestNull(TEXT("Grant deferred while GAS iterates"), Env.ASC->FindAbilitySpecFromHandle(Other, EConsiderPending::None));
			};
			Input(EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Press reaches original activation once"), PressEvents, 1);
			if (!TestTrue(TEXT("Second grant is usable after dispatch"), Env.ASC->TryActivateAbility(Other)))
			{
				return;
			}
			const auto* OtherSpec{ Env.ASC->FindAbilitySpecFromHandle(Other) };
			const auto* OtherAbility{ OtherSpec ? OtherSpec->GetPrimaryInstance() : nullptr };
			if (!TestNotNull(TEXT("Other activation"), OtherAbility))
			{
				return;
			}
			int32 WrongReleases{};
			Env.ASC->AbilityReplicatedEventDelegate(EAbilityGenericReplicatedEvent::InputReleased, Other,
				OtherAbility->GetCurrentActivationInfo().GetActivationPredictionKey()).AddLambda([&WrongReleases]() { ++WrongReleases; });
			Ability->OnTestRelease = [&]()
			{
				TestTrue(TEXT("Synchronous removal"), Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped));
			};
			Input(EEquipmentInputEvent::Released);
			TestNull(TEXT("Source revoked"), Env.ASC->FindAbilitySpecFromHandle(Handle));
			TestEqual(TEXT("No release for unrelated activation"), WrongReleases, 0);
			TestTrue(TEXT("Other activation unaffected"), OtherAbility->IsActive());
		});

		It("revokes only the departing item's effect when two items grant the same class", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env{ SlotLeft() };
			auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.GameplayEffects.Add({ UTestGASGameplayEffect_GrantTag::StaticClass(), 1.0f });
			auto* Right{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
			auto* Left{ Env.Manager->AddEquipment({ Def, SlotLeft(), false }) };
			if (!TestNotNull(TEXT("First item"), Right) || !TestNotNull(TEXT("Second item"), Left))
			{
				return;
			}
			const auto& A{ Right->GetLocalStateView(0).Get<FComponentLocalState_AbilitySet>().GrantedEffectHandles };
			const auto& B{ Left->GetLocalStateView(0).Get<FComponentLocalState_AbilitySet>().GrantedEffectHandles };
			if (!TestTrue(TEXT("Each item owns an independent handle"), A.Num() == 1 && B.Num() == 1 && A[0] != B[0]))
			{
				return;
			}
			const auto Remaining{ B[0] };
			Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped);
			TestNotNull(TEXT("Second effect survives"), Env.ASC->GetActiveGameplayEffect(Remaining));
			TestTrue(TEXT("Remaining grant provides the tag"), Env.ASC->HasMatchingGameplayTag(EffectGrantedTag()));
			Env.Manager->RemoveEquipment(SlotLeft(), EquipmentTags::RemoveReason_Dropped);
			TestFalse(TEXT("Last removal clears tag"), Env.ASC->HasMatchingGameplayTag(EffectGrantedTag()));
		});

#if WITH_EDITOR
		It("rejects shared handles before an equipment grant can change an external stack", [this]()
		{
			ResetTestCounters();
			auto* Effect{ GetMutableDefault<UTestGASGameplayEffect_GrantTag>() };
			// Set the editor property on the test CDO for this scope. The engine setter is module-private.
			const auto* Property{ FindFProperty<FProperty>(UGameplayEffect::StaticClass(), TEXT("StackingType")) };
			if (!TestNotNull(TEXT("Stacking Type property"), Property))
			{
				return;
			}
			AddExpectedError(TEXT("Skipping stacking AbilitySet effect"), EAutomationExpectedErrorFlags::Contains, 2);
			for (const auto Type : { EGameplayEffectStackingType::AggregateBySource, EGameplayEffectStackingType::AggregateByTarget })
			{
				TGuardValue<EGameplayEffectStackingType> Guard(*Property->ContainerPtrToValuePtr<EGameplayEffectStackingType>(Effect), Type);
				FScopedGASWorld Env;
				const auto External{ Env.ASC->ApplyGameplayEffectToSelf(Effect, 1.0f, Env.ASC->MakeEffectContext()) };
				auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
				auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Set.GameplayEffects.Add({ Effect->GetClass(), 1.0f });
				FDataValidationContext Validation;
				Def->ValidateComponentAt(0, Validation);
				TestEqual(TEXT("Shared handle rejected during validation"), Validation.GetNumErrors(), 1);
				auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
				TestTrue(TEXT("Runtime skipped the invalid grant"), Item && Item->GetLocalStateView(0).Get<FComponentLocalState_AbilitySet>().GrantedEffectHandles.IsEmpty());
				TestEqual(TEXT("External stack unchanged on grant"), Env.ASC->GetCurrentStackCount(External), 1);
				Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped);
				TestEqual(TEXT("External stack survives revoke"), Env.ASC->GetCurrentStackCount(External), 1);
			}
		});
#endif

		It("keeps the same consumer while the owning client's ASC is unavailable", [this]()
		{
			FScopedGASWorld Env;
			UEquipmentDefinition* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			Def->AllowedSlotTags.AddTag(SlotRight());
			FEquipmentComponent_AbilitySet& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.Abilities.Add({ UTestGASAbility_Basic::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
			UEquipmentInstance* Inst{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
			if (!TestNotNull(TEXT("Slotted"), Inst))
			{
				return;
			}
			const UEquipmentGlobalSystem_AbilitySet* GlobalSystem{ GetDefault<UEquipmentGlobalSystem_AbilitySet>() };
			FEquipmentGlobalContext Context{ *Inst, Env.Manager };
			FEquipmentTestAccess::Bind(Context, 0);
			const FConstStructView Data{ Def->GetComponentAt(0) };
			int32 Priority{};
			TestEqual(TEXT("Authority owns configured action"), GlobalSystem->GetActionInputRole(Context, Data, ActionFire(), Priority), EEquipmentActionInputRole::Consumer);
			Env.Manager->SetSimulatePredictingClientForTest(true);
			Env.Pawn->AbilitySystemComponent = nullptr;
			TestEqual(TEXT("Owner still selects GAS"), GlobalSystem->GetActionInputRole(Context, Data, ActionFire(), Priority), EEquipmentActionInputRole::Consumer);
			TestEqual(TEXT("Unconfigured action stays available"), GlobalSystem->GetActionInputRole(Context, Data, ActionAlt(), Priority), EEquipmentActionInputRole::None);
			GlobalSystem->OnActionInput(Context, Data, ActionFire(), EEquipmentInputEvent::Pressed);
			if (TestEqual(TEXT("Authority granted the ability"), Env.ASC->GetActivatableAbilities().Num(), 1))
			{
				TestFalse(TEXT("Unavailable ASC does not receive a press"), Env.ASC->GetActivatableAbilities()[0].InputPressed);
			}
			Env.Pawn->AbilitySystemComponent = Env.ASC;
			Env.Manager->SetSimulatePredictingClientForTest(false);
		});

		It("respects WhileSlotted vs WhileEquipped, registers the source and sets DynamicSpecSourceTags, handles bCancelOnRemove, and prevents duplicate AttributeSets", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env{ SlotLeft() };

			// Definition A: WhileSlotted, OnInputPressed + OnGrant, bCancelOnRemove=true, GE + Primary AttributeSet.
			UEquipmentDefinition* DefA = NewObject<UEquipmentDefinition>(GetTransientPackage());
			DefA->WieldingRule.bWieldable = true;
			DefA->WieldingRule.PreferredWieldingPoint = PointRight();
			{
				auto& SetA{ DefA->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				SetA.GrantPolicy = EEquipmentGrantPolicy::WhileSlotted;
				SetA.Abilities.Add({ UTestGASAbility_Basic::StaticClass(), 2, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
				SetA.Abilities.Add({ UTestGASAbility_Basic::StaticClass(), 1, ActionAlt(), EEquipmentAbilityActivationPolicy::OnGrant, false });
				SetA.GameplayEffects.Add({ UTestGASGameplayEffect_GrantTag::StaticClass(), 1.0f });
				SetA.AttributeSets.Add(UTestGASAttributeSet_Primary::StaticClass());
			}

			// Definition B: WhileEquipped, same Primary AttributeSet (must be refused on grant without breaking A's).
			UEquipmentDefinition* DefB = NewObject<UEquipmentDefinition>(GetTransientPackage());
			DefB->WieldingRule.bWieldable = true;
			DefB->WieldingRule.PreferredWieldingPoint = PointLeft();
			{
				auto& SetB{ DefB->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				SetB.GrantPolicy = EEquipmentGrantPolicy::WhileEquipped;
				SetB.Abilities.Add({ UTestGASAbility_Basic::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, false });
				SetB.AttributeSets.Add(UTestGASAttributeSet_Primary::StaticClass());
			}

			UEquipmentInstance* InstA = Env.Manager->AddEquipment({ DefA, SlotRight(), false });
			TestNotNull(TEXT("InstA added"), InstA);
			TestEqual(TEXT("WhileSlotted granted 2 abilities immediately"), Env.ASC->GetActivatableAbilities().Num(), 2);
			TestEqual(TEXT("OnGrant entry activated immediately"), GBasicAbilityActivateCount, 1);
			TestTrue(TEXT("GameplayEffect tag present on ASC"), Env.ASC->HasMatchingGameplayTag(EffectGrantedTag()));
			TestNotNull(TEXT("Primary AttributeSet granted"), Env.ASC->GetAttributeSet(UTestGASAttributeSet_Primary::StaticClass()));

			for (const FGameplayAbilitySpec& Spec : Env.ASC->GetActivatableAbilities())
			{
				TestTrue(TEXT("SourceObject points to InstA"), Spec.SourceObject.Get() == InstA);
				TestEqual(TEXT("InputID is never bound"), Spec.InputID, INDEX_NONE);
			}

			// Equip InstA and verify LocalOnly action input dispatching to InputEntry.
			Env.Manager->RequestEquipSlot(SlotRight());
			const int32 ActivateCountBeforeInput = GBasicAbilityActivateCount;

			UEquipmentInputRoutingPolicy* Policy = NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage());
			{
				FEquipmentInputRouteRule Rule;
				Rule.InputTag = InputPrimary();
				Rule.Targets.Add({ PointRight(), ActionFire() });
				Policy->Rules.Add(MoveTemp(Rule));
			}
			Policy->CompileRules();
			Env.Manager->SetInputRoutingPolicy(Policy);

			// First press activates InputEntry; release triggers InputReleased; second press while active triggers InputPressed.
			Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Pressed activates ability"), GBasicAbilityActivateCount, ActivateCountBeforeInput + 1);
			Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			TestEqual(TEXT("Release while active triggers InputReleased"), GBasicAbilityInputReleasedCount, 1);
			Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Second press while active triggers InputPressed"), GBasicAbilityInputPressedCount, 1);
			Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			TestEqual(TEXT("Second release triggers InputReleased"), GBasicAbilityInputReleasedCount, 2);

			// Slot InstB (WhileEquipped): should NOT grant until equipped.
			UEquipmentInstance* InstB = Env.Manager->AddEquipment({ DefB, SlotLeft(), false });
			TestNotNull(TEXT("InstB added"), InstB);
			TestEqual(TEXT("WhileEquipped does not grant while Slotted"), Env.ASC->GetActivatableAbilities().Num(), 2);

			// Duplicate AttributeSet grant logs Error when InstB equips; mark expected so automation passes.
			AddExpectedError(TEXT("Refusing to grant duplicate AttributeSet"), EAutomationExpectedErrorFlags::Contains, 1);
			Env.Manager->RequestEquipSlot(SlotLeft());
			TestEqual(TEXT("WhileEquipped grants on Equip"), Env.ASC->GetActivatableAbilities().Num(), 3);
			TestEqual(TEXT("Duplicate AttributeSet blocked; only 1 SpawnedAttribute exists"), Env.ASC->GetSpawnedAttributes().Num(), 1);

#if WITH_GAMEPLAY_DEBUGGER
			if (const auto* System = InstA->GetResolvedGlobalSystem(0))
			{
				FEquipmentGlobalDebugContext ServerDbgCtx(*InstA, Env.Manager);
				ServerDbgCtx.ComponentIndex = 0;
				ServerDbgCtx.SlotTag = SlotRight();
				ServerDbgCtx.bIsServerView = true;
				ServerDbgCtx.LocalState = InstA->GetLocalStateView(0);
				TestTrue(TEXT("Server debug info contains GrantPolicy"), System->DescribeIntegration(ServerDbgCtx, DefA->GetComponentAt(0)).Contains(TEXT("WhileSlotted")));

				FEquipmentGlobalDebugContext LocalDbgCtx = ServerDbgCtx;
				LocalDbgCtx.bIsServerView = false;
				TestTrue(TEXT("Local debug info prints matched specs"), System->DescribeIntegration(LocalDbgCtx, DefA->GetComponentAt(0)).Contains(TEXT("TestGASAbility_Basic")));
			}
#endif

			// Removing InstB revokes its ability without removing InstA's AttributeSet!
			TestTrue(TEXT("InstB removed"), Env.Manager->RemoveEquipment(SlotLeft(), EquipmentTags::RemoveReason_Dropped));
			TestEqual(TEXT("InstB ability removed"), Env.ASC->GetActivatableAbilities().Num(), 2);
			TestNotNull(TEXT("InstA Primary AttributeSet still present"), Env.ASC->GetAttributeSet(UTestGASAttributeSet_Primary::StaticClass()));

			// Removing InstA revokes both remaining abilities (OnInputPressed canceled immediately, OnGrant SetRemoveAbilityOnEnd),
			// removes GE, and removes AttributeSet.
			const int32 EndCountBeforeRemove = GBasicAbilityEndCount;
			TestTrue(TEXT("InstA removed"), Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped));
			TestEqual(TEXT("Immediate ClearAbility canceled active InputEntry"), GBasicAbilityEndCount, EndCountBeforeRemove + 1);
			TestTrue(TEXT("Canceled flag recorded"), GBasicAbilityLastWasCancelled);
			TestEqual(TEXT("SetRemoveAbilityOnEnd deferred pending OnGrant ability removal until end"), Env.ASC->GetActivatableAbilities().Num(), 1);
			TestFalse(TEXT("Granted GE removed on unslot"), Env.ASC->HasMatchingGameplayTag(EffectGrantedTag()));
			TestNull(TEXT("AttributeSet removed when owning InstA unslotted"), Env.ASC->GetAttributeSet(UTestGASAttributeSet_Primary::StaticClass()));

			// Clean up the deferred OnGrant active ability.
			Env.ASC->CancelAllAbilities();
			TestEqual(TEXT("Deferred OnGrant ability removed after ending"), Env.ASC->GetActivatableAbilities().Num(), 0);
		});

#if WITH_EDITOR
		It("flags duplicate AttributeSets within and across AbilitySet components in ValidateComponent", [this]()
		{
			UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
			Def->WieldingRule.bWieldable = true;
			Def->WieldingRule.PreferredWieldingPoint = PointRight();

			auto& Set0{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set0.AttributeSets.Add(UTestGASAttributeSet_Primary::StaticClass());
			Set0.AttributeSets.Add(UTestGASAttributeSet_Primary::StaticClass()); // intra-component duplicate
			auto& Set1{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set1.AttributeSets.Add(UTestGASAttributeSet_Primary::StaticClass()); // cross-component duplicate

			FDataValidationContext ValidationCtx;
			Def->ValidateComponentAt(0, ValidationCtx);
			Def->ValidateComponentAt(1, ValidationCtx);

			TestTrue(TEXT("Validation recorded duplicate AttributeSet errors"), ValidationCtx.GetNumErrors() >= 2);
		});
#endif

		It("keeps a named trigger isolated through reordering, mode switches and prediction", [this]()
		{
			for (const int32 Selected : { 1, 0 })
			{
				ResetTestCounters();
				FScopedGASWorld Env;
				auto* Def{ NewObject<UEquipmentDefinition>() };
				Def->WieldingRule.PreferredWieldingPoint = PointRight();
				for (const FName Id : { FName{ TEXT("Primary") }, FName{ TEXT("Alternate") } })
				{
					auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
					Trigger.ComponentId = Id;
					Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>().WaitDuration = 0.01;
					Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>();
				}
				if (Selected == 0) { Def->Components.Swap(0, 1); }
				auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Set.TriggerModeChangePolicy = Selected == 0 ? EEquipmentTriggerModeChangePolicy::BlockSwitchWhileTriggered
					: EEquipmentTriggerModeChangePolicy::CancelTriggerAbilityOnSwitch;
				Set.Abilities.Add({ UTestGASAlternateTriggerAbility::StaticClass(), 1, ActionFire() });
#if WITH_EDITOR
				FDataValidationContext Named;
				Def->ValidateComponentAt(2, Named);
				TestEqual(TEXT("Named ability selector is stable"), Named.GetNumWarnings(), 0u);
				Set.Abilities[0].AbilityClass = UTestEquipmentFireAbility::StaticClass();
				FDataValidationContext Positional;
				Def->ValidateComponentAt(2, Positional);
				TestTrue(TEXT("Multiple triggers warn on occurrence"), Positional.GetNumWarnings() > 0);
				Set.Abilities[0].AbilityClass = UTestGASAlternateTriggerAbility::StaticClass();
#endif
				auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
				if (!TestNotNull(TEXT("Named trigger item"), Item) || !TestEqual(TEXT("One ability"), Env.ASC->GetActivatableAbilities().Num(), 1)) { return; }
				const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
				auto* Ability{ Cast<UTestGASAlternateTriggerAbility>(Spec.GetPrimaryInstance()) };
				if (!TestNotNull(TEXT("Alternate ability"), Ability)) { return; }
				const auto Handle{ Spec.Handle };
				TestTrue(TEXT("Named trigger activates"), Env.ASC->TryActivateAbility(Handle));
				TestTrue(TEXT("Only named trigger is held"), Item->GetLocalStateView(Selected).Get<FComponentLocalState_TriggerMode>().Runtime.bTriggerHeld
					&& !Item->GetLocalStateView(1 - Selected).Get<FComponentLocalState_TriggerMode>().Runtime.bTriggerHeld);
				TestTrue(TEXT("Other trigger can switch"), Env.Manager->RequestSetTriggerMode(Item, 1 - Selected, 1));
				TestTrue(TEXT("Other trigger does not cancel this wait"), Spec.IsActive());
				Env.TickWorld(0.05f);
				TestEqual(TEXT("Named trigger executed"), GRecordedFireCalls.Num(), 1);

				TArray<FEquipmentResourceOperation> Fired;
				const auto Listener{ Item->OnShotFiredNative.AddLambda([&Fired](UEquipmentInstance& Source)
				{
					Fired.Add(Source.GetCurrentShotOperation());
				}) };
				Env.Manager->SetSimulatePredictingClientForTest(true);
				Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);
				FPredictionKey Key;
				{
					FScopedPredictionWindow Window{ Env.ASC, true };
					Key = Env.ASC->ScopedPredictionKey;
					FGameplayAbilityActivationInfo Predicted;
					Predicted.SetPredicting(Key);
					Ability->CallActivateAbility(Handle, Env.ASC->AbilityActorInfo.Get(), Predicted);
				}
				Env.TickWorld(0.05f);
				Env.Pawn->SetRoleForTest(ROLE_Authority);
				Env.Manager->SetSimulatePredictingClientForTest(false);
				FGameplayAbilityActivationInfo Authority;
				Authority.ServerSetActivationPredictionKey(Key);
				Ability->CallActivateAbility(Handle, Env.ASC->AbilityActorInfo.Get(), Authority);
				Env.TickWorld(0.05f);
				Item->OnShotFiredNative.Remove(Listener);
				TestTrue(TEXT("Prediction and authority agree on the resolved row"), Fired.Num() == 2 && Fired[0].IsAttempt()
					&& Fired[0].Resolves(Fired[1])
					&& ((Fired[0].SourceId == static_cast<uint32>(Item->GetInstanceSerialId())) == (Selected == 0)));
			}
		});

		It("blocks or cancels fire abilities on OnTriggerModeChanging per TriggerModeChangePolicy", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;

			auto MakeTriggerWeaponDef = [&](const EEquipmentTriggerModeChangePolicy SwitchPolicy)
			{
				UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
				Def->WieldingRule.bWieldable = true;
				Def->WieldingRule.PreferredWieldingPoint = PointRight();

				auto& Trig{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
				Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>().WaitDuration = 1.0;
				Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>();

				auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Set.TriggerModeChangePolicy = SwitchPolicy;
				Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
				return Def;
			};

			// 1. BlockSwitchWhileTriggered prevents mode change while WaitOnce fire ability is waiting/active.
			UEquipmentDefinition* BlockDef = MakeTriggerWeaponDef(EEquipmentTriggerModeChangePolicy::BlockSwitchWhileTriggered);
			UEquipmentInstance* BlockInst = Env.Manager->AddEquipment({ BlockDef, SlotRight(), true });
			TestNotNull(TEXT("BlockInst equipped"), BlockInst);

			FGameplayAbilitySpecHandle FireHandle = Env.ASC->GetActivatableAbilities()[0].Handle;
			TestTrue(TEXT("Fire ability activates and waits"), Env.ASC->TryActivateAbility(FireHandle));
			TestTrue(TEXT("Fire ability is active"), Env.ASC->FindAbilitySpecFromHandle(FireHandle)->IsActive());
			TestFalse(TEXT("Mode switch blocked while firing"), Env.Manager->RequestSetTriggerMode(BlockInst, 0, 1));
			TestEqual(TEXT("Mode remained at index 0"), Env.Manager->GetEffectiveTriggerModeIndex(BlockInst, 0), 0);
			TestTrue(TEXT("BlockInst removed cleanly"), Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped));

			// 2. CancelTriggerAbilityOnSwitch cancels the active fire ability and permits mode switch.
			UEquipmentDefinition* CancelDef = MakeTriggerWeaponDef(EEquipmentTriggerModeChangePolicy::CancelTriggerAbilityOnSwitch);
			UEquipmentInstance* CancelInst = Env.Manager->AddEquipment({ CancelDef, SlotRight(), true });
			TestNotNull(TEXT("CancelInst equipped"), CancelInst);

			FGameplayAbilitySpecHandle CancelFireHandle = Env.ASC->GetActivatableAbilities()[0].Handle;
			TestTrue(TEXT("Cancel-policy fire ability activates"), Env.ASC->TryActivateAbility(CancelFireHandle));
			TestTrue(TEXT("Cancel-policy mode switch succeeds"), Env.Manager->RequestSetTriggerMode(CancelInst, 0, 1));
			TestEqual(TEXT("Mode switched to index 1"), Env.Manager->GetEffectiveTriggerModeIndex(CancelInst, 0), 1);
			TestFalse(TEXT("Active fire ability was cancelled by switch"), Env.ASC->FindAbilitySpecFromHandle(CancelFireHandle)->IsActive());
		});
	});
}

BEGIN_DEFINE_SPEC(
	FEquipmentDualWieldCooldownSpec,
	"Equipment.GAS.DualWieldAndCooldowns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentDualWieldCooldownSpec)

void FEquipmentDualWieldCooldownSpec::Define()
{
	using namespace UE::Equipment::GAS::Tests;

	It("isolates input activation and per-wielding-point cooldowns across two dual-wielded instances of the same Definition", [this]()
	{
		ResetTestCounters();
		FScopedGASWorld Env{ SlotLeft() };

		// Single shared pistol Definition wieldable in Right (preferred) or Left (alternate).
		UEquipmentDefinition* PistolDef = NewObject<UEquipmentDefinition>(GetTransientPackage());
		PistolDef->WieldingRule.bWieldable = true;
		PistolDef->WieldingRule.PreferredWieldingPoint = PointRight();
		PistolDef->WieldingRule.AlternateWieldingPoints.AddTag(PointLeft());
		{
			auto& Trig{ PistolDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>().TriggerEventTag = TriggerEventTag();
			Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>();
			Trig.DefaultModeIndex = 1; // WaitOnce commits the cooldown effect.

			auto& Set{ PistolDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
		}

		UEquipmentInstance* RightPistol = Env.Manager->AddEquipment({ PistolDef, SlotRight(), true });
		UEquipmentInstance* LeftPistol = Env.Manager->AddEquipment({ PistolDef, SlotLeft(), true });
		TestNotNull(TEXT("RightPistol equipped"), RightPistol);
		TestNotNull(TEXT("LeftPistol equipped"), LeftPistol);
		TestEqual(TEXT("Two separate specs granted (one per SourceObject)"), Env.ASC->GetActivatableAbilities().Num(), 2);

		// Route InputPrimary -> PointLeft:ActionFire, InputSecondary -> PointRight:ActionFire.
		UEquipmentInputRoutingPolicy* Policy = NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage());
		{
			FEquipmentInputRouteRule LeftRule;
			LeftRule.InputTag = InputPrimary();
			LeftRule.Targets.Add({ PointLeft(), ActionFire() });
			Policy->Rules.Add(MoveTemp(LeftRule));

			FEquipmentInputRouteRule RightRule;
			RightRule.InputTag = InputSecondary();
			RightRule.Targets.Add({ PointRight(), ActionFire() });
			Policy->Rules.Add(MoveTemp(RightRule));
		}
		Policy->CompileRules();
		Env.Manager->SetInputRoutingPolicy(Policy);

		FGameplayAbilitySpecHandle LeftSpecHandle;
		FGameplayAbilitySpecHandle RightSpecHandle;
		for (const FGameplayAbilitySpec& Spec : Env.ASC->GetActivatableAbilities())
		{
			if (Spec.SourceObject.Get() == LeftPistol)
			{
				LeftSpecHandle = Spec.Handle;
			}
			else if (Spec.SourceObject.Get() == RightPistol)
			{
				RightSpecHandle = Spec.Handle;
			}
		}
		TestTrue(TEXT("Found distinct Left and Right handles"), LeftSpecHandle.IsValid() && RightSpecHandle.IsValid() && LeftSpecHandle != RightSpecHandle);

		// Fire LeftPistol via InputPrimary -> activates ONLY LeftPistol, waits 0.15s, fires on timer tick, commits Left cooldown tag.
		Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
		TestTrue(TEXT("LeftPistol fire ability active"), Env.ASC->FindAbilitySpecFromHandle(LeftSpecHandle)->IsActive());
		TestFalse(TEXT("RightPistol fire ability remained idle"), Env.ASC->FindAbilitySpecFromHandle(RightSpecHandle)->IsActive());

		Env.TickWorld(0.25f);
		TestEqual(TEXT("LeftPistol executed 1 shot"), GRecordedFireCalls.Num(), 1);
		if (GRecordedFireCalls.Num() == 1)
		{
			TestTrue(TEXT("Fired instance is LeftPistol"), GRecordedFireCalls[0].Instance == LeftPistol);
			TestEqual(TEXT("Fired point is PointLeft"), GRecordedFireCalls[0].WieldingPoint, PointLeft());
		}

		// Left cooldown tag (RemoveReason_LoadoutReset) must be active on ASC; Right cooldown tag must NOT.
		const FGameplayAbilitySpec* LeftSpec = Env.ASC->FindAbilitySpecFromHandle(LeftSpecHandle);
		const FGameplayAbilitySpec* RightSpec = Env.ASC->FindAbilitySpecFromHandle(RightSpecHandle);
		TestFalse(TEXT("Left ability blocked by its per-point cooldown"), LeftSpec->Ability->CanActivateAbility(LeftSpecHandle, Env.ASC->AbilityActorInfo.Get()));
		TestTrue(TEXT("Right ability still activatable despite Left cooldown"), RightSpec->Ability->CanActivateAbility(RightSpecHandle, Env.ASC->AbilityActorInfo.Get()));

		// Firing RightPistol succeeds independently.
		Env.Manager->HandleRawInput(InputSecondary(), EEquipmentInputEvent::Pressed);
		TestTrue(TEXT("RightPistol activated"), Env.ASC->FindAbilitySpecFromHandle(RightSpecHandle)->IsActive());
		Env.TickWorld(0.25f);
		TestEqual(TEXT("RightPistol also executed 1 shot"), GRecordedFireCalls.Num(), 2);
		if (GRecordedFireCalls.Num() == 2)
		{
			TestTrue(TEXT("Second fired instance is RightPistol"), GRecordedFireCalls[1].Instance == RightPistol);
			TestEqual(TEXT("Second fired point is PointRight"), GRecordedFireCalls[1].WieldingPoint, PointRight());
		}
	});
}

BEGIN_DEFINE_SPEC(
	FEquipmentFireAbilitySpec,
	"Equipment.GAS.EquipmentTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentFireAbilitySpec)

void FEquipmentFireAbilitySpec::Define()
{
	using namespace UE::Equipment::GAS::Tests;

	It("samples the PlayerState ASC for every trigger dispatch including changes during a wait", [this]()
	{
		ResetTestCounters();
		TArray<FName> Calls;
		TArray<FGameplayTagContainer> Samples;
		FScopedGASWorld Env;
		auto* PlayerState{ Env.World->SpawnActor<APlayerState>() };
		auto* ASC{ NewObject<UAbilitySystemComponent>(PlayerState) };
		ASC->RegisterComponent();
		ASC->InitAbilityActorInfo(PlayerState, Env.Pawn);
		// Looking up the ASC on the pawn would supply this unrelated tag.
		Env.ASC->AddLooseGameplayTag(InputSecondary());
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->PartTags.AddTag(ActionAlt());
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		Def->WieldingRule.EquipDuration = 0;
		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		auto& Mode{ Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_OwnerTags>() };
		Mode.WaitDuration = 0.2;
		Mode.Observe = [this, ASC, &Calls, &Samples](FName Callback, const FGameplayTagContainer& Tags)
		{
			Calls.Add(Callback);
			Samples.Add(Tags);
			TestFalse(TEXT("Exclude pawn ASC and equipment tags"), Tags.HasTagExact(InputSecondary()) || Tags.HasTagExact(ActionAlt()));
			if (Callback == TEXT("Elapsed"))
			{
				ASC->AddLooseGameplayTag(TriggerEventTag());
				TestFalse(TEXT("Stable during a synchronous tag change"), Tags.HasTagExact(TriggerEventTag()));
			}
		};
		auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
		if (!TestNotNull(TEXT("Equipped"), Item)) { return; }
		const auto Unmapped{ ASC->GiveAbility(FGameplayAbilitySpec{ UTestEquipmentFireAbility::StaticClass(), 1, INDEX_NONE, Item }) };
		TestFalse(TEXT("An unmapped spec cannot activate"), ASC->TryActivateAbility(Unmapped));
		ASC->ClearAbility(Unmapped);
		const auto Handle{ UEquipmentGlobalSystem_AbilitySet::GiveEquipmentAbility(*ASC, *Item, FGameplayAbilitySpec{ UTestEquipmentFireAbility::StaticClass(), 1 }) };
		ASC->AddLooseGameplayTag(InputPrimary());
		TestTrue(TEXT("No idle callback"), Calls.IsEmpty());
		if (!TestTrue(TEXT("Activate"), ASC->TryActivateAbility(Handle))) { return; }
		auto* Ability{ ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance() };
		const auto Key{ Ability->GetCurrentActivationInfo().GetActivationPredictionKey() };
		ASC->RemoveLooseGameplayTag(InputPrimary());
		ASC->InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Handle, Key);

		// A duration effect with a single granted tag, no attributes or modifiers.
		FGameplayEffectSpec Haste{ GetDefault<UTestGASGameplayEffect_Cooldown>(), ASC->MakeEffectContext(), 1.0f };
		Haste.SetDuration(0.05f, true);
		Haste.DynamicGrantedTags.AddTag(TAG_TestHaste);
		TestTrue(TEXT("Apply tag grant"), ASC->ApplyGameplayEffectSpecToSelf(Haste).IsValid());
		ASC->InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputPressed, Handle, Key);
		Env.TickWorld(0.1f);
		TestFalse(TEXT("Haste expired"), ASC->HasMatchingGameplayTag(TAG_TestHaste));
		TestEqual(TEXT("No synthetic callback or early shot"), Calls.Num(), 3);
		Env.TickWorld(0.11f);
		TestEqual(TEXT("Original deadline fires once"), GRecordedFireCalls.Num(), 1);
		ASC->RemoveLooseGameplayTag(TriggerEventTag());
		ASC->AddLooseGameplayTag(SlotLeft());
		ASC->CancelAbilityHandle(Handle);
		const TArray<FName> Expected{ TEXT("Press"), TEXT("Release"), TEXT("Press"), TEXT("Elapsed"), TEXT("Result"), TEXT("Cancel") };
		if (!TestTrue(TEXT("Six ordered callbacks"), Calls == Expected)) { return; }
		TestTrue(TEXT("Initial press"), Samples[0].HasTagExact(InputPrimary()));
		TestFalse(TEXT("Release resampled"), Samples[1].HasTagExact(InputPrimary()));
		TestTrue(TEXT("Repeated press sees the GE"), Samples[2].HasTagExact(TAG_TestHaste));
		TestFalse(TEXT("Wait sees expiry"), Samples[3].HasTagExact(TAG_TestHaste));
		TestTrue(TEXT("Result sees the synchronous grant"), Samples[4].HasTagExact(TriggerEventTag()));
		TestTrue(TEXT("Cancellation samples again"), Samples[5].HasTagExact(SlotLeft()) && !Samples[5].HasTagExact(TriggerEventTag()));
		ASC->ClearAbility(Handle);
	});

	It("cleans up with empty tags if actor info loses the ASC during cancellation", [this]()
	{
		ResetTestCounters();
		int32 Canceled{};
		FScopedGASWorld Env;
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		auto& Mode{ Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_OwnerTags>() };
		Mode.Observe = [this, &Canceled](FName Callback, const FGameplayTagContainer& Tags)
		{
			if (Callback == TEXT("Cancel"))
			{
				TestTrue(TEXT("No cached owner tags"), Tags.IsEmpty());
				++Canceled;
			}
			else { TestTrue(TEXT("Original wielder"), Tags.HasTagExact(InputPrimary())); }
		};
		auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
		Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire() });
		auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
		if (!TestNotNull(TEXT("Equipped"), Item) || !TestEqual(TEXT("One grant"), Env.ASC->GetActivatableAbilities().Num(), 1)) { return; }
		Env.ASC->AddLooseGameplayTag(InputPrimary());
		const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
		if (!TestTrue(TEXT("Activate"), Env.ASC->TryActivateAbility(Spec.Handle))) { return; }
		auto* Ability{ CastChecked<UTestEquipmentFireAbility>(Spec.GetPrimaryInstance()) };
		FGameplayAbilityActorInfo Lost{ *Ability->GetCurrentActorInfo() };
		Lost.AbilitySystemComponent.Reset();
		Ability->EndAbility(Spec.Handle, &Lost, Ability->GetCurrentActivationInfo(), false, true);
		TestEqual(TEXT("Cancellation reached the trigger"), Canceled, 1);
		TestFalse(TEXT("Hold cleared"), Item->FindStateForComponent<FEquipmentComponent_TriggerMode, FComponentLocalState_TriggerMode>()->Runtime.bTriggerHeld);
		// GAS itself needs valid actor info to close the spec. It must not cancel the mode twice.
		Env.ASC->CancelAbilityHandle(Spec.Handle);
		Env.TickWorld(0.3f);
		TestEqual(TEXT("One cancellation"), Canceled, 1);
		TestTrue(TEXT("No paid shot"), GRecordedFireCalls.IsEmpty());
	});

	It("identifies successful and blocked cost-free attempts without a resource component", [this]()
	{
		ResetTestCounters();
		FScopedGASWorld Env;
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
		auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
		Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
		auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
		if (!TestNotNull(TEXT("Equipped"), Item) || !TestEqual(TEXT("One fire ability"), Env.ASC->GetActivatableAbilities().Num(), 1))
		{
			return;
		}
		const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
		auto* Ability{ Cast<UTestEquipmentFireAbility>(Spec.GetPrimaryInstance()) };
		if (!TestNotNull(TEXT("Instanced"), Ability))
		{
			return;
		}
		TArray<FEquipmentResourceOperation> Fired;
		TArray<FEquipmentResourceOperation> Decisions;
		const auto FireListener{ Item->OnShotFiredNative.AddLambda(
			[&](UEquipmentInstance& Instance) { Fired.Add(Instance.GetCurrentShotOperation()); }) };
		const auto DecisionListener{ Item->OnShotAttemptsResolved.AddLambda(
			[&](UEquipmentInstance&, FEquipmentResourceOperation Through) { Decisions.Add(Through); }) };
		const auto Activate{ [&](int16 Id)
		{
			FPredictionKey Key;
			Key.Current = Id;
			FGameplayAbilityActivationInfo Authority;
			Authority.ServerSetActivationPredictionKey(Key);
			Ability->CallActivateAbility(Spec.Handle, Env.ASC->AbilityActorInfo.Get(), Authority);
		} };
		Activate(11);
		Env.ASC->AddLooseGameplayTag(BlockingTag());
		Activate(12);
		Env.ASC->RemoveLooseGameplayTag(BlockingTag());
		Item->OnShotFiredNative.Remove(FireListener);
		Item->OnShotAttemptsResolved.Remove(DecisionListener);
		const FEquipmentResourceOperation Successful{ 11, 1, 1 };
		const FEquipmentResourceOperation Blocked{ 12, 1, 1 };
		TestTrue(TEXT("Only accepted attempt fires"), Fired.Num() == 1 && Successful.Resolves(Fired[0]));
		TestTrue(TEXT("Both close and the blocked attempt settles explicitly"), Decisions.Num() == 3
			&& Decisions[0].Attempt == 0 && Decisions[0].SameActivation(Successful)
			&& Blocked.Resolves(Decisions[1]) && Decisions[2].Attempt == 0 && Decisions[2].SameActivation(Blocked));
	});

	It("cancels a delayed shot on unpossession even without a manager input latch", [this]()
	{
		ResetTestCounters();
		FScopedGASWorld Env;
		if (!TestNotNull(TEXT("Controller spawned"), Env.Controller))
		{
			return;
		}
		UEquipmentDefinition* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		FEquipmentComponent_TriggerMode& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>().WaitDuration = 0.1;
		FEquipmentComponent_AbilitySet& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
		Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
		UEquipmentInstance* Inst{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
		if (!TestNotNull(TEXT("Equipped weapon"), Inst) || !TestEqual(TEXT("Fire spec granted"), Env.ASC->GetActivatableAbilities().Num(), 1))
		{
			return;
		}
		const FGameplayAbilitySpecHandle Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
		UEquipmentInputRoutingPolicy* Policy{ NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage()) };
		FEquipmentInputRouteRule& Rule{ Policy->Rules.AddDefaulted_GetRef() };
		Rule.InputTag = InputPrimary();
		Rule.Targets.Add({ PointRight(), ActionFire() });
		Env.Manager->SetInputRoutingPolicy(Policy);
		Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
		TestTrue(TEXT("Input activates fire"), Env.ASC->FindAbilitySpecFromHandle(Handle)->IsActive());
		// A PlayerState-backed ASC can become unreachable through the pawn before cancellation.
		Env.Pawn->AbilitySystemComponent = nullptr;
		Env.Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Canceled);
		Env.Pawn->AbilitySystemComponent = Env.ASC;
		TestFalse(TEXT("Cancellation stops the wait immediately"), Env.ASC->FindAbilitySpecFromHandle(Handle)->IsActive());

		TestTrue(TEXT("Start delayed fire"), Env.ASC->TryActivateAbility(Handle));
		TestTrue(TEXT("Shot pending"), Env.ASC->FindAbilitySpecFromHandle(Handle)->IsActive());
		Env.Controller->UnPossess();
		const FGameplayAbilitySpec* Spec{ Env.ASC->FindAbilitySpecFromHandle(Handle) };
		TestTrue(TEXT("Grant retained and fire canceled"), Spec && !Spec->IsActive() && !Spec->InputPressed);
		const FComponentLocalState_TriggerMode* Local{ Inst->GetLocalStateView(0).GetPtr<FComponentLocalState_TriggerMode>() };
		TestTrue(TEXT("Previous trigger hold cleared"), Local && !Local->Runtime.bTriggerHeld);
		Env.TickWorld(0.05f);
		Env.TickWorld(0.1f);
		TestTrue(TEXT("No delayed shot after unpossession"), GRecordedFireCalls.IsEmpty());
	});

	It("rolls back unacknowledged modes and sequential swaps on controller loss while preserving authority timers", [this]()
	{
		FScopedGASWorld Env{ SlotLeft() };
		if (!TestNotNull(TEXT("Controller spawned"), Env.Controller))
		{
			return;
		}
		UEquipmentDefinition* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		Def->WieldingRule.UnequipDuration = 0.1f;
		FEquipmentComponent_TriggerMode& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>();
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
		UEquipmentInstance* Outgoing{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
		TestNotNull(TEXT("Second item slotted"), Env.Manager->AddEquipment({ Def, SlotLeft(), false }));
		TestTrue(TEXT("Mode predicted"), Env.Manager->SimulatePredictedTriggerModeForTest(Outgoing, 0, 1) != 0);
		TestTrue(TEXT("Swap predicted"), Env.Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotLeft()) != 0);
		TestTrue(TEXT("Predicted timer running"), Env.Manager->IsComponentTickEnabled());
		Env.Controller->UnPossess();
		TestFalse(TEXT("Mode prediction cleared"), Env.Manager->HasPredictedTriggerMode(Outgoing, 0));
		TestEqual(TEXT("Authoritative mode restored"), Env.Manager->GetEffectiveTriggerModeIndex(Outgoing, 0), 0);
		TestTrue(TEXT("Slot overlay cleared"), Env.Manager->GetPredictedOverlay().IsEmpty());
		TestFalse(TEXT("Prediction timer removed"), Env.Manager->IsComponentTickEnabled());
		Env.TickWorld(0.2f);
		FEquipmentSlotStateSnapshot State;
		TestTrue(TEXT("Slot state resolves"), Env.Manager->GetEffectiveSlotState(SlotRight(), State));
		TestEqual(TEXT("Old weapon still equipped"), State.ActivationState, EEquipmentSlotActivation::Equipped);
		TestTrue(TEXT("Slot state resolves"), Env.Manager->GetEffectiveSlotState(SlotLeft(), State));
		TestEqual(TEXT("Queued prediction did not start"), State.ActivationState, EEquipmentSlotActivation::Slotted);

		Env.Manager->RequestSwapToSlot(SlotLeft());
		Env.Controller->Possess(Env.Pawn);
		Env.TickWorld(0.05f);
		Env.TickWorld(0.1f);
		TestTrue(TEXT("Slot state resolves"), Env.Manager->GetEffectiveSlotState(SlotLeft(), State));
		TestEqual(TEXT("Authority swap completes across possession"), State.ActivationState, EEquipmentSlotActivation::Equipped);
	});

	It("gates CanActivateAbility by readiness tolerance (server > 0 vs client 0), handles Instant/Safety/WaitOnce, and forwards events to ASC and Instance", [this]()
	{
		ResetTestCounters();
		FScopedGASWorld Env;
		Env.Manager->SetWorldTimeOverrideForTest(50.0);

		UEquipmentDefinition* WeaponDef = NewObject<UEquipmentDefinition>(GetTransientPackage());
		WeaponDef->WieldingRule.bWieldable = true;
		WeaponDef->WieldingRule.PreferredWieldingPoint = PointRight();
		WeaponDef->WieldingRule.EquipDuration = 0.5f;
		{
			auto& Trig{ WeaponDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>().TriggerEventTag = TriggerEventTag();
			Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>().BlockedEventTag = TriggerEventTag();
			auto& WaitOnce{ Trig.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>() };
			WaitOnce.WaitDuration = 0.15;
			WaitOnce.TriggerEventTag = TriggerEventTag();
			Trig.DefaultModeIndex = 0;

			auto& Set{ WeaponDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.TriggerModeChangePolicy = EEquipmentTriggerModeChangePolicy::AllowSwitchWhileTriggered;
			Set.Abilities.Add({ UTestEquipmentFireAbility::StaticClass(), 1, ActionFire(), EEquipmentAbilityActivationPolicy::OnInputPressed, true });
		}

		UEquipmentInstance* Inst = Env.Manager->AddEquipment({ WeaponDef, SlotRight(), false });
		TestNotNull(TEXT("Weapon slotted"), Inst);
		const FGameplayAbilitySpecHandle FireHandle = Env.ASC->GetActivatableAbilities()[0].Handle;
		const FGameplayAbilitySpec* FireSpec = Env.ASC->FindAbilitySpecFromHandle(FireHandle);
		TestNotNull(TEXT("Fire spec granted"), FireSpec);

		// Start Equipping (duration 0.5s from t=50.0 -> ends at 50.5). Advance to t=50.45 (0.05s remaining <= 0.1s ServerEquipReadyTolerance).
		Env.Manager->RequestEquipSlot(SlotRight());
		Env.Manager->SetWorldTimeOverrideForTest(50.45);
		TestTrue(TEXT("Server CanActivateAbility passes within ServerEquipReadyTolerance"), FireSpec->Ability->CanActivateAbility(FireHandle, Env.ASC->AbilityActorInfo.Get()));

		// Switch Pawn local role to ROLE_AutonomousProxy -> client Tolerance is 0.0f -> CanActivateAbility must fail while still Equipping.
		Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);
		TestFalse(TEXT("Client CanActivateAbility fails while still Equipping (tolerance 0)"), FireSpec->Ability->CanActivateAbility(FireHandle, Env.ASC->AbilityActorInfo.Get()));
		Env.Pawn->SetRoleForTest(ROLE_Authority);

		// Finish equipping.
		Env.Manager->CompleteTransitionForTest(SlotRight());

		// Subscribe to both ASC gameplay events and Instance event bus.
		int32 AscEventCount = 0;
		float LastAscMagnitude = 0.0f;
		const FDelegateHandle AscEventHandle = Env.ASC->GenericGameplayEventCallbacks.FindOrAdd(TriggerEventTag()).AddLambda(
			[&](const FGameplayEventData* Payload)
			{
				++AscEventCount;
				LastAscMagnitude = Payload ? Payload->EventMagnitude : 0.0f;
			});

		int32 BusEventCount = 0;
		const FDelegateHandle BusEventHandle = Inst->OnEquipmentEventNative.AddLambda(
			[&](UEquipmentInstance& /*EventInst*/, const FEquipmentEvent& Event)
			{
				if (Event.EventTag == TriggerEventTag())
				{
					++BusEventCount;
				}
			});

		int32 Shots{ 0 };
		const FDelegateHandle ShotHandle{ Inst->OnShotFiredNative.AddLambda([&Shots](UEquipmentInstance&) { ++Shots; }) };

		// Instant requests a shot. The game controls payment.
		GSimulateFireCostAvailable = false;
		TestTrue(TEXT("Instant evaluates the game rule"), Env.ASC->TryActivateAbility(FireHandle));
		TestEqual(TEXT("Unaffordable instant shot refused"), GRecordedFireCalls.Num(), 0);
		TestEqual(TEXT("Refused shot has no commit"), GFireCostCommittedCount, 0);
		GSimulateFireCostAvailable = true;
		TestTrue(TEXT("Affordable instant action activates"), Env.ASC->TryActivateAbility(FireHandle));
		TestEqual(TEXT("Instant executed fire"), GRecordedFireCalls.Num(), 1);
		const auto& Runtime{ Inst->GetLocalStateView(0).Get<FComponentLocalState_TriggerMode>().Runtime };
		TestFalse(TEXT("Terminal fire clears the hold without a release task"), Runtime.bTriggerHeld);
		TestEqual(TEXT("Trigger cleanup preserves the last shot time"), Runtime.LastTriggerTime, 50.45);
		TestEqual(TEXT("Instant notifies one accepted shot"), Shots, 1);
		TestEqual(TEXT("Instant follows the game payment rule"), GFireCostCommittedCount, 1);
		TestEqual(TEXT("ASC event forwarded"), AscEventCount, 1);
		TestEqual(TEXT("Instance event bus forwarded"), BusEventCount, 1);

		// Blocking prerequisites (TriggerBlockingTags) are NEVER bypassable, even in Instant mode!
		Env.ASC->AddLooseGameplayTag(BlockingTag());
		TestTrue(TEXT("Ability enters to evaluate trigger mode"), Env.ASC->TryActivateAbility(FireHandle));
		TestEqual(TEXT("Blocking prerequisite stopped Instant fire"), GRecordedFireCalls.Num(), 1);
		TestFalse(TEXT("Blocked fire also clears the hold"), Runtime.bTriggerHeld);
		Env.ASC->RemoveLooseGameplayTag(BlockingTag());

		// 2. Safety mode (index 1): never fires, forwards SafetyEventTag to both ASC and event bus.
		TestTrue(TEXT("Switch to Safety"), Env.Manager->RequestSetTriggerMode(Inst, 0, 1));
		GSimulateFireCostAvailable = true;
		TestTrue(TEXT("Safety ability runs and emits SafetyEventTag"), Env.ASC->TryActivateAbility(FireHandle));
		TestEqual(TEXT("Safety never executes fire"), GRecordedFireCalls.Num(), 1);
		TestEqual(TEXT("Safety forwarded event to ASC"), AscEventCount, 2);
		TestEqual(TEXT("Safety forwarded event to Instance bus"), BusEventCount, 2);
		TestEqual(TEXT("Blocked fire and Safety tags never notify a shot"), Shots, 1);

		// 3. WaitOnce mode (index 2): uses UAbilityTask_EquipmentTriggerWait, waits across ticks, fires & forwards Power=0.75.
		Env.Manager->SetWorldTimeOverrideForTest(TOptional<double>()); // Use real World->GetTimeSeconds() aligned with TimerManager.
		TestTrue(TEXT("Switch to WaitOnce"), Env.Manager->RequestSetTriggerMode(Inst, 0, 2));
		TestTrue(TEXT("WaitOnce activates"), Env.ASC->TryActivateAbility(FireHandle));
		TestTrue(TEXT("WaitOnce remains active while UAbilityTask_EquipmentTriggerWait waits"), FireSpec->IsActive());
		TestTrue(TEXT("A waiting activation keeps its hold"), Runtime.bTriggerHeld);
		TestEqual(TEXT("No shot fired before wait elapses"), GRecordedFireCalls.Num(), 1);

		Env.TickWorld(0.08f);
		TestTrue(TEXT("Still active partway through wait"), FireSpec->IsActive());
		TestEqual(TEXT("Still no shot at 0.08s"), GRecordedFireCalls.Num(), 1);

		Env.TickWorld(0.12f);
		TestFalse(TEXT("WaitOnce completed after firing"), FireSpec->IsActive());
		TestFalse(TEXT("Delayed completion clears the hold"), Runtime.bTriggerHeld);
		TestEqual(TEXT("WaitOnce fired 1 shot after wait elapsed"), GRecordedFireCalls.Num(), 2);
		if (GRecordedFireCalls.Num() == 2)
		{
			TestTrue(TEXT("WaitOnce forwarded NormalizedPower = 0.75"), FMath::IsNearlyEqual(GRecordedFireCalls[1].NormalizedPower, 0.75f, 1e-4f));
		}
		TestEqual(TEXT("WaitOnce forwarded fire event to ASC"), AscEventCount, 3);
		TestTrue(TEXT("ASC EventMagnitude matches 0.75"), FMath::IsNearlyEqual(LastAscMagnitude, 0.75f, 1e-4f));
		TestEqual(TEXT("WaitOnce forwarded fire event to Instance bus"), BusEventCount, 3);
		TestEqual(TEXT("The delayed shot notifies exactly once"), Shots, 2);
		Inst->OnShotFiredNative.Remove(ShotHandle);

		Env.ASC->GenericGameplayEventCallbacks.FindOrAdd(TriggerEventTag()).Remove(AscEventHandle);
		Inst->OnEquipmentEventNative.Remove(BusEventHandle);
	});
}

BEGIN_DEFINE_SPEC(
	FEquipmentGASResourceAndReloadSpec,
	"Equipment.GAS.ResourceAndReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	static TInstancedStruct<FEquipmentTriggerMode> WaitForShots(double Delay, int32 Count)
	{
		TInstancedStruct<FEquipmentTriggerMode> Mode;
		auto& Wait{ Mode.InitializeAs<FTestTriggerMode_WaitOnce>() };
		Wait.WaitDuration = Delay;
		Wait.ShotCount = Count;
		return Mode;
	}

	static UEquipmentDefinition* MakeResourceFireDefinition(float Rounds, TInstancedStruct<FEquipmentTriggerMode> Mode)
	{
		using namespace UE::Equipment::GAS::Tests;
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->AllowedSlotTags.AddTag(SlotRight());
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.Add(MoveTemp(Mode));
		auto& Resource{ Def->Components.AddDefaulted_GetRef().InitializeAs<FTestGASResourceComponent>() };
		Resource.InitialCurrent = Rounds;
		Resource.InitialMax = Rounds;
		auto& Abilities{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
		Abilities.GrantPolicy = EEquipmentGrantPolicy::WhileEquipped;
		Abilities.Abilities.Add({ UTestGASResourceFireAbility::StaticClass(), 1, ActionFire() });
		return Def;
	}

	static UEquipmentInstance* EquipReloadItem(UE::Equipment::GAS::Tests::FScopedGASWorld& Env,
		float Current, float Capacity, float Duration, bool bSingleUnit,
		EEquipmentGrantPolicy Policy = EEquipmentGrantPolicy::WhileEquipped, bool bAllowStowed = false)
	{
		using namespace UE::Equipment::GAS::Tests;
		auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
		Def->AllowedSlotTags.AddTag(SlotRight());
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		auto& Resource{ Def->Components.AddDefaulted_GetRef().InitializeAs<FTestGASResourceComponent>() };
		Resource.InitialCurrent = Current;
		Resource.InitialMax = Capacity;
		Resource.InitialReserve = 10.0f;
		Resource.StageSeconds = Duration;
		Resource.bSingleUnitReload = bSingleUnit;
		auto& Abilities{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
		Abilities.GrantPolicy = Policy;
		auto& Entry{ Abilities.Abilities.AddDefaulted_GetRef() };
		Entry.AbilityClass = bAllowStowed ? UTestGASStowedReloadAbility::StaticClass() : UTestGASEquipmentReloadAbility::StaticClass();
		Entry.ActionTag = EquipmentTags::Action_Reload.GetTag();
		auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
		Env.Manager->RequestEquipSlot(SlotRight());
		Env.Manager->CompleteTransitionForTest(SlotRight());
		return Item;
	}
END_DEFINE_SPEC(FEquipmentGASResourceAndReloadSpec)

void FEquipmentGASResourceAndReloadSpec::Define()
{
	using namespace UE::Equipment::GAS::Tests;

	Describe("UGameplayAbility_EquipmentTrigger Resource Integration & UGameplayAbility_EquipmentReload", [this]()
	{
#if WITH_EDITOR
		It("allows optional trigger and payment providers independent of an ability grant", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->AllowedSlotTags.AddTag(SlotRight());
			Def->WieldingRule.PreferredWieldingPoint = PointRight();
			auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.Abilities.Add({ UTestGASNamedFireAbility::StaticClass(), 1, ActionFire() });
			Set.Abilities.Add({ UTestGASNamedReloadAbility::StaticClass(), 1, ActionAlt() });
			FDataValidationContext Absent;
			TestTrue(TEXT("Grants alone are valid"), Def->IsDataValid(Absent) == EDataValidationResult::Valid);
			TestEqual(TEXT("No implied peer requirements"), Absent.GetNumErrors(), 0u);
			auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
			auto& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FTestGASResourceComponent>() };
			Pool.ResourceIdTag = ActionAlt();
			FDataValidationContext Wrong;
			TestTrue(TEXT("Definition reports Valid"), Def->IsDataValid(Wrong) == EDataValidationResult::Valid);
			TestEqual(TEXT("Actions decide how to handle unrelated pools"), Wrong.GetNumErrors(), 0u);
			Pool.ResourceIdTag = EquipmentTags::Action_Reload;
			FDataValidationContext Valid;
			TestTrue(TEXT("Later custom global system supplies both"), Def->IsDataValid(Valid) == EDataValidationResult::Valid);
			TestEqual(TEXT("All bindings resolved"), Valid.GetNumErrors(), 0u);
		});
#endif

		It("allows independent GAS-only and free actions without a pool and disables an absent trigger", [this]()
		{
			for (const bool bWithTrigger : { false, true })
			{
				ResetTestCounters();
				FScopedGASWorld Env;
				auto* Def{ NewObject<UEquipmentDefinition>() };
				Def->WieldingRule.PreferredWieldingPoint = PointRight();
				if (bWithTrigger)
				{
					auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
					Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
				}
				auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Set.Abilities.Add({ UTestGASResourceFireAbility::StaticClass(), 1, ActionFire() });
				auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
				Env.Manager->CompleteTransitionForTest(SlotRight());
				const auto* Spec{ Env.ASC->FindAbilitySpecFromClass(UTestGASResourceFireAbility::StaticClass()) };
				auto* Action{ Spec ? Cast<UTestGASResourceFireAbility>(Spec->GetPrimaryInstance()) : nullptr };
				if (!TestNotNull(TEXT("Equipped"), Item) || !TestNotNull(TEXT("Grant independent of peers"), Action))
				{
					return;
				}
				if (!bWithTrigger)
				{
					TestFalse(TEXT("No trigger to activate"), Env.ASC->TryActivateAbility(Spec->Handle));
					TestTrue(TEXT("No shot"), GRecordedFireCalls.IsEmpty());
					continue;
				}
				TestTrue(TEXT("The action checks its payment rule"), Env.ASC->TryActivateAbility(Spec->Handle));
				TestTrue(TEXT("A requested debit cannot silently become free"), GRecordedFireCalls.IsEmpty());
				TestEqual(TEXT("Missing pool preserves GAS"), Action->AppliedCosts, 0);
				Action->SetPaymentForTest(false, true, 1.0f);
				TestTrue(TEXT("GAS-only shot"), Env.ASC->TryActivateAbility(Spec->Handle));
				TestEqual(TEXT("One GAS cost"), Action->AppliedCosts, 1);
				Action->bRefuseGASCost = true;
				Action->SetPaymentForTest(false, false, 1.0f);
				TestTrue(TEXT("Free shot"), Env.ASC->TryActivateAbility(Spec->Handle));
				TestEqual(TEXT("No further GAS cost"), Action->AppliedCosts, 1);
				TestEqual(TEXT("Both allowed shots executed"), GRecordedFireCalls.Num(), 2);
			}
		});

		It("prevents a paid shot with a missing explicit resource ID without charging GAS or another pool", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->WieldingRule.PreferredWieldingPoint = PointRight();
			auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_WaitOnce>().WaitDuration = 0.01;
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestGASResourceComponent>().ResourceIdTag = ActionAlt();
			auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.Abilities.Add({ UTestGASNamedFireAbility::StaticClass(), 1, ActionFire() });
			auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
			Env.Manager->CompleteTransitionForTest(SlotRight());
			const auto* Spec{ Env.ASC->FindAbilitySpecFromClass(UTestGASNamedFireAbility::StaticClass()) };
			if (!TestNotNull(TEXT("Item"), Item) || !TestNotNull(TEXT("Fire grant"), Spec))
			{
				return;
			}
			TestTrue(TEXT("Trigger starts"), Env.ASC->TryActivateAbility(Spec->Handle));
			Env.TickWorld(0.05f);
			const auto* Fire{ Cast<UTestGASNamedFireAbility>(Spec->GetPrimaryInstance()) };
			TestTrue(TEXT("No GAS cost"), Fire && Fire->AppliedCosts == 0);
			TestTrue(TEXT("No shot"), GRecordedFireCalls.IsEmpty());
			TestFalse(TEXT("No active trigger left"), Spec->IsActive());
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Other pool untouched"), Item->QueryResourceInfo(ActionAlt(), Info) && Info.CurrentAmount == 2.0f);
		});

		It("cancels a slotted reload on stow unless its ability explicitly permits stowed inserts", [this]()
		{
			for (const bool bAllowStowed : { false, true })
			{
				ResetTestCounters();
				FScopedGASWorld Env;
				auto* Item{ EquipReloadItem(Env, 1.0f, 3.0f, 0.05f, true, EEquipmentGrantPolicy::WhileSlotted, bAllowStowed) };
				if (!TestNotNull(TEXT("Reload source"), Item) || !TestEqual(TEXT("One reload grant"), Env.ASC->GetActivatableAbilities().Num(), 1))
				{
					return;
				}
				const auto Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
				int32 Ends{};
				const auto Listener{ Item->OnEquipmentEventNative.AddLambda([&Ends](UEquipmentInstance&, const FEquipmentEvent& Event)
				{
					if (Event.EventTag == EquipmentTags::Event_Reload_Completed || Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
					{
						++Ends;
					}
				}) };
				TestTrue(TEXT("Begin timer reload"), Env.ASC->TryActivateAbility(Handle));
				Env.TickWorld(0.06f);
				TestEqual(TEXT("One shell inserted"), GReloadStepCommittedCount, 1);
				Env.Manager->RequestUnequipSlot(SlotRight());
				Env.Manager->CompleteTransitionForTest(SlotRight());
				const auto* Spec{ Env.ASC->FindAbilitySpecFromHandle(Handle) };
				TestTrue(TEXT("Grant survives stow with expected activity"), Spec && Spec->IsActive() == bAllowStowed);
				TestEqual(TEXT("Immediate end on default stow"), Ends, bAllowStowed ? 0 : 1);
				Env.TickWorld(0.1f);
				TestEqual(TEXT("Only opted-in inserts continue"), GReloadStepCommittedCount, bAllowStowed ? 2 : 1);
				TestEqual(TEXT("Exactly one end"), Ends, 1);
				Item->OnEquipmentEventNative.Remove(Listener);
			}
		});

		It("rechecks readiness at a noncancelable reload deadline", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Item{ EquipReloadItem(Env, 1.0f, 3.0f, 0.05f, true, EEquipmentGrantPolicy::WhileSlotted) };
			if (!TestNotNull(TEXT("Reload source"), Item) || !TestEqual(TEXT("Granted"), Env.ASC->GetActivatableAbilities().Num(), 1))
			{
				return;
			}
			const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
			if (!TestTrue(TEXT("Activated"), Env.ASC->TryActivateAbility(Spec.Handle)))
			{
				return;
			}
			Spec.GetPrimaryInstance()->SetCanBeCanceled(false);
			Env.Manager->RequestUnequipSlot(SlotRight());
			Env.Manager->CompleteTransitionForTest(SlotRight());
			TestTrue(TEXT("Cancellation was refused"), Spec.IsActive());
			Env.Manager->NotifyReserveChanged();
			TestTrue(TEXT("A reserve notification cannot wake the stowed GAS timer early"), Spec.IsActive());
			FGameplayEventData Event;
			Env.ASC->HandleGameplayEvent(InputSecondary(), &Event);
			Env.TickWorld(0.1f);
			TestFalse(TEXT("Invalid context ends the reload"), Spec.IsActive());
			TestEqual(TEXT("No attempted insert"), GReloadStepCommittedCount, 0);
		});

		It("charges both costs only for a paid shot and keeps its spread and grant until notification", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			Def->WieldingRule.PreferredWieldingPoint = PointRight();
			auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trigger.SupportedModes.Add(WaitForShots(0.01, 2));
			auto& Resource{ Def->Components.AddDefaulted_GetRef().InitializeAs<FTestGASResourceComponent>() };
			Resource.InitialCurrent = 1.0f;
			auto& Set{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Set.GrantPolicy = EEquipmentGrantPolicy::WhileEquipped;
			Set.Abilities.Add({ UTestGASResourceFireAbility::StaticClass(), 1, ActionFire() });
			auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
			Env.Manager->CompleteTransitionForTest(SlotRight());
			if (!TestNotNull(TEXT("Fire item"), Item) || !TestEqual(TEXT("Granted fire"), Env.ASC->GetActivatableAbilities().Num(), 1))
			{
				return;
			}
			const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
			const auto Handle{ Spec.Handle };
			auto* Ability{ Cast<UTestGASResourceFireAbility>(Spec.GetPrimaryInstance()) };
			if (!TestNotNull(TEXT("Fire instance"), Ability))
			{
				return;
			}
			auto& Local{ FEquipmentTestAccess::Local(*Item, 1).Get<FTestGASResourceLocalState>() };
			int32 Queries{};
			int32 Shots{};
			Item->ResolveShot.BindLambda([&](const UEquipmentInstance&, FEquipmentShotSolution& Result)
			{
				++Queries;
				Result.bValid = true;
				Result.ShotSequence = 42;
			});
			const auto ShotHandle{ Item->OnShotFiredNative.AddLambda([&](UEquipmentInstance&)
			{
				++Shots;
				TestTrue(TEXT("Spec active through shot"), Ability->IsActive());
				TestTrue(TEXT("Item present through recoil"), Env.Manager->GetSlotInstance(SlotRight()) == Item);
			}) };
			Local.AfterDebit = [&]()
			{
				TestEqual(TEXT("Debit notification follows execution"), GRecordedFireCalls.Num(), 1);
				TestEqual(TEXT("One GAS charge before teardown"), Ability->AppliedCosts, 1);
				TestEqual(TEXT("Shot broadcast before teardown"), Shots, 1);
				Item->ResolveShot.Unbind();
				Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Consumed);
			};
			const auto Fire{ [&]()
			{
				TestTrue(TEXT("Trigger activated"), Env.ASC->TryActivateAbility(Handle));
				Env.TickWorld(0.05f);
			} };
			Ability->bRefuseGASCost = true;
			Fire();
			TestEqual(TEXT("GAS refusal preserves ammo"), Item->GetReplicatedStateView(1).Get<FTestGASResourceRepState>().Current, 1.0f);
			Ability->bRefuseGASCost = false;
			Local.bRefuseDebit = true;
			Fire();
			TestEqual(TEXT("Late debit refusal spends no GAS cost"), Ability->AppliedCosts, 0);
			TestEqual(TEXT("Only the late debit refusal previewed the shot before commit"), Queries, 1);
			TestEqual(TEXT("Neither refusal executed"), GRecordedFireCalls.Num(), 0);
			Local.bRefuseDebit = false;
			Fire();
			TestEqual(TEXT("One more preview for the last round"), Queries, 2);
			TestTrue(TEXT("Last shot carried spread"), GRecordedFireCalls.Num() == 1 && GRecordedFireCalls[0].ResolvedSequence == 42);
			TestNull(TEXT("Removed after shot"), Env.Manager->GetSlotInstance(SlotRight()));
			TestNull(TEXT("Ability revoked"), Env.ASC->FindAbilitySpecFromHandle(Handle));
			Local.AfterDebit = nullptr;
			Item->OnShotFiredNative.Remove(ShotHandle);
		});

		It("keeps a predicted single unit reload alive until the matching GAS end or cancellation", [this]()
		{
			for (const bool bRemoteCancel : { false, true })
			{
				ResetTestCounters();
				FScopedGASWorld Env;
				auto* Item{ EquipReloadItem(Env, 0.0f, 4.0f, 0.05f, true) };
				if (!TestNotNull(TEXT("Reload item"), Item) || !TestEqual(TEXT("Granted reload"), Env.ASC->GetActivatableAbilities().Num(), 1))
				{
					return;
				}
				const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
				const auto Handle{ Spec.Handle };
				auto* Ability{ Cast<UTestGASEquipmentReloadAbility>(Spec.GetPrimaryInstance()) };
				if (!TestNotNull(TEXT("Reload instance"), Ability))
				{
					return;
				}
				int32 Ends{};
				const auto Listener{ Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
				{
					if (Event.EventTag == EquipmentTags::Event_Reload_Completed || Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
					{
						++Ends;
					}
				}) };
				Env.Manager->SetSimulatePredictingClientForTest(true);
				Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);
				FPredictionKey Key;
				{
					FScopedPredictionWindow Window{ Env.ASC, true };
					Key = Env.ASC->ScopedPredictionKey;
					FGameplayAbilityActivationInfo Predicted;
					Predicted.SetPredicting(Key);
					Ability->CallActivateAbility(Handle, Env.ASC->AbilityActorInfo.Get(), Predicted);
				}
				Env.ASC->ClientActivateAbilitySucceed_Implementation(Handle, Key);
				FGameplayEventData Payload;
				Env.ASC->HandleGameplayEvent(InputSecondary(), &Payload);
				Env.TickWorld(0.2f);
				TestEqual(TEXT("No predicted gameplay callback"), GReloadStartedCount, 0);
				TestEqual(TEXT("No fake local insert"), GReloadStepCommittedCount, 0);
				TestTrue(TEXT("Owner waiting for authority"), Ability->IsActive());
				Env.ASC->ClientEndAbility_Implementation(Handle, FGameplayAbilityActivationInfo{});
				TestEqual(TEXT("Unrelated activation did not end HUD"), Ends, 0);
				FGameplayAbilityActivationInfo Server;
				Server.ServerSetActivationPredictionKey(Key);
				if (bRemoteCancel)
				{
					Env.ASC->ClientCancelAbility_Implementation(Handle, Server);
				}
				else
				{
					Env.ASC->ClientEndAbility_Implementation(Handle, Server);
				}
				TestFalse(TEXT("Matching remote terminal stops reload"), Ability->IsActive());
				Env.ASC->ClientEndAbility_Implementation(Handle, Server);
				TestEqual(TEXT("GAS end alone never confirms a result"), Ends, 0);
				Item->OnEquipmentEventNative.Remove(Listener);
				Env.Pawn->SetRoleForTest(ROLE_Authority);
				Env.Manager->SetSimulatePredictingClientForTest(false);
			}
		});

		It("auto reloads once on the last paid shot and respects manual reload, cancellation and reserve", [this]()
		{
			for (const bool bAutomatic : { false, true })
			{
				ResetTestCounters();
				FScopedGASWorld Env;
				auto* Def{ MakeResourceFireDefinition(2.f, TInstancedStruct<FEquipmentTriggerMode>::Make<FTriggerMode_Instant>()) };
				auto& Pool{ Def->Components[1].GetMutable<FTestGASResourceComponent>() };
				Pool.bAutoReloadWhenEmpty = bAutomatic;
				Pool.StageSeconds = .05f;
				Pool.InitialReserve = 1.f;
				Def->Components[2].GetMutable<FEquipmentComponent_AbilitySet>().Abilities.Add(
					{ UTestGASEquipmentReloadAbility::StaticClass(), 1, EquipmentTags::Action_Reload });
				auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
				Env.Manager->CompleteTransitionForTest(SlotRight());
				const auto* Fire{ Env.ASC->FindAbilitySpecFromClass(UTestGASResourceFireAbility::StaticClass()) };
				const auto* Reload{ Env.ASC->FindAbilitySpecFromClass(UTestGASEquipmentReloadAbility::StaticClass()) };
				if (!TestNotNull(TEXT("Weapon"), Item) || !TestNotNull(TEXT("Fire"), Fire) || !TestNotNull(TEXT("Reload"), Reload)) { return; }

				TestTrue(TEXT("First shot"), Env.ASC->TryActivateAbility(Fire->Handle));
				TestEqual(TEXT("Partial magazine stays idle"), GReloadStartedCount, 0);
				TestTrue(TEXT("Last shot"), Env.ASC->TryActivateAbility(Fire->Handle));
				TestEqual(TEXT("Both shots executed"), GRecordedFireCalls.Num(), 2);
				TestFalse(TEXT("Fire ended before reload"), Fire->IsActive());
				TestEqual(TEXT("Only opted-in magazines start"), Reload->IsActive(), bAutomatic);
				TestEqual(TEXT("One start at most"), GReloadStartedCount, bAutomatic ? 1 : 0);
				if (bAutomatic) { Env.ASC->CancelAbilityHandle(Reload->Handle); }
				TestTrue(TEXT("Dry press"), Env.ASC->TryActivateAbility(Fire->Handle));
				TestEqual(TEXT("No extra shot"), GRecordedFireCalls.Num(), 2);
				TestEqual(TEXT("Dry press can restart an interrupted auto reload"), Reload->IsActive(), bAutomatic);
				if (!bAutomatic) { TestTrue(TEXT("Manual reload still works"), Env.ASC->TryActivateAbility(Reload->Handle)); }
				Env.TickWorld(.1f);
				FEquipmentResourceQuery Info;
				TestTrue(TEXT("One spare loaded by the normal stage"), Item->QueryResourceInfo({}, Info) && Info.CurrentAmount == 1.f);
				TestEqual(TEXT("Only one transfer"), GReloadStepCommittedCount, 1);
				TestTrue(TEXT("Use last spare"), Env.ASC->TryActivateAbility(Fire->Handle));
				TestFalse(TEXT("No reload without reserve"), Reload->IsActive());
			}
		});

		It("only auto reloads the paid magazine when a burst runs out mid-batch", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Def{ MakeResourceFireDefinition(2.f, WaitForShots(.05, 3)) };
			auto& Abilities{ Def->Components[2].GetMutable<FEquipmentComponent_AbilitySet>().Abilities };
			Abilities[0].AbilityClass = UTestGASNamedFireAbility::StaticClass();
			Abilities.Add({ UTestGASEquipmentReloadAbility::StaticClass(), 1, ActionAlt() });
			Abilities.Add({ UTestGASNamedReloadAbility::StaticClass(), 1, EquipmentTags::Action_Reload });
			Def->Components[1].GetMutable<FTestGASResourceComponent>().InitialCurrent = 0.f;
			const int32 PaidIndex{ Def->Components.AddDefaulted() };
			auto& Paid{ Def->Components[PaidIndex].InitializeAs<FTestGASResourceComponent>() };
			Paid.ResourceIdTag = EquipmentTags::Action_Reload;
			Paid.bAutoReloadWhenEmpty = true;
			Paid.StageSeconds = .2f;
			auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
			Env.Manager->CompleteTransitionForTest(SlotRight());
			const auto* Fire{ Env.ASC->FindAbilitySpecFromClass(UTestGASNamedFireAbility::StaticClass()) };
			const auto* Reload{ Env.ASC->FindAbilitySpecFromClass(UTestGASNamedReloadAbility::StaticClass()) };
			if (!TestNotNull(TEXT("Weapon"), Item) || !TestNotNull(TEXT("Fire"), Fire) || !TestNotNull(TEXT("Reload"), Reload)) { return; }
			auto* Ability{ Cast<UTestGASNamedFireAbility>(Fire->GetPrimaryInstance()) };
			if (!TestNotNull(TEXT("Instanced fire"), Ability)) { return; }
			FPredictionKey Key;
			Key.Current = 17;
			FGameplayAbilityActivationInfo Authority;
			Authority.ServerSetActivationPredictionKey(Key);
			Ability->CallActivateAbility(Fire->Handle, Env.ASC->AbilityActorInfo.Get(), Authority);
			Env.TickWorld(.1f);
			TestEqual(TEXT("Two shots for two rounds"), GRecordedFireCalls.Num(), 2);
			const auto& Decisions{ Item->GetLocalStateView(PaidIndex).Get<FTestGASResourceLocalState>().AuthorityDecisions };
			TestTrue(TEXT("Skipped third shot settles before closing the activation"), Decisions.Num() == 2
				&& Decisions[0].ActivationId == Key.Current && Decisions[0].Attempt == 3
				&& Decisions[1].SameActivation(Decisions[0]) && Decisions[1].Attempt == 0);
			TestTrue(TEXT("Named reload active"), Reload->IsActive());
			TestEqual(TEXT("Default reload never started"), GReloadStartedCount, 0);
			Env.TickWorld(.25f);
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Paid pool refilled"), Item->QueryResourceInfo(EquipmentTags::Action_Reload, Info) && Info.CurrentAmount == 4.f);
			TestTrue(TEXT("First pool untouched"), Item->QueryResourceInfo({}, Info) && Info.CurrentAmount == 0.f);
		});

		It("notifies only executed shots in an untagged catch-up batch and blocks once empty", [this]()
		{
			ResetTestCounters();

			FScopedGASWorld Env;

			auto* Def{ MakeResourceFireDefinition(2.0f, TInstancedStruct<FEquipmentTriggerMode>::Make<FTriggerMode_Instant>()) };
			auto* Inst{ Env.Manager->AddEquipment({ Def, SlotRight(), false }) };
			TestNotNull(TEXT("Weapon slotted"), Inst);

			Env.Manager->RequestEquipSlot(SlotRight());
			Env.Manager->CompleteTransitionForTest(SlotRight());
			TestEqual(TEXT("Fire ability granted"), Env.ASC->GetActivatableAbilities().Num(), 1);

			const auto& InstantSpec{ Env.ASC->GetActivatableAbilities()[0] };
			auto* Ability{ Cast<UTestGASResourceFireAbility>(InstantSpec.GetPrimaryInstance()) };
			if (!TestNotNull(TEXT("Instant action instance"), Ability))
			{
				return;
			}
			FEquipmentResourceQuery Info;
			Ability->SetPaymentForTest(false, false, 1.0f);
			auto& Local{ FEquipmentTestAccess::Local(*Inst, 1).Get<FTestGASResourceLocalState>() };
			Local.bMechanicalLock = true;
			TestTrue(TEXT("Free action checks its chamber"), Env.ASC->TryActivateAbility(InstantSpec.Handle));
			TestTrue(TEXT("A waived debit cannot bypass the mechanical lock"), GRecordedFireCalls.IsEmpty());
			Local.bMechanicalLock = false;
			TestTrue(TEXT("Free instant action"), Env.ASC->TryActivateAbility(InstantSpec.Handle));
			TestTrue(TEXT("Free action preserves pool"), Inst->QueryResourceInfo({}, Info) && Info.CurrentAmount == 2.0f);
			TestEqual(TEXT("Free action skips GAS"), Ability->AppliedCosts, 0);
			Ability->SetPaymentForTest(true, true, 1.5f);
			TestTrue(TEXT("Paid instant action"), Env.ASC->TryActivateAbility(InstantSpec.Handle));
			TestTrue(TEXT("Action price applied exactly"), Inst->QueryResourceInfo({}, Info) && Info.CurrentAmount == 0.5f);
			TestEqual(TEXT("Paid action uses GAS once"), Ability->AppliedCosts, 1);
			TestEqual(TEXT("Same trigger supported both actions"), GRecordedFireCalls.Num(), 2);
			Ability->SetPaymentForTest(true, false, 0.5f);
			Ability->bFailLaunch = true;
			int32 FailedShotNotifies{};
			const auto NotifyHandle{ Inst->OnShotFiredNative.AddLambda([&](UEquipmentInstance&) { ++FailedShotNotifies; }) };
			TestTrue(TEXT("Action entered the launch path"), Env.ASC->TryActivateAbility(InstantSpec.Handle));
			Inst->OnShotFiredNative.Remove(NotifyHandle);
			TestEqual(TEXT("Late failure compensates once"), Ability->CompensationCount, 1);
			TestEqual(TEXT("Compensation receives exact price"), Ability->LastCompensatedAmount, 0.5f);
			TestEqual(TEXT("Failed launch publishes no shot"), FailedShotNotifies, 0);
			GRecordedFireCalls.Reset();

			auto* WaitDef{ MakeResourceFireDefinition(2.0f, WaitForShots(0.05, 3)) };
			Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Replaced.GetTag());
			auto* WaitInst{ Env.Manager->AddEquipment({ WaitDef, SlotRight(), false }) };
			Env.Manager->RequestEquipSlot(SlotRight());
			Env.Manager->CompleteTransitionForTest(SlotRight());
			const FGameplayAbilitySpecHandle WaitFireHandle = Env.ASC->GetActivatableAbilities()[0].Handle;

			int32 Shots{ 0 };
			const FDelegateHandle ShotHandle{ WaitInst->OnShotFiredNative.AddLambda([&Shots](UEquipmentInstance&) { ++Shots; }) };
			int32 Queries{ 0 };
			WaitInst->ResolveShot.BindLambda([&](const UEquipmentInstance&, FEquipmentShotSolution& Result)
			{
				++Queries;
				Result.bValid = true;
				Result.ShotSequence = 17 + Shots;
			});
			TestTrue(TEXT("WaitFire activates with two rounds for a three-shot batch"), Env.ASC->TryActivateAbility(WaitFireHandle));
			Env.TickWorld(0.1f);
			TestEqual(TEXT("Two shots fired"), GRecordedFireCalls.Num(), 2);
			TestEqual(TEXT("Only the successful part of the batch notified"), Shots, 2);
			if (GRecordedFireCalls.Num() == 2)
			{
				TestEqual(TEXT("ExecuteTrigger gets prepared sample"), GRecordedFireCalls[0].ResolvedSequence, 17);
				TestEqual(TEXT("Catch-up resolves a fresh sample"), GRecordedFireCalls[1].ResolvedSequence, 18);
			}
			TestTrue(TEXT("Resource pool resolves"), WaitInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("0 remaining after shot"), FMath::IsNearlyEqual(Info.CurrentAmount, 0.0f, 1e-4f));

			// An empty magazine must not start another recoil impulse.
			TestTrue(TEXT("WaitFire enters trigger check"), Env.ASC->TryActivateAbility(WaitFireHandle));
			Env.TickWorld(0.1f);
			TestEqual(TEXT("Empty magazine blocked the entire next batch"), GRecordedFireCalls.Num(), 2);
			TestEqual(TEXT("No notification on dry fire"), Shots, 2);
			TestEqual(TEXT("No trace on failed costs"), Queries, 2);
			WaitInst->ResolveShot.Unbind();
			WaitInst->OnShotFiredNative.Remove(ShotHandle);
		});

		It("pairs start and end events on synchronous and pending cancellation and ignores late commits", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Item{ EquipReloadItem(Env, 2.0f, 4.0f, 0.05f, false) };
			if (!TestNotNull(TEXT("Reload item"), Item) || Env.ASC->GetActivatableAbilities().IsEmpty())
			{
				AddError(TEXT("Failed to grant reload"));
				return;
			}
			const auto Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
			int32 Starts{};
			int32 Ends{};
			float EndAmount{};
			const auto Listener{ Item->OnEquipmentEventNative.AddLambda(
				[&](UEquipmentInstance&, const FEquipmentEvent& Event)
				{
					if (Event.EventTag == EquipmentTags::Event_Reload_Started)
					{
						++Starts;
						if (Starts == 1)
						{
							Env.ASC->CancelAbilityHandle(Handle);
						}
					}
					else if (Event.EventTag == EquipmentTags::Event_Reload_Completed || Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
					{
						++Ends;
						if (const auto* Info{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() })
						{
							EndAmount = Info->ResourceSnapshot.CurrentAmount;
						}
					}
				}) };
			Env.ASC->TryActivateAbility(Handle);
			TestEqual(TEXT("Cancel during start listener sends the terminal event"), Ends, 1);
			TestEqual(TEXT("Deferred authority hook runs once"), GReloadInterruptedCount, 1);
			TestEqual(TEXT("No commit after synchronous cancel"), GReloadStepCommittedCount, 0);
			TestTrue(TEXT("Can restart"), Env.ASC->TryActivateAbility(Handle));
			Env.ASC->CancelAbilityHandle(Handle);
			Env.ASC->CancelAbilityHandle(Handle);
			FGameplayEventData Payload{};
			Env.ASC->HandleGameplayEvent(InputSecondary(), &Payload);
			TestEqual(TEXT("No commit after cancellation"), GReloadStepCommittedCount, 0);
			TestEqual(TEXT("One end per started activation"), Ends, 2);
			TestEqual(TEXT("Cancel preserves ammo"), EndAmount, 2.0f);
			TestTrue(TEXT("Activate after pending cancel"), Env.ASC->TryActivateAbility(Handle));
			Env.ASC->HandleGameplayEvent(InputSecondary(), &Payload);
			Env.TickWorld(0.1f);
			TestEqual(TEXT("Three starts"), Starts, 3);
			TestEqual(TEXT("Success sends exactly one more end"), Ends, 3);
			TestEqual(TEXT("Successful end reports final ammo"), EndAmount, 4.0f);
			TestFalse(TEXT("Full magazine blocks activation"), Env.ASC->TryActivateAbility(Handle));
			TestEqual(TEXT("Blocked activation sends no end"), Ends, 3);
			Item->OnEquipmentEventNative.Remove(Listener);
		});

		It("yields instant loops after 128 advances and resumes the same run next tick", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Item{ EquipReloadItem(Env, 0, 130, 0, true) };
			if (!TestNotNull(TEXT("Instant resource"), Item) || Env.ASC->GetActivatableAbilities().IsEmpty()) { return; }
			auto& Pool{ FEquipmentTestAccess::Replicated(*Item, 0).Get<FTestGASResourceRepState>() };
			Pool.Reserve = 130;
			const auto Handle{ Env.ASC->GetActivatableAbilities()[0].Handle };
			TestTrue(TEXT("Activate"), Env.ASC->TryActivateAbility(Handle));
			TestEqual(TEXT("Bounded work"), GReloadStepCommittedCount, 128);
			TestTrue(TEXT("Yielded, still active"), Env.ASC->FindAbilitySpecFromHandle(Handle)->IsActive());
			Env.TickWorld(0.01f);
			TestEqual(TEXT("Exactly 130 inserts"), GReloadStepCommittedCount, 130);
			TestEqual(TEXT("No duplicate start"), GReloadStartedCount, 1);
			TestFalse(TEXT("Ended on the last insert"), Env.ASC->FindAbilitySpecFromHandle(Handle)->IsActive());
		});

		It("gates reload, ignores both event channels and loops SingleUnit timers", [this]()
		{
			ResetTestCounters();

			FScopedGASWorld Env;

			const FGameplayTag MagInEventTag = InputSecondary();

			// Neither event channel may advance a timed stage.

			auto* Inst{ EquipReloadItem(Env, 4.0f, 4.0f, 0.05f, false) };

			const FGameplayAbilitySpecHandle ReloadHandle = Env.ASC->GetActivatableAbilities()[0].Handle;
			const FGameplayAbilitySpec* ReloadSpec = Env.ASC->FindAbilitySpecFromHandle(ReloadHandle);
			TestNotNull(TEXT("Reload ability spec granted"), ReloadSpec);

			// Full magazine blocks reload activation
			TestFalse(TEXT("Full mag blocks CanActivateAbility"), ReloadSpec->Ability->CanActivateAbility(ReloadHandle, Env.ASC->AbilityActorInfo.Get()));

			// Spend 2 rounds -> 2/4 remaining -> activation succeeds and waits for the timer
			TestTrue(TEXT("Spend round 1"), Inst->CommitConsumeResource(FGameplayTag()));
			TestTrue(TEXT("Spend round 2"), Inst->CommitConsumeResource(FGameplayTag()));
			TestTrue(TEXT("Reload activates with 2/4"), Env.ASC->TryActivateAbility(ReloadHandle));
			TestEqual(TEXT("OnReloadStarted called"), GReloadStartedCount, 1);
			FEquipmentEvent LocalEvent{};
			LocalEvent.EventTag = MagInEventTag;
			Inst->BroadcastEquipmentEvent(LocalEvent);
			TestTrue(TEXT("Local bus cannot advance the timer"), ReloadSpec->IsActive());
			TestEqual(TEXT("Local event cannot commit ammo"), GReloadStepCommittedCount, 0);

			FGameplayEventData EventData;
			Env.ASC->HandleGameplayEvent(MagInEventTag, &EventData);
			TestTrue(TEXT("ASC event cannot advance a stage"), ReloadSpec->IsActive());
			Env.TickWorld(0.1f);
			TestFalse(TEXT("Reload ended after timer"), ReloadSpec->IsActive());
			TestEqual(TEXT("One stage completed"), GReloadStepCommittedCount, 1);
			TestTrue(TEXT("Reload step committed"), GLastReloadStepSucceeded);

			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Mag refilled to 4"), FMath::IsNearlyEqual(Info.CurrentAmount, 4.0f, 1e-4f));

			// 2. Looping SingleUnit timer reload (1 -> 3 shells with 0.05s per shell)
			ResetTestCounters();
			Env.Manager->RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Replaced.GetTag());
			auto* ShotgunInst{ EquipReloadItem(Env, 1.0f, 3.0f, 0.05f, true) };
			int32 TimerEnds{};
			const auto Listener{ ShotgunInst->OnEquipmentEventNative.AddLambda(
				[&TimerEnds](UEquipmentInstance&, const FEquipmentEvent& Event)
				{
					if (Event.EventTag == EquipmentTags::Event_Reload_Completed || Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
					{
						++TimerEnds;
					}
				}) };

			const FGameplayAbilitySpecHandle ShotgunReloadHandle = Env.ASC->GetActivatableAbilities()[0].Handle;
			const FGameplayAbilitySpec* ShotgunReloadSpec = Env.ASC->FindAbilitySpecFromHandle(ShotgunReloadHandle);
			TestTrue(TEXT("Shotgun reload activates"), Env.ASC->TryActivateAbility(ShotgunReloadHandle));

			// Tick 1: commits 2nd shell, keeps looping for 3rd
			Env.TickWorld(0.06f);
			TestTrue(TEXT("Resource pool resolves"), ShotgunInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Shell count = 2 after step 1"), FMath::IsNearlyEqual(Info.CurrentAmount, 2.0f, 1e-4f));
			TestTrue(TEXT("Still active for 3rd shell"), ShotgunReloadSpec->IsActive());
			TestEqual(TEXT("No end between shells"), TimerEnds, 0);
			Env.ASC->CancelAbilityHandle(ShotgunReloadHandle);
			Env.TickWorld(0.06f);
			TestEqual(TEXT("Timer cancellation sends one end"), TimerEnds, 1);
			TestEqual(TEXT("No further steps after cancel"), GReloadStepCommittedCount, 1);
			TestTrue(TEXT("Resume from partial magazine"), Env.ASC->TryActivateAbility(ShotgunReloadHandle));

			// Tick 2: commits 3rd shell, full -> ends
			Env.TickWorld(0.06f);
			TestTrue(TEXT("Resource pool resolves"), ShotgunInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Shell count = 3 after step 2"), FMath::IsNearlyEqual(Info.CurrentAmount, 3.0f, 1e-4f));
			TestFalse(TEXT("Shotgun reload ended once full"), ShotgunReloadSpec->IsActive());
			TestEqual(TEXT("Total step commits = 2"), GReloadStepCommittedCount, 2);
			TestEqual(TEXT("Timer success sends one end"), TimerEnds, 2);
			ShotgunInst->OnEquipmentEventNative.Remove(Listener);
		});

		It("advances a delayed client timer past an acknowledged shot without paying or firing it twice", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;
			auto* Def{ MakeResourceFireDefinition(5.f, WaitForShots(0., 2)) };
			auto* Item{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
			if (!TestNotNull(TEXT("Equipped"), Item)
				|| !TestEqual(TEXT("One ability"), Env.ASC->GetActivatableAbilities().Num(), 1)) return;
			const auto& Spec{ Env.ASC->GetActivatableAbilities()[0] };
			auto* Ability{ Cast<UTestGASResourceFireAbility>(Spec.GetPrimaryInstance()) };
			if (!TestNotNull(TEXT("Instanced fire ability"), Ability)) return;

			Env.Manager->SetSimulatePredictingClientForTest(true);
			Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);
			FPredictionKey Key;
			{
				FScopedPredictionWindow Window{ Env.ASC, true };
				Key = Env.ASC->ScopedPredictionKey;
				FGameplayAbilityActivationInfo Predicted;
				Predicted.SetPredicting(Key);
				Ability->CallActivateAbility(Spec.Handle, Env.ASC->AbilityActorInfo.Get(), Predicted);
			}
			// Simulate the replicated baseline arriving before the timer's two-shot batch.
			Env.Pawn->SetRoleForTest(ROLE_Authority);
			Env.Manager->SetSimulatePredictingClientForTest(false);
			FEquipmentTestAccess::Replicated(*Item, 1).Get<FTestGASResourceRepState>().Current = 4.f;
			Item->NotifyShotFired({ Key.Current, 1, static_cast<uint32>(Item->GetInstanceSerialId()) });
			Env.Manager->SetSimulatePredictingClientForTest(true);
			Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);
			Env.TickWorld(.05f);

			const auto& Local{ FEquipmentTestAccess::Local(*Item, 1).Get<FTestGASResourceLocalState>() };
			TestTrue(TEXT("Only attempt two is predicted"), Local.Operations.Num() == 1
				&& Local.Operations.CreateConstIterator().Value().Attempt == 2);
			TestEqual(TEXT("Only one local execution"), GRecordedFireCalls.Num(), 1);
			FEquipmentResourceQuery Balance;
			TestTrue(TEXT("Magazine readable"), Item->QueryResourceInfo({}, Balance));
			TestEqual(TEXT("Only one additional debit"), Balance.CurrentAmount, 3.f);
			Env.Pawn->SetRoleForTest(ROLE_Authority);
			Env.Manager->SetSimulatePredictingClientForTest(false);
		});

		It("correlates timer shots after the prediction window closes and settles rejected activations and partial batches", [this]()
		{
			ResetTestCounters();
			FScopedGASWorld Env;

			auto* Def{ MakeResourceFireDefinition(5.0f, WaitForShots(0.0, 2)) };
			UEquipmentInstance* Inst{ Env.Manager->AddEquipment({ Def, SlotRight(), true }) };
			TestNotNull(TEXT("Weapon equipped"), Inst);
			if (!Inst)
			{
				return;
			}

			if (!TestEqual(TEXT("One fire spec"), Env.ASC->GetActivatableAbilities().Num(), 1))
			{
				return;
			}
			const FGameplayAbilitySpec& Spec{ Env.ASC->GetActivatableAbilities()[0] };
			const FGameplayAbilitySpecHandle FireHandle{ Spec.Handle };
			UTestGASResourceFireAbility* Ability{ Cast<UTestGASResourceFireAbility>(Spec.GetPrimaryInstance()) };
			FTestGASResourceLocalState* Local{ FEquipmentTestAccess::Local(*Inst, 1).GetPtr<FTestGASResourceLocalState>() };
			if (!TestNotNull(TEXT("Instanced fire ability"), Ability) || !TestNotNull(TEXT("Resource state"), Local))
			{
				return;
			}
			TArray<FEquipmentResourceOperation> Fired;
			TArray<FEquipmentResourceOperation> Settled;
			const auto FiredHandle{ Inst->OnShotFiredNative.AddLambda([&](UEquipmentInstance& Item)
			{
				Fired.Add(Item.GetCurrentShotOperation());
			}) };
			const auto SettledHandle{ Inst->OnShotAttemptsResolved.AddLambda(
				[&](UEquipmentInstance&, FEquipmentResourceOperation Through) { Settled.Add(Through); }) };
			Env.Manager->SetSimulatePredictingClientForTest(true);
			Env.Pawn->SetRoleForTest(ROLE_AutonomousProxy);

			FEquipmentResourceQuery Info;
			FPredictionKey PredKey;
			{
				FScopedPredictionWindow PredictionWindow{ Env.ASC, true };
				PredKey = Env.ASC->ScopedPredictionKey;
				TestTrue(TEXT("Valid prediction key created"), PredKey.IsValidForMorePrediction());
				FGameplayAbilityActivationInfo Predicted;
				Predicted.SetPredicting(PredKey);
				Ability->CallActivateAbility(FireHandle, Env.ASC->AbilityActorInfo.Get(), Predicted);
			}
			TestFalse(TEXT("Timer has no scoped key"), Env.ASC->ScopedPredictionKey.IsValidForMorePrediction());
			Env.TickWorld(0.05f);
			TestTrue(TEXT("Query after predicted fire"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestEqual(TEXT("Two delayed debits"), Info.CurrentAmount, 3.0f);
			TestTrue(TEXT("Pending prediction flag set"), Info.bHasPendingPrediction);
			const FEquipmentResourceOperation SecondShot{ PredKey.Current, 2, 1 };
			TestTrue(TEXT("Second shot carries the activation key and its own ordinal"),
				Local->Operations.Contains(2) && SecondShot.Resolves(Local->Operations.FindChecked(2)));
			TestTrue(TEXT("Both fired notifications identify their delayed attempts"), Fired.Num() == 2
				&& Fired[0].SameActivation(SecondShot) && Fired[0].Attempt == 1 && SecondShot.Resolves(Fired[1]));
			TestFalse(TEXT("Shot identity scoped to notification"), Inst->GetCurrentShotOperation().IsAttempt());

			// Simulate server rejection of the prediction key via the GAS rejection RPC.
			Env.ASC->ClientActivateAbilityFailed_Implementation(FireHandle, PredKey.Current);

			TestTrue(TEXT("Query after rejection"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestEqual(TEXT("Activation rejection restores both shots"), Info.CurrentAmount, 5.0f);
			TestTrue(TEXT("GAS rejection closes the predicted shot stream"), Settled.Num() == 1
				&& Settled[0].SameActivation(SecondShot) && Settled[0].Attempt == 0);
			Settled.Reset();
			TestFalse(TEXT("Pending prediction flag cleared after rejection"), Info.bHasPendingPrediction);

			Env.Pawn->SetRoleForTest(ROLE_Authority);
			Env.Manager->SetSimulatePredictingClientForTest(false);
			// Simulate an accepted activation where authority can only afford one shot.
			FEquipmentTestAccess::Replicated(*Inst, 1).GetPtr<FTestGASResourceRepState>()->Current = 1.0f;
			FGameplayAbilityActivationInfo Authority;
			Authority.ServerSetActivationPredictionKey(PredKey);
			Ability->CallActivateAbility(FireHandle, Env.ASC->AbilityActorInfo.Get(), Authority);
			Env.TickWorld(0.05f);
			TestTrue(TEXT("Only accepted shot fires on authority"), Fired.Num() == 3 && Fired[0].Resolves(Fired[2]));
			TestTrue(TEXT("Authority settles failed shot then closes the stream"), Settled.Num() == 2
				&& SecondShot.Resolves(Settled[0]) && Settled[1].Attempt == 0 && Settled[1].SameActivation(SecondShot));
			Inst->OnShotFiredNative.Remove(FiredHandle);
			Inst->OnShotAttemptsResolved.Remove(SettledHandle);
			if (TestEqual(TEXT("Authority rejects shot 2 and closes the activation"), Local->AuthorityDecisions.Num(), 2))
			{
				TestTrue(TEXT("Only the failed attempt was rejected"), SecondShot.Resolves(Local->AuthorityDecisions[0]));
				TestEqual(TEXT("Final decision closes activation"), Local->AuthorityDecisions[1].Attempt, 0);
				TestTrue(TEXT("Final decision covers late predictions"), Local->AuthorityDecisions[1].Resolves(SecondShot));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
