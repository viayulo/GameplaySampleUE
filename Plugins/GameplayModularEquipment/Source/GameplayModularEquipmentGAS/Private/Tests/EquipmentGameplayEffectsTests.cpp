#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayEffects.h"
#include "EquipmentGameplayEffectsTestTypes.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/EquipmentTestWorld.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentGameplayEffectsTest, "Equipment.GAS.ActionEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentGameplayEffectsTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
	UWorld* const World{ FixtureWorld.World };
	if (!TestNotNull(TEXT("Test world"), World)) { return false; }
	auto* Pawn{ World->SpawnActor<APawn>() };
	auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
	const auto TestSlot{ RemoveReason_Dropped.GetTag() };
	Manager->SetSlotConfigsForTest({ { TestSlot, {} } });
	Manager->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Manager->ApplyLoadout();
	auto* Item{ Manager->AddEquipment({ NewObject<UEquipmentDefinition>(), TestSlot, false }) };
	if (!TestNotNull(TEXT("An empty definition can host an action"), Item)) return false;
	TestFalse(TEXT("No ASC"), FEquipmentGameplayEffects::Begin(*Item).IsValid());
	auto* ASC{ NewObject<UEquipmentGameplayEffectsTestASC>(Pawn) };
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Pawn, Pawn);
	Manager->SetSimulatePredictingClientForTest(true);
	TestFalse(TEXT("Owner prediction cannot grant authority effects"), FEquipmentGameplayEffects::Begin(*Item).IsValid());
	Manager->SetSimulatePredictingClientForTest(false);
	const auto Scope{ FEquipmentGameplayEffects::Begin(*Item) };
	if (!TestTrue(TEXT("Authority action started"), Scope.IsValid())) return false;

	const auto Loop{ RejectReason_RateLimited.GetTag() };
	const auto Pulse{ RejectReason_Blocked.GetTag() };
	const auto Granted{ RemoveReason_Consumed.GetTag() };
	TestFalse(TEXT("No tag"), Scope->ExecuteCue({}));
	TestTrue(TEXT("One-shot"), Scope->ExecuteCue(Pulse, 1.25f, 0.8f));
	TestEqual(TEXT("Executed once"), ASC->Executions, 1);
	TestTrue(TEXT("Cue context works without a visual actor"), ASC->LastCue.SourceObject.Get() == Item &&
		ASC->LastCue.Instigator.Get() == Pawn && !ASC->LastCue.EffectCauser.IsValid() &&
		ASC->LastCue.RawMagnitude == 1.25f && ASC->LastCue.NormalizedMagnitude == 0.8f);
	TestTrue(TEXT("Loop"), Scope->StartLoop(Loop));
	TestTrue(TEXT("Loop active"), ASC->IsGameplayCueActive(Loop));
	const auto Concurrent{ FEquipmentGameplayEffects::Begin(*Item) };
	if (!TestTrue(TEXT("Concurrent action started"), Concurrent.IsValid())) return false;
	TestFalse(TEXT("Another action cannot take ownership of an existing loop"), Concurrent->StartLoop(Loop));
	Concurrent->End();
	TestTrue(TEXT("First action still owns its loop"), ASC->IsGameplayCueActive(Loop));
	TestTrue(TEXT("Revocable grant"), Scope->ApplyEffect(UEquipmentGameplayEffectsTestGrant::StaticClass(), 1.f, FGameplayTagContainer{ Granted }));
	TestTrue(TEXT("Dynamic tag"), ASC->HasMatchingGameplayTag(Granted));
	Scope->End();
	Scope->End();
	TestFalse(TEXT("End cancels loop"), ASC->IsGameplayCueActive(Loop));
	TestFalse(TEXT("End releases grant"), ASC->HasMatchingGameplayTag(Granted));
	TestFalse(TEXT("No reuse"), Scope->ExecuteCue(Pulse));

	const auto Next{ FEquipmentGameplayEffects::Begin(*Item) };
	if (!TestTrue(TEXT("Next action"), Next.IsValid())) return false;
	TestTrue(TEXT("Replay loop"), Next->StartLoop(Loop));
	TestTrue(TEXT("Second grant"), Next->ApplyEffect(UEquipmentGameplayEffectsTestGrant::StaticClass(), 1.f, FGameplayTagContainer{ Granted }));
	TestTrue(TEXT("Remove item"), Manager->RemoveEquipment(TestSlot, RemoveReason_Dropped));
	TestFalse(TEXT("Unslot releases loop and effect"), ASC->IsGameplayCueActive(Loop) || ASC->HasMatchingGameplayTag(Granted));
	TestFalse(TEXT("Stale action"), Next->ExecuteCue(Pulse));
	TestEqual(TEXT("No replay"), ASC->Executions, 1);

	auto* Other{ Manager->AddEquipment({ NewObject<UEquipmentDefinition>(), TestSlot, false }) };
	if (!TestNotNull(TEXT("Replacement"), Other)) return false;
	auto* Effect{ GetMutableDefault<UEquipmentGameplayEffectsTestGrant>() };
	const auto* Property{ FindFProperty<FProperty>(UGameplayEffect::StaticClass(), TEXT("StackingType")) };
	if (!TestNotNull(TEXT("Stacking property"), Property)) return false;
	auto& Stacking{ *Property->ContainerPtrToValuePtr<EGameplayEffectStackingType>(Effect) };
	TGuardValue<EGameplayEffectStackingType> Guard{ Stacking, EGameplayEffectStackingType::AggregateByTarget };
	const auto External{ ASC->ApplyGameplayEffectToSelf(Effect, 1.f, ASC->MakeEffectContext()) };
	{
		const auto StackScope{ FEquipmentGameplayEffects::Begin(*Other) };
		if (!TestTrue(TEXT("Stacking action"), StackScope.IsValid())) return false;
		TestFalse(TEXT("Reject shared revocable grant"), StackScope->ApplyEffect(Effect->GetClass()));
		TestEqual(TEXT("External grant unaffected"), ASC->GetCurrentStackCount(External), 1);
		TestTrue(TEXT("Opt in to persistent stacking"), StackScope->ApplyEffect(Effect->GetClass(), 1.f, {}, false));
		TestTrue(TEXT("Scoped loop"), StackScope->StartLoop(Loop));
	}
	TestFalse(TEXT("Releasing action stops loop"), ASC->IsGameplayCueActive(Loop));
	TestEqual(TEXT("Persistent stack preserved"), ASC->GetCurrentStackCount(External), 2);
	ASC->RemoveActiveGameplayEffect(External);
	return true;
}

#endif
