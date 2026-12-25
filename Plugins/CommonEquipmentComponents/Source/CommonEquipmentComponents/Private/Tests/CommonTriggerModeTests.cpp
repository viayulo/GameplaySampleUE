#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Tests/EquipmentTestManager.h"
#include "Components/EquipmentComponent_Animation.h"
#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Containers/Array.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentShot.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentStatTypes.h"
#include "EquipmentStateRegistry.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "GlobalSystems/EquipmentGlobalSystem_EquipmentActor.h"
#include "GlobalSystems/EquipmentGlobalSystem_Resource.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "Templates/Casts.h"
#include "Tests/EquipmentActorTestTypes.h"
#include "Tests/EquipmentResourceTestTypes.h"
#include "Tests/EquipmentTriggerTestTypes.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Auto.h"
#include "Trigger/TriggerMode_AutoUnstoppable.h"
#include "Trigger/TriggerMode_Binary.h"
#include "Trigger/TriggerMode_Burst.h"
#include "Trigger/TriggerMode_ChargeAndAutoRelease.h"
#include "Trigger/TriggerMode_ChargeAndWaitForRelease.h"
#include "Trigger/TriggerMode_SemiAuto.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/EquipmentDebugTypes.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAttachmentRates, "Equipment.Common.AttachmentStats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAttachmentRates::RunTest(const FString&)
{
	for (float Rate : { 1.25f, .7f })
	{
		const auto Check{ [&](const FEquipmentTriggerMode& Mode, bool bContinuous)
		{
			FEquipmentTriggerRuntimeState Runtime;
			const FEquipmentTriggerContext Context{ Runtime, Mode.EnsureModeStateInitialized(Runtime), 1., Rate };
			TestEqual(TEXT("Press"), Mode.OnPress(Context).Type, EEquipmentTriggerEventType::Trigger);
			const auto Event{ Mode.OnTriggerResult(Context, true) };
			const double Expected{ 1. + .1 / Rate };
			TestTrue(TEXT("Cadence"), FMath::IsNearlyEqual(Runtime.NextTriggerTime, Expected, 1.e-5));
			if (bContinuous) TestTrue(TEXT("Wait interval"), FMath::IsNearlyEqual(Event.WaitUntilTime, Expected, 1.e-5));
		} };
		FTriggerMode_SemiAuto Semi;
		Semi.MaxRPM = 600.f;
		Check(Semi, false);
		FTriggerMode_Auto Auto;
		Auto.RPM = 600.f;
		Check(Auto, true);
		FTriggerMode_Burst Burst;
		Burst.BurstRPM = 600.f;
		Check(Burst, true);
	}
	return true;
}

BEGIN_DEFINE_SPEC(
	FCommonTriggerModesSpec,
	"Equipment.Common.TriggerModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	static FEquipmentTriggerContext MakeCtx(const FEquipmentTriggerMode& Mode, FEquipmentTriggerRuntimeState& Runtime, const double Now)
	{
		return FEquipmentTriggerContext(Runtime, Mode.EnsureModeStateInitialized(Runtime), Now);
	}

	static FConstStructView ModeStateView(const FEquipmentTriggerRuntimeState& Runtime)
	{
		return Runtime.ModeState.IsValid()
			? FConstStructView(Runtime.ModeState.GetScriptStruct(), Runtime.ModeState.GetMemory())
			: FConstStructView();
	}

END_DEFINE_SPEC(FCommonTriggerModesSpec)

void FCommonTriggerModesSpec::Define()
{
	It("keeps built-in events, deadlines, progress and shot counts unchanged with owner tags", [this]()
	{
		const FGameplayTagContainer Tags{ EquipmentTags::Stat_TriggerRate.GetTag() };
		const auto Check = [this, &Tags](const FEquipmentTriggerMode& Mode)
		{
			FEquipmentTriggerRuntimeState Baseline;
			FEquipmentTriggerRuntimeState Tagged;
			auto Dispatch = [&](double Now, auto Callback)
			{
				const auto A{ Callback(MakeCtx(Mode, Baseline, Now)) };
				const auto B{ Callback(FEquipmentTriggerContext{ Tagged, Mode.EnsureModeStateInitialized(Tagged), Now, 1, 1, Tags }) };
				TestEqual(TEXT("Event"), B.Type, A.Type);
				TestEqual(TEXT("Event tag"), B.EventTag, A.EventTag);
				TestEqual(TEXT("Deadline"), B.WaitUntilTime, A.WaitUntilTime);
				TestEqual(TEXT("Power"), B.NormalizedPower, A.NormalizedPower);
				TestEqual(TEXT("Shot batch"), B.ShotCount, A.ShotCount);
				TestTrue(TEXT("Cadence"), B.bBypassCadence == A.bBypassCadence);
				TestEqual(TEXT("Chamber"), Tagged.NextTriggerTime, Baseline.NextTriggerTime);
				TestEqual(TEXT("Activation shots"), Tagged.ShotsThisActivation, Baseline.ShotsThisActivation);
				TestEqual(TEXT("Progress"), Mode.GetNormalizedProgress(Tagged, ModeStateView(Tagged), Now + 0.05),
					Mode.GetNormalizedProgress(Baseline, ModeStateView(Baseline), Now + 0.05));
				return A;
			};
			double Now{ 1.0 };
			auto Event{ Dispatch(Now, [&](const auto& Ctx) { return Mode.OnPress(Ctx); }) };
			for (int32 Step{}; Step < 6; ++Step)
			{
				if (Event.Type == EEquipmentTriggerEventType::Trigger)
				{
					Event = Dispatch(Now, [&](const auto& Ctx) { return Mode.OnTriggerResult(Ctx, true); });
				}
				else if (Event.Type == EEquipmentTriggerEventType::WaitUntil)
				{
					Now = Event.WaitUntilTime;
					Event = Dispatch(Now, [&](const auto& Ctx) { return Mode.OnWaitElapsed(Ctx); });
				}
				else { break; }
			}
			Now += 0.25;
			Event = Dispatch(Now, [&](const auto& Ctx) { return Mode.OnRelease(Ctx); });
			if (Event.Type == EEquipmentTriggerEventType::Trigger)
			{
				(void)Dispatch(Now, [&](const auto& Ctx) { return Mode.OnTriggerResult(Ctx, true); });
			}
			(void)Dispatch(Now, [&](const auto& Ctx) { return Mode.OnCancel(Ctx); });
		};
		Check(FTriggerMode_SemiAuto{});
		Check(FTriggerMode_Auto{});
		Check(FTriggerMode_AutoUnstoppable{});
		Check(FTriggerMode_Burst{});
		Check(FTriggerMode_Binary{});
		Check(FTriggerMode_ChargeAndAutoRelease{});
		Check(FTriggerMode_ChargeAndWaitForRelease{});
	});

	It("lets a cover condition change a decision without switching modes or resetting cadence", [this]()
	{
		// The fixture uses existing distinct tags so it needs no project tag registration.
		const FGameplayTag InCover{ EquipmentTags::Stat_TriggerRate };
		const FGameplayTag Aiming{ EquipmentTags::Stat_ChargeRate };
		FEquipmentComponent_TriggerMode Trigger;
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Auto>();
		auto& Cover{ Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestTriggerMode_Cover>() };
		FGameplayTagQueryExpression Condition;
		Condition.AllExprMatch()
			.AddExpr(FGameplayTagQueryExpression{}.AllTagsMatch().AddTag(InCover))
			.AddExpr(FGameplayTagQueryExpression{}.NoTagsMatch().AddTag(Aiming));
		Cover.CoverCondition = FGameplayTagQuery::BuildQuery(Condition);
		FComponentState_TriggerMode Selector;
		Selector.ActiveModeIndex = 1;
		FEquipmentTriggerRuntimeState State;
		FGameplayTagContainer Tags;
		auto Press = [&]()
		{
			const auto* Mode{ Trigger.GetModeAt(Selector.ActiveModeIndex) };
			return Mode->OnPress({ State, Mode->EnsureModeStateInitialized(State), 1.0, 1, 1, Tags }).Type;
		};
		TestEqual(TEXT("Exposed"), Press(), EEquipmentTriggerEventType::Blocked);
		Tags.AddTag(InCover);
		Tags.AddTag(Aiming);
		TestEqual(TEXT("Aiming excluded"), Press(), EEquipmentTriggerEventType::Blocked);
		Tags.RemoveTag(Aiming);
		TestEqual(TEXT("In cover"), Press(), EEquipmentTriggerEventType::Trigger);
		TestEqual(TEXT("Covered shot completes"), Cover.OnTriggerResult(MakeCtx(Cover, State, 1.0), true).Type, EEquipmentTriggerEventType::Complete);
		const double Next{ State.NextTriggerTime };
		Tags.Reset();
		TestEqual(TEXT("Exposed again"), Press(), EEquipmentTriggerEventType::Blocked);
		TestTrue(TEXT("Cadence preserved"), Next > 1.0 && State.NextTriggerTime == Next);
		TestEqual(TEXT("Same mode"), Selector.ActiveModeIndex, 1);
	});

	Describe("SemiAuto", [this]()
	{
		It("fires once per press, respects MaxRPM, and fires pre-input buffered press when WaitUntil elapses", [this]()
		{
			FTriggerMode_SemiAuto Mode;
			Mode.MaxRPM = 600.0f; // 0.1s cooldown
			Mode.PreInputBufferWindow = 0.05f;

			FEquipmentTriggerRuntimeState Runtime;

			// Press at t=1.0 -> fires immediately, cooldown ends at 1.1
			const FEquipmentTriggerEvent P1 = Mode.OnPress(MakeCtx(Mode, Runtime, 1.0));
			TestEqual(TEXT("First press fires"), P1.Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("OnTriggerResult completes"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 1.0), true).Type, EEquipmentTriggerEventType::Complete);
			TestTrue(TEXT("NextTriggerTime = 1.1"), FMath::IsNearlyEqual(Runtime.NextTriggerTime, 1.1, 1e-6));

			// Too early at t=1.02 (0.08s remaining > 0.05s buffer window) -> Blocked
			const FEquipmentTriggerEvent TooEarly = Mode.OnPress(MakeCtx(Mode, Runtime, 1.02));
			TestEqual(TEXT("Outside buffer window is Blocked"), TooEarly.Type, EEquipmentTriggerEventType::Blocked);

			// Inside buffer window at t=1.07 (0.03s remaining <= 0.05s) -> WaitUntil(1.1), Release keeps alive, WaitElapsed fires
			const FEquipmentTriggerEvent Buffered = Mode.OnPress(MakeCtx(Mode, Runtime, 1.07));
			TestEqual(TEXT("Inside buffer window returns WaitUntil"), Buffered.Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Release preserves buffered press"), Mode.OnRelease(MakeCtx(Mode, Runtime, 1.08)).Type, EEquipmentTriggerEventType::None);
			const FEquipmentTriggerEvent FiredFromBuffer = Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 1.1));
			TestEqual(TEXT("Buffered press fires at WaitElapsed"), FiredFromBuffer.Type, EEquipmentTriggerEventType::Trigger);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("SemiAuto debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 1.1).IsEmpty());
#endif
		});
	});

	Describe("Auto and AutoUnstoppable", [this]()
	{
		It("spools up, fires drift-free while held, and stops on release or prerequisite failure", [this]()
		{
			FTriggerMode_Auto Mode;
			Mode.RPM = 600.0f; // 0.1s
			Mode.SpoolUpDuration = 0.25f;
			Mode.SpoolStartEventTag = EquipmentTags::Action_CycleTriggerMode.GetTag();

			FEquipmentTriggerRuntimeState Runtime;
			const FEquipmentTriggerEvent PressEv = Mode.OnPress(MakeCtx(Mode, Runtime, 10.0));
			TestEqual(TEXT("Spool starts with WaitUntil"), PressEv.Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Spool emits SpoolStartEventTag"), PressEv.EventTag, EquipmentTags::Action_CycleTriggerMode.GetTag());
			TestTrue(TEXT("WaitUntil time at 10.25"), FMath::IsNearlyEqual(PressEv.WaitUntilTime, 10.25, 1e-6));

			// At 10.25 spool completes and fires 1 shot, anchoring NextTriggerTime = 10.35
			const FEquipmentTriggerEvent Fire1 = Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 10.25));
			TestEqual(TEXT("Post-spool fires"), Fire1.Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("FireResult continues WaitUntil while held"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 10.25), true).Type, EEquipmentTriggerEventType::WaitUntil);

			// Release completes
			TestEqual(TEXT("Release completes Auto"), Mode.OnRelease(MakeCtx(Mode, Runtime, 10.3)).Type, EEquipmentTriggerEventType::Complete);

			// Prerequisite failure stops Auto
			FEquipmentTriggerEvent PrereqFail = Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 10.3), false);
			TestEqual(TEXT("Failed prerequisites stops Auto"), PrereqFail.Type, EEquipmentTriggerEventType::Failed);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("Auto debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 10.3).IsEmpty());
#endif
		});

		It("AutoUnstoppable ignores release and stops only on prerequisite fail or OnCancel", [this]()
		{
			FTriggerMode_AutoUnstoppable Mode;
			Mode.RPM = 600.0f;

			FEquipmentTriggerRuntimeState Runtime;
			TestEqual(TEXT("AutoUnstoppable fires on press"), Mode.OnPress(MakeCtx(Mode, Runtime, 1.0)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("WaitUntil schedules after FireResult"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 1.0), true).Type, EEquipmentTriggerEventType::WaitUntil);

			// Release is ignored
			TestEqual(TEXT("Release returns None (continues firing)"), Mode.OnRelease(MakeCtx(Mode, Runtime, 1.05)).Type, EEquipmentTriggerEventType::None);
			TestEqual(TEXT("Continues firing at 1.1"), Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 1.1)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("WaitUntil schedules after second FireResult"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 1.1), true).Type, EEquipmentTriggerEventType::WaitUntil);

			// Cancel stops it cleanly
			TestEqual(TEXT("OnCancel stops AutoUnstoppable"), Mode.OnCancel(MakeCtx(Mode, Runtime, 1.12)).Type, EEquipmentTriggerEventType::Complete);
			TestEqual(TEXT("Subsequent WaitElapsed after cancel completes"), Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 1.2)).Type, EEquipmentTriggerEventType::Complete);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("AutoUnstoppable debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 1.2).IsEmpty());
#endif
		});
	});

	Describe("Burst", [this]()
	{
		It("respects HKReset vs M16CamRetention, uninterruptible completion, and never decrements counter on prerequisite failure", [this]()
		{
			// 1. HKReset + interruptible + no-decrement-on-fail
			FTriggerMode_Burst HKMode;
			HKMode.BurstRounds = 3;
			HKMode.BurstRPM = 600.0f; // 0.1s per shot
			HKMode.BurstCooldown = 0.5f;
			HKMode.bInterruptible = true;
			HKMode.CamMode = EEquipmentBurstCamMode::HKReset;

			FEquipmentTriggerRuntimeState Runtime;
			TestEqual(TEXT("Burst shot 1"), HKMode.OnPress(MakeCtx(HKMode, Runtime, 10.0)).Type, EEquipmentTriggerEventType::Trigger);

			// Prerequisite failure must NOT decrement RemainingBurstRounds (remains 3)
			TestEqual(TEXT("Failed shot returns Failed"), HKMode.OnTriggerResult(MakeCtx(HKMode, Runtime, 10.0), false).Type, EEquipmentTriggerEventType::Failed);
			const FTriggerModeState_Burst* BurstState = ModeStateView(Runtime).GetPtr<FTriggerModeState_Burst>();
			TestNotNull(TEXT("Burst state exists"), BurstState);
			if (BurstState)
			{
				TestEqual(TEXT("RemainingBurstRounds NOT decremented on prerequisite failure"), BurstState->RemainingBurstRounds, 3);
			}

			// Fire 1 shot successfully -> Remaining becomes 2, then release early -> HKReset resets back to 3!
			TestEqual(TEXT("Retry shot 1"), HKMode.OnPress(MakeCtx(HKMode, Runtime, 10.1)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("WaitUntil shot 2"), HKMode.OnTriggerResult(MakeCtx(HKMode, Runtime, 10.1), true).Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Early release interrupts"), HKMode.OnRelease(MakeCtx(HKMode, Runtime, 10.12)).Type, EEquipmentTriggerEventType::Complete);
			if (BurstState)
			{
				TestEqual(TEXT("HKReset restores full BurstRounds on early release"), BurstState->RemainingBurstRounds, 3);
			}

			// 2. M16CamRetention retains partial burst count across early release
			FTriggerMode_Burst M16Mode = HKMode;
			M16Mode.CamMode = EEquipmentBurstCamMode::M16CamRetention;
			FEquipmentTriggerRuntimeState M16Runtime;

			TestEqual(TEXT("M16 shot 1"), M16Mode.OnPress(MakeCtx(M16Mode, M16Runtime, 20.0)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("M16 fire result -> WaitUntil"), M16Mode.OnTriggerResult(MakeCtx(M16Mode, M16Runtime, 20.0), true).Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Early release interrupts burst"), M16Mode.OnRelease(MakeCtx(M16Mode, M16Runtime, 20.02)).Type, EEquipmentTriggerEventType::Complete);
			const FTriggerModeState_Burst* M16State = ModeStateView(M16Runtime).GetPtr<FTriggerModeState_Burst>();
			if (M16State)
			{
				TestEqual(TEXT("M16CamRetention keeps RemainingBurstRounds = 2"), M16State->RemainingBurstRounds, 2);
			}

			// 3. Uninterruptible finishes all 3 rounds despite immediate release
			FTriggerMode_Burst UnintMode = HKMode;
			UnintMode.bInterruptible = false;
			FEquipmentTriggerRuntimeState UnintRuntime;

			TestEqual(TEXT("Unint shot 1"), UnintMode.OnPress(MakeCtx(UnintMode, UnintRuntime, 30.0)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("Early release ignored while uninterruptible"), UnintMode.OnRelease(MakeCtx(UnintMode, UnintRuntime, 30.01)).Type, EEquipmentTriggerEventType::None);
			TestEqual(TEXT("After shot 1 still waits"), UnintMode.OnTriggerResult(MakeCtx(UnintMode, UnintRuntime, 30.0), true).Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Shot 2 fires"), UnintMode.OnWaitElapsed(MakeCtx(UnintMode, UnintRuntime, 30.1)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("After shot 2 waits"), UnintMode.OnTriggerResult(MakeCtx(UnintMode, UnintRuntime, 30.1), true).Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Shot 3 fires"), UnintMode.OnWaitElapsed(MakeCtx(UnintMode, UnintRuntime, 30.2)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("After shot 3 burst completes"), UnintMode.OnTriggerResult(MakeCtx(UnintMode, UnintRuntime, 30.2), true).Type, EEquipmentTriggerEventType::Complete);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("Burst debug info non-empty"), M16Mode.GetGameplayDebuggerInfo(M16Runtime, ModeStateView(M16Runtime), 20.05).IsEmpty());
#endif
		});
	});

	Describe("Binary", [this]()
	{
		It("fires on press and release, always buffers release during cooldown, and clears buffer on OnCancel", [this]()
		{
			FTriggerMode_Binary Mode;
			Mode.MaxRPM = 600.0f; // 0.1s

			FEquipmentTriggerRuntimeState Runtime;
			TestEqual(TEXT("Press fires"), Mode.OnPress(MakeCtx(Mode, Runtime, 1.0)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("Post-press returns WaitForRelease"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 1.0), true).Type, EEquipmentTriggerEventType::WaitForRelease);

			// Release during cooldown (t=1.03 < 1.1) -> buffers release!
			const FEquipmentTriggerEvent RelBuffered = Mode.OnRelease(MakeCtx(Mode, Runtime, 1.03));
			TestEqual(TEXT("Buffered release returns WaitUntil"), RelBuffered.Type, EEquipmentTriggerEventType::WaitUntil);
			TestTrue(TEXT("bReleaseBuffered is true"), Runtime.bReleaseBuffered);

			// WaitUntil elapses at 1.1 -> fires release shot!
			TestEqual(TEXT("Buffered release fires at 1.1"), Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 1.1)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("Release fire result completes"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 1.1), true).Type, EEquipmentTriggerEventType::Complete);

			// OnCancel clears buffered release
			TestEqual(TEXT("Press before cancel fires"), Mode.OnPress(MakeCtx(Mode, Runtime, 2.0)).Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("Binary shot waits for release"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 2.0), true).Type, EEquipmentTriggerEventType::WaitForRelease);
			TestEqual(TEXT("Early release waits for cooldown"), Mode.OnRelease(MakeCtx(Mode, Runtime, 2.02)).Type, EEquipmentTriggerEventType::WaitUntil);
			TestTrue(TEXT("Release buffered before cancel"), Runtime.bReleaseBuffered);
			TestEqual(TEXT("Cancel ends the wait"), Mode.OnCancel(MakeCtx(Mode, Runtime, 2.03)).Type, EEquipmentTriggerEventType::Complete);
			TestFalse(TEXT("OnCancel clears bReleaseBuffered"), Runtime.bReleaseBuffered);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("Binary debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 2.03).IsEmpty());
#endif
		});
	});

	Describe("Charge Modes", [this]()
	{
		It("ChargeAndWaitForRelease handles early failure, ChargeReady, grace window, and release fire", [this]()
		{
			FTriggerMode_ChargeAndWaitForRelease Mode;
			Mode.ChargeDuration = 1.0f;
			Mode.ServerChargeGraceSeconds = 0.08f;
			Mode.ChargeReadyEventTag = EquipmentTags::Action_CycleTriggerMode.GetTag();
			Mode.ChargeFailedEventTag = EquipmentTags::RejectReason_Blocked.GetTag();

			FEquipmentTriggerRuntimeState Runtime;

			// Early release before charge ready + grace -> Failed
			TestEqual(TEXT("Press starts charge WaitUntil"), Mode.OnPress(MakeCtx(Mode, Runtime, 0.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			TestTrue(TEXT("Lazy progress at t=0.5 is 0.5"), FMath::IsNearlyEqual(Mode.GetNormalizedProgress(Runtime, ModeStateView(Runtime), 0.5), 0.5f, 1e-4f));
			const FEquipmentTriggerEvent EarlyFail = Mode.OnRelease(MakeCtx(Mode, Runtime, 0.5));
			TestEqual(TEXT("Early release fails"), EarlyFail.Type, EEquipmentTriggerEventType::Failed);
			TestEqual(TEXT("Early release emits ChargeFailedEventTag"), EarlyFail.EventTag, Mode.ChargeFailedEventTag);

			// Full charge -> ChargeReady -> Release fires
			TestEqual(TEXT("Begin full charge"), Mode.OnPress(MakeCtx(Mode, Runtime, 5.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			const FEquipmentTriggerEvent ReadyEv = Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 6.0));
			TestEqual(TEXT("Emits ChargeReady at full charge"), ReadyEv.Type, EEquipmentTriggerEventType::ChargeReady);
			TestEqual(TEXT("Emits ChargeReadyEventTag"), ReadyEv.EventTag, Mode.ChargeReadyEventTag);
			TestEqual(TEXT("Release after ready fires"), Mode.OnRelease(MakeCtx(Mode, Runtime, 6.2)).Type, EEquipmentTriggerEventType::Trigger);

			// Release within ServerChargeGraceSeconds (0.95s elapsed of 1.0s with 0.08s grace) succeeds!
			TestEqual(TEXT("Charged shot completes"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 6.2), true).Type, EEquipmentTriggerEventType::Complete);
			TestEqual(TEXT("Begin grace window charge"), Mode.OnPress(MakeCtx(Mode, Runtime, 10.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			TestEqual(TEXT("Release within grace window fires"), Mode.OnRelease(MakeCtx(Mode, Runtime, 10.95)).Type, EEquipmentTriggerEventType::Trigger);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("ChargeAndWait debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 10.95).IsEmpty());
#endif
		});

		It("ChargeAndAutoRelease auto-fires at 100%, supports partial fire >= MinChargeRatio, and fails below minimum", [this]()
		{
			FTriggerMode_ChargeAndAutoRelease Mode;
			Mode.ChargeDuration = 1.0f;
			Mode.bAllowPartialTrigger = true;
			Mode.MinChargeRatio = 0.4f;
			Mode.ChargeFailedEventTag = EquipmentTags::RejectReason_Blocked.GetTag();

			FEquipmentTriggerRuntimeState Runtime;

			// Auto-release at full charge
			TestEqual(TEXT("Begin auto-release charge"), Mode.OnPress(MakeCtx(Mode, Runtime, 1.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			const FEquipmentTriggerEvent AutoFire = Mode.OnWaitElapsed(MakeCtx(Mode, Runtime, 2.0));
			TestEqual(TEXT("Auto-fires on WaitElapsed"), AutoFire.Type, EEquipmentTriggerEventType::Trigger);
			TestTrue(TEXT("Full power = 1.0"), FMath::IsNearlyEqual(AutoFire.NormalizedPower, 1.0f, 1e-4f));
			TestEqual(TEXT("Auto-release completes"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 2.0), true).Type, EEquipmentTriggerEventType::Complete);

			// Partial release at 0.6 >= 0.4 -> partial Fire
			TestEqual(TEXT("Begin partial charge"), Mode.OnPress(MakeCtx(Mode, Runtime, 5.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			const FEquipmentTriggerEvent PartialFire = Mode.OnRelease(MakeCtx(Mode, Runtime, 5.6));
			TestEqual(TEXT("Partial fire succeeds above MinChargeRatio"), PartialFire.Type, EEquipmentTriggerEventType::Trigger);
			TestTrue(TEXT("NormalizedPower = 0.6"), FMath::IsNearlyEqual(PartialFire.NormalizedPower, 0.6f, 1e-4f));
			TestEqual(TEXT("Partial release completes"), Mode.OnTriggerResult(MakeCtx(Mode, Runtime, 5.6), true).Type, EEquipmentTriggerEventType::Complete);

			// Release at 0.2 < 0.4 -> Failed
			TestEqual(TEXT("Begin short charge"), Mode.OnPress(MakeCtx(Mode, Runtime, 8.0)).Type, EEquipmentTriggerEventType::WaitUntil);
			const FEquipmentTriggerEvent UnderMinFail = Mode.OnRelease(MakeCtx(Mode, Runtime, 8.2));
			TestEqual(TEXT("Release below MinChargeRatio fails"), UnderMinFail.Type, EEquipmentTriggerEventType::Failed);
			TestEqual(TEXT("Failed emits ChargeFailedEventTag"), UnderMinFail.EventTag, Mode.ChargeFailedEventTag);

#if WITH_GAMEPLAY_DEBUGGER
			TestFalse(TEXT("ChargeAndAuto debug info non-empty"), Mode.GetGameplayDebuggerInfo(Runtime, ModeStateView(Runtime), 8.2).IsEmpty());
#endif
		});
	});
}

#if WITH_GAMEPLAY_DEBUGGER
BEGIN_DEFINE_SPEC(
	FCommonComponentsDebugSpec,
	"Equipment.Common.Components",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FCommonComponentsDebugSpec)

void FCommonComponentsDebugSpec::Define()
{
	Describe("GetGameplayDebuggerInfo", [this]()
	{
		It("renders null-safe debug strings for EquipmentActor, Animation, and Metadata components in both views", [this]()
		{
			UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
			Def->Components.Add(TInstancedStruct<FEquipmentComponent>::Make<FEquipmentComponent_EquipmentActor>());
			Def->Components.Add(TInstancedStruct<FEquipmentComponent>::Make<FEquipmentComponent_Animation>());

			FEquipmentComponent_Metadata MetaComp;
			MetaComp.DisplayName = FText::FromString(TEXT("TestRifle"));
			MetaComp.Manufacturer = FText::FromString(TEXT("AcmeDefense"));
			MetaComp.Description = FText::FromString(TEXT("Modular test rifle."));
			Def->Components.Add(TInstancedStruct<FEquipmentComponent>::Make<FEquipmentComponent_Metadata>(MetaComp));

			UEquipmentInstance* Inst = NewObject<UEquipmentInstance>(GetTransientPackage());
			Inst->InitializeFromDefinition(*Def);

			for (int32 Idx = 0; Idx < 3; ++Idx)
			{
				const FEquipmentComponent* Comp = Def->GetComponentAt(Idx).GetPtr();
				TestNotNull(TEXT("Component valid"), Comp);
				if (!Comp)
				{
					continue;
				}

				FEquipmentGlobalDebugContext ServerCtx(*Inst, nullptr);
				ServerCtx.ComponentIndex = Idx;
				ServerCtx.bIsServerView = true;
				ServerCtx.ReplicatedState = Inst->GetReplicatedStateView(Idx);
				ServerCtx.LocalState = Inst->GetLocalStateView(Idx);

				FEquipmentGlobalDebugContext ClientCtx(*Inst, nullptr);
				ClientCtx.ComponentIndex = Idx;
				ClientCtx.bIsServerView = false;
				ClientCtx.ReplicatedState = Inst->GetReplicatedStateView(Idx);
				ClientCtx.LocalState = Inst->GetLocalStateView(Idx);

				const auto* Integration{ Inst->GetResolvedGlobalSystem(Idx) };
				const auto DescribeView{ [&](const FEquipmentGlobalDebugContext& View)
				{
					const FString Result{ Integration ? Integration->DescribeIntegration(View, Def->GetComponentAt(Idx)) : FString{} };
					return Result.IsEmpty() ? Comp->GetGameplayDebuggerInfo(View) : Result;
				} };
				const FString ServerStr{ DescribeView(ServerCtx) };
				const FString ClientStr{ DescribeView(ClientCtx) };
				TestFalse(TEXT("Server debug info non-empty"), ServerStr.IsEmpty());
				TestFalse(TEXT("Client debug info non-empty"), ClientStr.IsEmpty());

				if (Idx == 0)
				{
					TestTrue(TEXT("Server null actor says {red}null"), ServerStr.Contains(TEXT("{red}null")));
					TestTrue(TEXT("Client null actor says pending replication"), ClientStr.Contains(TEXT("pending replication")));
				}
				if (Idx == 2)
				{
					TestTrue(TEXT("Metadata debug info includes DisplayName"), ServerStr.Contains(TEXT("TestRifle")));
					TestTrue(TEXT("Metadata debug info includes Manufacturer"), ServerStr.Contains(TEXT("AcmeDefense")));
				}
			}
		});
	});
}
#endif

BEGIN_DEFINE_SPEC(
	FCommonEquipmentMetadataSpec,
	"Equipment.Common.Metadata",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FCommonEquipmentMetadataSpec)

void FCommonEquipmentMetadataSpec::Define()
{
	Describe("FEquipmentComponent_Metadata & UEquipmentMetadataBlueprintLibrary", [this]()
	{
		It("allows metadata without a global system during validation and runtime resolution", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			Def->AllowedSlotTags.AddTag(Slot);
			Def->WieldingRule.bWieldable = false;
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Metadata>();
			TestFalse(TEXT("Metadata is data-only"), Def->GetComponentAt(0).GetPtr()->RequiresGlobalSystem());
#if WITH_EDITOR
			FDataValidationContext Context{};
			TestTrue(TEXT("Valid definition"), Def->IsDataValid(Context) == EDataValidationResult::Valid);
			TestEqual(TEXT("No missing-global system warning"), Context.GetNumWarnings(), 0u);
#endif
			auto* Item{ NewObject<UEquipmentInstance>(GetTransientPackage()) };
			Item->InitializeFromDefinition(*Def, Slot);
			TestNull(TEXT("No handler needed"), Item->GetResolvedGlobalSystem(0));
		});

		It("reads DisplayName, Description, Manufacturer, and MetadataTags from Definition and Instance", [this]()
		{
			UEquipmentDefinition* EmptyDef = NewObject<UEquipmentDefinition>(GetTransientPackage());
			FEquipmentComponent_Metadata OutMeta;
			TestFalse(TEXT("Missing metadata on Definition returns false"), UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromDefinition(EmptyDef, OutMeta));
			TestFalse(TEXT("Null Instance returns false"), UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromInstance(nullptr, OutMeta));

			UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
			FEquipmentComponent_Metadata Expected;
			Expected.DisplayName = FText::FromString(TEXT("MK-18 Carbine"));
			Expected.Description = FText::FromString(TEXT("Short-barrel tactical carbine."));
			Expected.Manufacturer = FText::FromString(TEXT("Kestrel Armory"));
			Expected.MetadataTags.AddTag(EquipmentTags::Action_Reload.GetTag());
			Def->Components.Add(TInstancedStruct<FEquipmentComponent>::Make<FEquipmentComponent_Metadata>(Expected));

			TestTrue(TEXT("Definition metadata found"), UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromDefinition(Def, OutMeta));
			TestEqual(TEXT("Definition DisplayName matches"), OutMeta.DisplayName.ToString(), FString(TEXT("MK-18 Carbine")));
			TestEqual(TEXT("Definition Description matches"), OutMeta.Description.ToString(), FString(TEXT("Short-barrel tactical carbine.")));
			TestEqual(TEXT("Definition Manufacturer matches"), OutMeta.Manufacturer.ToString(), FString(TEXT("Kestrel Armory")));
			TestTrue(TEXT("Definition MetadataTags matches"), OutMeta.MetadataTags.HasTagExact(EquipmentTags::Action_Reload.GetTag()));

			UEquipmentInstance* Inst = NewObject<UEquipmentInstance>(GetTransientPackage());
			Inst->InitializeFromDefinition(*Def);

			FEquipmentComponent_Metadata InstMeta;
			TestTrue(TEXT("Instance metadata found"), UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromInstance(Inst, InstMeta));
			TestEqual(TEXT("Instance Manufacturer matches"), InstMeta.Manufacturer.ToString(), FString(TEXT("Kestrel Armory")));

			// Missing on non-null instance clears OutMeta and returns false
			UEquipmentInstance* EmptyInst = NewObject<UEquipmentInstance>(GetTransientPackage());
			EmptyInst->InitializeFromDefinition(*EmptyDef);
			TestFalse(TEXT("Missing metadata on Instance returns false"), UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromInstance(EmptyInst, InstMeta));
			TestTrue(TEXT("Cleared OutMeta DisplayName on miss"), InstMeta.DisplayName.IsEmpty());
		});
	});
}

BEGIN_DEFINE_SPEC(
	FCommonEquipmentActorInterfaceSpec,
	"Equipment.Common.EquipmentActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FCommonEquipmentActorInterfaceSpec)

void FCommonEquipmentActorInterfaceSpec::Define()
{
	Describe("EquipmentActorInterface", [this]()
	{
#if WITH_EDITOR
		It("validates that assigned ActorClass implements UEquipmentActorInterface", [this]()
		{
			const auto ActorErrors = [](UClass* ActorClass)
			{
				FDataValidationContext Context;
				FEquipmentComponent_EquipmentActor Comp;
				Comp.ActorClass = ActorClass;
				Comp.ValidateComponent(0, Context);
				return Context.GetNumErrors();
			};
			TestEqual(TEXT("Null ActorClass produces no validation errors"), ActorErrors(nullptr), 0);
			TestEqual(TEXT("Interface-implementing ActorClass produces no validation errors"), ActorErrors(ATestEquipmentVisualActor::StaticClass()), 0);
			TestTrue(TEXT("Non-interface ActorClass produces validation error"), ActorErrors(ATestNonInterfaceEquipmentActor::StaticClass()) >= 1);
		});
#endif

		It("dispatches all lifecycle and event callbacks to SpawnedActor implementing IEquipmentActorInterface", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_EquipmentActor>().ActorClass = ATestEquipmentVisualActor::StaticClass();
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>();

			UEquipmentInstance* Inst = NewObject<UEquipmentInstance>(GetTransientPackage());
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			Inst->SetGlobalSystemRegistryOverride(Registry);
			Inst->InitializeFromDefinition(*Def);

			UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
			TestNotNull(TEXT("TestWorld created"), TestWorld);
			if (!TestWorld)
			{
				return;
			}
			if (GEngine)
			{
				GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(TestWorld);
			}
			ON_SCOPE_EXIT
			{
				TestWorld->EndPlay(EEndPlayReason::Quit);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
				}
				TestWorld->DestroyWorld(false);
			};
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ATestEquipmentVisualActor* VisualActor = TestWorld->SpawnActor<ATestEquipmentVisualActor>(
				ATestEquipmentVisualActor::StaticClass(),
				FTransform::Identity,
				SpawnParams);
			TestNotNull(TEXT("VisualActor spawned"), VisualActor);
			if (!VisualActor)
			{
				return;
			}
			FComponentState_EquipmentActor* RepState = FEquipmentTestAccess::Replicated(*Inst, 0).GetPtr<FComponentState_EquipmentActor>();
			TestNotNull(TEXT("Replicated state exists"), RepState);
			if (!RepState)
			{
				return;
			}
			RepState->SpawnedActor = VisualActor;

			const UEquipmentGlobalSystem_EquipmentActor* GlobalSystem = GetDefault<UEquipmentGlobalSystem_EquipmentActor>();
			const FConstStructView CompView = Def->GetComponentAt(0);

			FEquipmentGlobalContext Ctx(*Inst);
			Ctx.ComponentIndex = 0;
			FEquipmentTestAccess::Bind(Ctx, 0);

			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			Inst->SetSlotTag(Slot);
			GlobalSystem->OnSlotted(Ctx, CompView);
			TestEqual(TEXT("SlottedCount = 1"), VisualActor->SlottedCount, 1);
			TestEqual(TEXT("One targeted pool replay"), VisualActor->EventCount, 1);
			TestEqual(TEXT("Idle sync on late binding"), VisualActor->LastEventTag, EquipmentTags::Event_Reload_StateSync.GetTag());
			FEquipmentReloadEventPayload Historical;
			Historical.bHistorical = true;
			FEquipmentEvent Past;
			Past.EventTag = EquipmentTags::Event_Reload_StageEntered;
			Past.Payload = FInstancedStruct::Make(Historical);
			GlobalSystem->OnEquipmentEvent(Ctx, CompView, Past);
			TestEqual(TEXT("No historical effects"), VisualActor->EventCount, 1);
			TestEqual(TEXT("Late binding receives slot identity"), VisualActor->LastPresentation.SlotTag, Slot);
			TestEqual(TEXT("Late binding receives item serial"), VisualActor->LastPresentation.InstanceSerialId, Inst->GetInstanceSerialId());

			Ctx.ActiveWieldingPoint = EquipmentTags::RejectReason_InvalidPoint;
			Ctx.Flags = EEquipmentTransitionFlags::None;
			GlobalSystem->OnEquipBegin(Ctx, CompView);
			TestEqual(TEXT("Transition passes its wielding point"), VisualActor->LastPresentation.ActiveWieldingPoint, Ctx.ActiveWieldingPoint);
			TestEqual(TEXT("EquipBeginCount = 1"), VisualActor->EquipBeginCount, 1);
			TestFalse(TEXT("OnEquipBegin bLastInstant = false"), VisualActor->bLastInstant);

			Ctx.Flags = EEquipmentTransitionFlags::Synthesized;
			GlobalSystem->OnEquipped(Ctx, CompView);
			TestEqual(TEXT("EquippedCount = 1"), VisualActor->EquippedCount, 1);
			TestTrue(TEXT("OnEquipped Synthesized bLastInstant = true"), VisualActor->bLastInstant);

			FEquipmentEvent FireEv;
			FireEv.EventTag = EquipmentTags::Action_CycleTriggerMode.GetTag();
			FireEv.Instigator = Inst;
			GlobalSystem->OnEquipmentEvent(Ctx, CompView, FireEv);
			TestFalse(TEXT("Actor receives no gameplay instigator"), VisualActor->bReceivedInstigator);
			TestTrue(TEXT("Original event retains its instigator"), FireEv.Instigator.Get() == Inst);
			TestEqual(TEXT("Only the live event follows the binding sync"), VisualActor->EventCount, 2);
			TestEqual(TEXT("LastEventTag matches"), VisualActor->LastEventTag, FireEv.EventTag);

			Ctx.Flags = EEquipmentTransitionFlags::SkipTransition;
			GlobalSystem->OnUnequipBegin(Ctx, CompView);
			TestEqual(TEXT("UnequipBeginCount = 1"), VisualActor->UnequipBeginCount, 1);
			TestTrue(TEXT("OnUnequipBegin SkipTransition bLastInstant = true"), VisualActor->bLastInstant);

			Ctx.Flags = EEquipmentTransitionFlags::None;
			GlobalSystem->OnUnequipped(Ctx, CompView);
			TestEqual(TEXT("UnequippedCount = 1"), VisualActor->UnequippedCount, 1);
			TestFalse(TEXT("OnUnequipped bLastInstant = false"), VisualActor->bLastInstant);

			GlobalSystem->OnUnslotted(Ctx, CompView);
			TestEqual(TEXT("UnslottedCount = 1"), VisualActor->UnslottedCount, 1);
			TestNull(TEXT("RepState->SpawnedActor cleared after OnUnslotted"), RepState->SpawnedActor.Get());
		});
	});
}

BEGIN_DEFINE_SPEC(
	FCommonEquipmentResourceSpec,
	"Equipment.Common.Resource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	static bool FinishTestReload(UEquipmentInstance& Item, FGameplayTag Pool = {})
	{
		FEquipmentReloadStepResult Step;
		if (!Item.BeginReload(Pool, Item.AllocateReloadRequest(0), Step))
		{
			return false;
		}
		for (int32 I{}; Step.Status == EEquipmentReloadStatus::Active && I < 32; ++I)
		{
			Item.GetOwningManager()->SetWorldTimeOverrideForTest(Step.Deadline);
			if (!Item.ProcessReloadSignal(Step.Key, {}, Step))
			{
				return false;
			}
		}
		return Step.Status == EEquipmentReloadStatus::Completed;
	}

	static UEquipmentManagerComponent* CreateTestManager(
		UEquipmentGlobalSystemRegistry* Registry,
		const FGameplayTag SlotTag,
		UTestEquipmentResourceProvider* Provider)
	{
		auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTag }, Registry) };
		UE::Equipment::Tests::AddReloadCoordinator(*Manager);
		Manager->SetWorldTimeOverrideForTest(10.0);
		if (Provider)
		{
			Manager->SetResourceProvider(Provider);
		}
		return Manager;
	}

	struct FResourceFixture
	{
		FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped };
		FGameplayTag Reserve{ EquipmentTags::RemoveReason_ReturnedToInventory };
		UEquipmentGlobalSystemRegistry* Registry;
		UTestEquipmentResourceProvider* Provider{};
		UEquipmentManagerComponent* Manager;
		UEquipmentDefinition* Def{ NewObject<UEquipmentDefinition>() };
		FEquipmentComponent_Resource& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };

		explicit FResourceFixture(UEquipmentGlobalSystemRegistry* SharedRegistry = nullptr)
			: Registry{ SharedRegistry ? SharedRegistry : UE::Equipment::Tests::MakeTestRegistry() }
			, Manager{ CreateTestManager(Registry, Slot, nullptr) }
		{
			Def->AllowedSlotTags.AddTag(Slot);
		}

		void SetReserve(float Amount)
		{
			Provider = NewObject<UTestEquipmentResourceProvider>();
			Provider->Balances.Add(Reserve, Amount);
			Manager->SetResourceProvider(Provider);
			Pool.ReserveResourceTag = Reserve;
		}

		void ConfigureShotgun()
		{
			SetReserve(10.0f);
			Pool.MaxCapacity = 4.0f;
			Pool.InitialAmount = 1.0f;
			Pool.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
		}

		void ConfigureDoubleBarrel()
		{
			Pool.bEnableChamber = true;
			Pool.ChamberTracking = EEquipmentChamberTracking::Independent;
			Pool.ChamberCapacity = 2;
			Pool.bAutoChamberAfterShot = false;
			Pool.MaxCapacity = 0;
			Pool.InitialAmount = 2;
			Pool.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
			Pool.ReloadStages[0].bLoopUntilFull = true;
		}

		void ConfigureEnergy(float Rate, float Delay)
		{
			Pool.MaxCapacity = Pool.InitialAmount = 100.0f;
			Pool.RefillMode = EEquipmentResourceRefillMode::PassiveRegen;
			Pool.RegenRatePerSecond = Rate;
			Pool.RegenDelaySeconds = Delay;
			Pool.bOverheatWhenDepleted = true;
			Pool.OverheatRecoveryRatio = 0.4f;
		}

		UEquipmentInstance* Add(bool bEquip = false) const
		{
			return Manager->AddEquipment({ Def, Slot, bEquip });
		}

		UEquipmentManagerComponent* NewManager() const
		{
			return CreateTestManager(Registry, Slot, Provider);
		}
	};

	struct FReloadFixture : FResourceFixture
	{
		UEquipmentReloadCoordinatorComponent* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
		UEquipmentInstance* Item{};
		FEquipmentReloadStepResult Step;

		FReloadFixture()
		{
			SetReserve(3.0f);
			Pool.InitialAmount = 0;
			Pool.MaxCapacity = 3;
			Pool.ReloadStages.Reset();
		}

		FEquipmentReloadStageDefinition& Stage(FGameplayTag Tag, float Duration, EEquipmentReloadStageCommitMode Mode, bool bBlock)
		{
			auto& StageDef{ Pool.ReloadStages.AddDefaulted_GetRef() };
			StageDef.StageTag = Tag;
			StageDef.Duration = Duration;
			StageDef.CommitMode = Mode;
			StageDef.bBlocksTriggerAfterCompletion = bBlock;
			return StageDef;
		}

		FEquipmentReloadStageDefinition& Interactive(EEquipmentReloadStageCompletionMode Mode, float Seconds,
			EEquipmentReloadStageCommitMode Commit = EEquipmentReloadStageCommitMode::FullMagazine)
		{
			auto& Entry{ Stage(Slot, Seconds, Commit, true) };
			Entry.CompletionMode = Mode;
			Entry.InteractionTag = EquipmentTags::Interaction_Reload_InsertShell;
			return Entry;
		}

		void Bind(bool bEquip = false)
		{
			auto& Input{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>() };
			for (const auto Tag : { EquipmentTags::Interaction_Reload_InsertShell.GetTag(), EquipmentTags::Interaction_Reload_Finish.GetTag(),
				EquipmentTags::Interaction_Reload_Cancel.GetTag() })
			{
				auto& Binding{ Input.Bindings.AddDefaulted_GetRef() };
				Binding.InteractionTag = Binding.EquipmentActionTag = Tag;
				Binding.bAllowStowed = Binding.bAuthorityAI = true;
			}
			Item = Add(bEquip);
		}

		void Rifle()
		{
			Stage(Slot, 0.5f, EEquipmentReloadStageCommitMode::None, true);
			Stage(Reserve, 0.8f, EEquipmentReloadStageCommitMode::FullMagazine, true);
			Stage(EquipmentTags::ReloadStage_Default, 0.4f, EEquipmentReloadStageCommitMode::None, false).Condition =
				EEquipmentReloadStageCondition::OnlyWhenEmpty;
		}

		void ChamberedRifle()
		{
			Pool.bEnableChamber = true;
			Pool.MaxCapacity = 30;
			SetReserve(30);
			Stage(EquipmentTags::ReloadStage_MagOut, 0.45f, EEquipmentReloadStageCommitMode::RemoveMagazine, true);
			Stage(EquipmentTags::ReloadStage_MagIn, 0.60f, EEquipmentReloadStageCommitMode::FullMagazine, true);
			Stage(EquipmentTags::ReloadStage_Chamber, 0.30f, EEquipmentReloadStageCommitMode::None, false).Condition =
				EEquipmentReloadStageCondition::OnlyWhenChamberEmpty;
		}

		UEquipmentInstance* MountUnderbarrel()
		{
			Def->PartRole = EEquipmentPartRole::IndependentSubEquipment;
			auto* RifleDef{ NewObject<UEquipmentDefinition>() };
			auto& Mount{ RifleDef->AttachmentSlots.AddDefaulted_GetRef() };
			Mount.SlotTag = EquipmentTags::AttachSlot_Underbarrel;
			Mount.DefaultPart = Def;
			auto* Root{ Manager->AddEquipment({ RifleDef, Slot, false }) };
			if (!Root || !Manager->RequestSetActiveModule(Root, Mount.SlotTag)) { return nullptr; }
			Item = Root->FindAttachedPart(Mount.SlotTag);
			return Item ? Root : nullptr;
		}

		bool Start()
		{
			if (!Item) { Item = Add(); }
			return Item && Item->BeginReload({}, Item->AllocateReloadRequest(0), Step);
		}

		bool Advance()
		{
			Manager->SetWorldTimeOverrideForTest(Step.Deadline);
			return Item->ProcessReloadSignal(Step.Key, {}, Step);
		}

		bool Stop() { return Item->InterruptReload({}, Step.Handle); }

		FEquipmentResourceQuery Info() const
		{
			FEquipmentResourceQuery Query;
			if (!Item->QueryResourceInfo({}, Query)) { return {}; }
			return Query;
		}
	};

	struct FResourcePeers
	{
		UEquipmentManagerComponent* Authority{};
		UEquipmentManagerComponent* Owner{};
		UEquipmentInstance* Server{};
		UEquipmentInstance* Client{};
		FComponentState_Resource* ServerState{};
		FComponentState_Resource* ClientState{};

		bool Initialize(bool bDoubleBarrel = false)
		{
			FResourceFixture F;
			Authority = F.Manager;
			Owner = F.NewManager();
			if (bDoubleBarrel)
			{
				F.ConfigureDoubleBarrel();
			}
			else
			{
				F.Pool.InitialAmount = F.Pool.MaxCapacity = 30.0f;
			}
			Server = F.Add();
			Client = Owner->AddEquipment({ F.Def, F.Slot, false });
			if (!Server || !Client)
			{
				return false;
			}
			ServerState = FEquipmentTestAccess::Replicated(*Server, 0).GetPtr<FComponentState_Resource>();
			ClientState = FEquipmentTestAccess::Replicated(*Client, 0).GetPtr<FComponentState_Resource>();
			Owner->SetSimulatePredictingClientForTest(true);
			return ServerState && ClientState;
		}

		bool Commit(const FEquipmentResourceOperation Operation, const float Cost = 1.0f) const
		{
			int32 UnusedId{};
			return Server->CommitConsumeResourcePredicted({}, UnusedId, Cost, Operation);
		}

		void DeliverHistory() const
		{
			if (const auto* Row{ Server->FindReloadHistory(0) })
			{
				auto& History{ UEquipmentReloadCoordinatorComponent::Find(Owner)->GetHistoryForTest() };
				History.Items.SetNum(1);
				History.Items[0].HostSerial = Client->GetInstanceSerialId();
				History.Items[0].ComponentIndex = 0;
				History.Items[0].RecentTransitions = Row->RecentTransitions;
				History.Items[0].PostReplicatedChange(History);
			}
		}

		void Deliver() const
		{
			// Copy the actual authority state and enter through the FastArray callback. No transport here.
			*ClientState = *ServerState;
			FEquipmentReplicatedStateItem Item{};
			Item.NodeSerialId = Client->GetInstanceSerialId();
			Item.ComponentIndex = 0;
			Item.PostReplicatedChange(Client->GetReplicatedStates());
			const_cast<FEquipmentReplicatedStateList&>(Client->GetReplicatedStates()).PostReplicatedReceive({});
		}
	};
END_DEFINE_SPEC(FCommonEquipmentResourceSpec)

void FCommonEquipmentResourceSpec::Define()
{
	Describe("Chambers", [this]()
	{
		using FSystem = UEquipmentGlobalSystem_Resource;

		It("drops the magazine immediately, preserves the chamber and resumes at insertion without cycling", [this]()
		{
			FReloadFixture F;
			F.ChamberedRifle();
			F.Pool.InitialAmount = 12;
			if (!TestTrue(TEXT("Start"), F.Start())) { return; }
			TestEqual(TEXT("Two tactical stages"), F.Info().TotalReloadStages, 2);
			TestEqual(TEXT("Magazine still seated"), F.Info().CurrentAmount, 12.f);
			TestTrue(TEXT("Pull"), F.Advance());
			TestEqual(TEXT("Just the chamber remains"), F.Info().CurrentAmount, 1.f);
			TestEqual(TEXT("No reserve used yet"), F.Provider->PartialCalls, 0);
			TestTrue(TEXT("Stop during insertion"), F.Stop());
			TestFalse(TEXT("Mandatory insertion blocks firing"), F.Item->CanConsumeResource({}));
			TestEqual(TEXT("Insertion required"), F.Info().MandatoryReloadStageTag, EquipmentTags::ReloadStage_MagIn.GetTag());
			TestTrue(TEXT("Resume at insertion"), F.Start() && F.Step.StageIndex == 1);
			TestTrue(TEXT("Insert"), F.Advance());
			TestFalse(TEXT("Skip bolt"), F.Info().bIsReloading);
			TestEqual(TEXT("Full plus retained round"), F.Info().CurrentAmount, 31.f);
			TestEqual(TEXT("One replacement"), F.Provider->PartialCalls, 1);
			TestTrue(TEXT("Immediate shot available"), F.Item->CanConsumeResource({}));
		});

		It("cycles after insertion when the chamber is empty even if the old magazine held rounds", [this]()
		{
			for (const bool bKeepRound : { true, false })
			{
				FReloadFixture F;
				F.ChamberedRifle();
				F.Pool.InitialAmount = 7;
				// Exercise an unchambered start and a replacement that clears a previously loaded chamber.
				F.Pool.bStartChambered = !bKeepRound;
				F.Pool.bRetainChamberedRoundsOnReload = bKeepRound;
				if (!TestTrue(TEXT("Pull"), F.Start() && F.Advance())) { return; }
				TestEqual(TEXT("Pull only removes the magazine"), F.Info().CurrentAmount, bKeepRound ? 0.f : 1.f);
				TestTrue(TEXT("Insert"), F.Advance());
				TestEqual(TEXT("Live chamber check"), F.Step.StageIndex, 2);
				TestEqual(TEXT("Three stages"), F.Info().TotalReloadStages, 3);
				TestEqual(TEXT("All rounds still in magazine"), F.Info().CurrentAmount, 30.f);
				TestFalse(TEXT("Cannot shoot before bolt closes"), F.Item->CanConsumeResource({}));
				TestTrue(TEXT("Interrupt"), F.Stop());
				TArray<FEquipmentPersistentStateRecord> Records;
				F.Item->CapturePersistentStates(Records);
				auto* Restored{ F.NewManager()->AddEquipment({ F.Def, F.Slot, false }) };
				if (!TestNotNull(TEXT("Restored"), Restored)) { return; }
				Restored->ApplyPersistentStates(Records);
				TestTrue(TEXT("Finish without pulling another magazine"), FinishTestReload(*Restored));
				FEquipmentChamberInfo C;
				TestTrue(TEXT("Inspect"), FSystem::QueryEquipmentChambers(Restored, {}, C));
				TestEqual(TEXT("One round moved"), C.MagazineRounds, 29);
				TestEqual(TEXT("Chamber loaded"), C.ChamberedRounds, 1);
				TestEqual(TEXT("One withdrawal"), F.Provider->PartialCalls, 1);
			}
		});

		It("loads 29 plus 1 from empty and tops off to 30 plus 1 on a tactical reload", [this]()
		{
			FReloadFixture F;
			F.Rifle();
			F.Pool.bEnableChamber = true;
			F.Pool.MaxCapacity = 30;
			F.SetReserve(70);
			if (!TestTrue(TEXT("Insert magazine"), F.Start() && F.Advance() && F.Advance())) { return; }
			FEquipmentChamberInfo C;
			TestTrue(TEXT("Read inserted magazine"), FSystem::QueryEquipmentChambers(F.Item, {}, C));
			TestEqual(TEXT("All rounds still in magazine"), C.MagazineRounds, 30);
			TestEqual(TEXT("Waiting on chamber stage"), C.ChamberedRounds, 0);
			TestTrue(TEXT("Interrupt on chamber"), F.Stop());
			TestFalse(TEXT("Cannot bypass mandatory stage"), FSystem::CycleEquipmentChamber(F.Item, {}));
			TestFalse(TEXT("Cannot fire from magazine"), F.Item->CanConsumeResource({}));
			TestTrue(TEXT("Finish chamber stage"), FinishTestReload(*F.Item));
			TestTrue(TEXT("Read chamber"), FSystem::QueryEquipmentChambers(F.Item, {}, C));
			TestEqual(TEXT("Feed moved one"), C.MagazineRounds, 29);
			TestEqual(TEXT("One ready"), C.ChamberedRounds, 1);
			TestTrue(TEXT("Shared positions hidden"), C.LoadedChambers.IsEmpty());
			TestEqual(TEXT("Combined capacity"), F.Info().MaxCapacity, 31.0f);
			TestEqual(TEXT("Empty reload total"), F.Info().CurrentAmount, 30.0f);
			TestEqual(TEXT("Only one withdrawal"), F.Info().ReserveAmount, 40.0f);
			TestTrue(TEXT("Top off"), FinishTestReload(*F.Item));
			TestEqual(TEXT("Full total"), F.Info().CurrentAmount, 31.0f);
			TestEqual(TEXT("Paid exactly one"), F.Info().ReserveAmount, 39.0f);
			TestFalse(TEXT("No further top off"), F.Info().bCanReload);
			TArray<FEquipmentPersistentStateRecord> Records;
			F.Item->CapturePersistentStates(Records);
			auto* Transferred{ F.NewManager()->AddEquipment({ F.Def, F.Slot, false }) };
			if (!TestNotNull(TEXT("Transferred item"), Transferred)) { return; }
			Transferred->ApplyPersistentStates(Records);
			TestTrue(TEXT("Read transferred weapon"), FSystem::QueryEquipmentChambers(Transferred, {}, C));
			TestEqual(TEXT("Full magazine survives transfer"), C.MagazineRounds, 30);
			TestEqual(TEXT("Extra round survives transfer"), C.ChamberedRounds, 1);
			TestFalse(TEXT("Cannot discharge two from single chamber"), F.Item->CommitConsumeResource({}, 2));
			TestTrue(TEXT("Shoot once"), F.Item->CommitConsumeResource({}));
			TestTrue(TEXT("Read automatic feed"), FSystem::QueryEquipmentChambers(F.Item, {}, C));
			TestEqual(TEXT("Magazine after shot"), C.MagazineRounds, 29);
			TestEqual(TEXT("Next shot ready"), C.ChamberedRounds, 1);
			TestEqual(TEXT("No reserve for auto feed"), F.Info().ReserveAmount, 39.0f);
		});

		It("retains only the configured rounds when replacing a magazine with limited supply", [this]()
		{
			for (const bool bRetain : { true, false })
			{
				FResourceFixture F;
				F.SetReserve(2.5f);
				F.Pool.bEnableChamber = true;
				F.Pool.bDiscardRemainingOnReload = true;
				F.Pool.bRetainChamberedRoundsOnReload = bRetain;
				F.Pool.InitialAmount = 7;
				auto* Item{ F.Add() };
				if (!TestNotNull(TEXT("Item"), Item)) { return; }
				F.Provider->bRejectPartial = true;
				TestTrue(TEXT("Declined transfer ends"), FinishTestReload(*Item));
				FEquipmentResourceQuery Q;
				TestTrue(TEXT("Read declined"), Item->QueryResourceInfo({}, Q));
				TestEqual(TEXT("Decline keeps old rounds"), Q.CurrentAmount, 7.0f);
				F.Provider->bRejectPartial = false;
				TestTrue(TEXT("Replace"), FinishTestReload(*Item));
				TestTrue(TEXT("Read replaced"), Item->QueryResourceInfo({}, Q));
				TestEqual(TEXT("Count retained round once"), Q.CurrentAmount, bRetain ? 3.0f : 2.0f);
				TestEqual(TEXT("Leave fraction in reserve"), Q.ReserveAmount, 0.5f);
				TestFalse(TEXT("No whole rounds left"), Q.bCanReload);
			}
		});

		It("requires a manual action and preserves an empty chamber across item transfer", [this]()
		{
			FResourceFixture F;
			F.Pool.bEnableChamber = true;
			F.Pool.bStartChambered = false;
			F.Pool.bAutoChamberAfterShot = false;
			F.Pool.InitialAmount = 2;
			auto* Item{ F.Add() };
			if (!TestNotNull(TEXT("Item"), Item)) { return; }
			TestFalse(TEXT("No shot before racking"), Item->CommitConsumeResource({}));
			TestTrue(TEXT("Cycle first round"), FSystem::CycleEquipmentChamber(Item, {}));
			TestFalse(TEXT("Cannot overfeed"), FSystem::CycleEquipmentChamber(Item, {}));
			TestTrue(TEXT("First shot"), Item->CommitConsumeResource({}));
			TestFalse(TEXT("Empty chamber blocks next shot"), Item->CanConsumeResource({}));
			TArray<FEquipmentPersistentStateRecord> Records;
			Item->CapturePersistentStates(Records);
			auto* Other{ F.NewManager()->AddEquipment({ F.Def, F.Slot, false }) };
			if (!TestNotNull(TEXT("Transferred item"), Other)) { return; }
			Other->ApplyPersistentStates(Records);
			TestFalse(TEXT("Still needs cycling"), Other->CanConsumeResource({}));
			TestTrue(TEXT("Cycle last round"), FSystem::CycleEquipmentChamber(Other, {}));
			TestTrue(TEXT("Last shot"), Other->CommitConsumeResource({}));
			TestFalse(TEXT("Cannot create rounds"), FSystem::CycleEquipmentChamber(Other, {}));
		});

		It("selects and saves independent barrels and charges a double discharge atomically", [this]()
		{
			FResourceFixture F;
			F.ConfigureDoubleBarrel();
			F.SetReserve(3);
			auto* Item{ F.Add() };
			if (!TestNotNull(TEXT("Item"), Item)) { return; }
			FEquipmentChamberInfo C;
			TestFalse(TEXT("No third barrel"), FSystem::SelectEquipmentChamber(Item, {}, 2));
			TestFalse(TEXT("No fractional shots"), Item->CommitConsumeResource({}, 0.5f));
			TestTrue(TEXT("Fire left"), Item->CommitConsumeResource({}));
			TestFalse(TEXT("Empty barrel cannot be selected"), FSystem::SelectEquipmentChamber(Item, {}, 0));
			TestFalse(TEXT("No partial double discharge"), Item->CommitConsumeResource({}, 2));
			auto* Save{ NewObject<UTestEquipmentResourceSaveGame>() };
			Save->Snapshot = F.Manager->CaptureLoadoutSnapshot();
			TArray<uint8> Bytes;
			if (!TestTrue(TEXT("Write"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return; }
			auto* Loaded{ Cast<UTestEquipmentResourceSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)) };
			if (!TestNotNull(TEXT("Read"), Loaded) || Loaded->Snapshot.Entries.IsEmpty()) { return; }
			auto* Restored{ F.NewManager()->AddEquipment({ F.Def, F.Slot, false }) };
			if (!TestNotNull(TEXT("Restore"), Restored)) { return; }
			Restored->ApplyPersistentStates(Loaded->Snapshot.Entries[0].States);
			TestTrue(TEXT("Read barrels"), FSystem::QueryEquipmentChambers(Restored, {}, C));
			TestTrue(TEXT("Only right loaded"), C.LoadedChambers == TArray<bool>{ false, true });
			TestEqual(TEXT("Next is right"), C.NextChamberIndex, 1);
			TestEqual(TEXT("No magazine"), C.MagazineRounds, 0);
			TestTrue(TEXT("Top off left only"), FinishTestReload(*Restored));
			TestEqual(TEXT("One shell inserted"), F.Provider->PartialCalls, 1);
			TestTrue(TEXT("Read selection"), FSystem::QueryEquipmentChambers(Restored, {}, C));
			TestEqual(TEXT("Loading left keeps right selected"), C.NextChamberIndex, 1);
			TestTrue(TEXT("Fire both"), Restored->CommitConsumeResource({}, 2));
			TestFalse(TEXT("Both empty"), Restored->CanConsumeResource({}));
			TestTrue(TEXT("Reload both"), FinishTestReload(*Restored));
			TestEqual(TEXT("Two more inserts"), F.Provider->PartialCalls, 3);
			TestTrue(TEXT("Choose right barrel"), FSystem::SelectEquipmentChamber(Restored, {}, 1));
			TestTrue(TEXT("Fire right"), Restored->CommitConsumeResource({}));
			TestTrue(TEXT("Inspect after firing"), FSystem::QueryEquipmentChambers(Restored, {}, C));
			TestTrue(TEXT("Only left loaded"), C.LoadedChambers == TArray<bool>{ true, false });
			TestEqual(TEXT("Left is next"), C.NextChamberIndex, 0);
		});

		It("wraps the last independent position and skips empty positions", [this]()
		{
			FResourceFixture F;
			F.ConfigureDoubleBarrel();
			F.Pool.ChamberCapacity = 32;
			F.Pool.InitialAmount = 32;
			auto* Item{ F.Add() };
			if (!TestNotNull(TEXT("Item"), Item)) { return; }
			TestTrue(TEXT("Select last"), FSystem::SelectEquipmentChamber(Item, {}, 31));
			TestTrue(TEXT("Discharge across end"), Item->CommitConsumeResource({}, 2));
			FEquipmentChamberInfo C;
			TestTrue(TEXT("Inspect remaining positions"), FSystem::QueryEquipmentChambers(Item, {}, C));
			TestTrue(TEXT("Wrapped past zero"), C.LoadedChambers.Num() == 32 && !C.LoadedChambers[31] && !C.LoadedChambers[0]);
			TestEqual(TEXT("Next position"), C.NextChamberIndex, 1);
			TestTrue(TEXT("Select before gap"), FSystem::SelectEquipmentChamber(Item, {}, 30));
			TestTrue(TEXT("Fire once"), Item->CommitConsumeResource({}));
			TestTrue(TEXT("Read after gap"), FSystem::QueryEquipmentChambers(Item, {}, C));
			TestEqual(TEXT("Skip both spent positions"), C.NextChamberIndex, 1);
			TestEqual(TEXT("Whole rounds left"), C.ChamberedRounds, 29);
		});

		It("replays and rejects predicted barrel changes against the replicated state", [this]()
		{
			FResourcePeers P;
			if (!TestTrue(TEXT("Peers"), P.Initialize(true))) { return; }
			FEquipmentChamberInfo C;
			int32 Id{};
			TestFalse(TEXT("Client cannot change selection"), FSystem::SelectEquipmentChamber(P.Client, {}, 1));
			TestTrue(TEXT("Predict"), P.Client->CommitConsumeResourcePredicted({}, Id, 1, { 20, 1 }));
			TestTrue(TEXT("Read prediction"), FSystem::QueryEquipmentChambers(P.Client, {}, C));
			TestEqual(TEXT("Right next"), C.NextChamberIndex, 1);
			TestFalse(TEXT("Pending shot prevents double"), P.Client->CanConsumeResource({}, 2));
			TestTrue(TEXT("Reject"), P.Client->RejectPredictedConsumeResource({}, Id));
			TestTrue(TEXT("Both available again"), P.Client->CanConsumeResource({}, 2));
			TestTrue(TEXT("Predict again"), P.Client->CommitConsumeResourcePredicted({}, Id, 1, { 21, 1 }));
			TestTrue(TEXT("Server selects right"), FSystem::SelectEquipmentChamber(P.Server, {}, 1));
			TestTrue(TEXT("Confirm shot"), P.Commit({ 21, 1 }));
			P.Deliver();
			TestTrue(TEXT("Read correction"), FSystem::QueryEquipmentChambers(P.Client, {}, C));
			TestTrue(TEXT("Only server-selected barrel fired"), C.LoadedChambers == TArray<bool>{ true, false });
			TestEqual(TEXT("No double payment"), C.ChamberedRounds, 1);
		});
	});

	Describe("Staged reload", [this]()
	{
		using EMode = EEquipmentReloadStageCommitMode;
		using EPolicy = EEquipmentReloadInterruptPolicy;
		using EGate = EEquipmentReloadStageCompletionMode;
		using ESignal = EEquipmentReloadSignalType;
		using EReceipt = EEquipmentReloadReceiptResult;

		It("deduplicates input routes, held repeats and canceled presses across shell iterations", [this]()
		{
			FReloadFixture F;
			const FGameplayTag Input{ EquipmentTags::Action_Reload };
			const FGameplayTag Point{ EquipmentTags::RejectReason_InvalidSlot };
			F.Def->WieldingRule.PreferredWieldingPoint = Point;
			F.Def->WieldingRule.EquipDuration = 0;
			auto* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
			auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
			Rule.InputTag = Input;
			Rule.bDispatchHeld = true;
			Rule.Targets.Add({ Point, EquipmentTags::Interaction_Reload_InsertShell });
			Rule.Targets.Add({ Point, EquipmentTags::Interaction_Reload_InsertShell });
			F.Manager->SetInputRoutingPolicy(Policy);
			F.Interactive(EGate::Interaction, 0, EMode::SingleUnit).bLoopUntilFull = true;
			F.Bind(true);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("No active entry"), F.Provider->PartialCalls, 0);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Released);
			if (!TestTrue(TEXT("Start"), F.Reload->StartNativeReload(F.Item, {}))) { return; }
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Pressed);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Pressed);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Held);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Canceled);
			TestEqual(TEXT("One edge"), F.Provider->PartialCalls, 1);
			F.Manager->HandleRawInput(Input, EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Fresh edge"), F.Provider->PartialCalls, 2);
			TestTrue(TEXT("Local only"), F.Manager->GetPendingServerInputEventsForTest().IsEmpty());
		});

		It("requires one new confirmed edge per shell and skips only unfinished inserts on Finish", [this]()
		{
			for (const int32 Count : { 2, 4 })
			{
				FReloadFixture F;
				F.Pool.InitialAmount = 2;
				F.Pool.MaxCapacity = 6;
				F.Provider->Balances[F.Reserve] = 4;
				F.Stage(F.Reserve, 0, EMode::None, true);
				auto& Insert{ F.Interactive(EGate::Interaction, 0, EMode::SingleUnit) };
				Insert.bLoopUntilFull = true;
				Insert.FinishLoopTag = EquipmentTags::Interaction_Reload_Finish;
				F.Stage(EquipmentTags::ReloadStage_Default, 0.3f, EMode::None, false);
				F.Bind();
				if (!TestTrue(TEXT("Native driver"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
				TestFalse(TEXT("Exclusive driver"), F.Reload->StartNativeReload(F.Item, {}, false, true));
				for (int32 I{}; I < Count; ++I)
				{
					const auto Info{ F.Info() };
					TestTrue(TEXT("Prompt"), Info.bCanSubmitReloadInteraction && Info.bCanFinishReloadLoop && Info.bEntryConfirmed);
					TestTrue(TEXT("Static wait"), !Info.bHasReloadTimer && !Info.bRequiresContinuousRefresh && Info.bReloadDurationIsIndeterminate);
					TestTrue(TEXT("Insert"), F.Reload->RequestReloadInteraction(F.Item, {}, Info.ReloadEntry, Info.InteractionTag));
					TestFalse(TEXT("Delayed widget callback"), F.Reload->RequestReloadInteraction(F.Item, {}, Info.ReloadEntry, Info.InteractionTag));
					TestEqual(TEXT("Paid once"), F.Provider->PartialCalls, I + 1);
				}
				if (Count == 2)
				{
					const auto Info{ F.Info() };
					TestTrue(TEXT("Finish"), F.Reload->RequestReloadInteraction(F.Item, {}, Info.ReloadEntry, Info.FinishLoopTag));
					const auto& Skip{ F.Item->FindReloadHistory(0)->RecentTransitions.Last(1) };
					TestTrue(TEXT("Skipped"), Skip.EventType == EEquipmentReloadEventType::StageSkipped
						&& Skip.Cause == EEquipmentReloadCause::FinishRequested && Skip.EntrySequence == Info.ReloadEntry.EntrySequence);
				}
				TestEqual(TEXT("Close"), F.Info().ActiveReloadStageIndex, 2);
				TestEqual(TEXT("Actual inserts"), F.Info().CompletedLoopIterations, Count);
				TestEqual(TEXT("Ammo"), F.Info().CurrentAmount, 2.0f + Count);
				TestEqual(TEXT("Spare shells"), F.Info().ReserveAmount, 4.0f - Count);
				TestTrue(TEXT("Blocking close"), F.Info().bReloadBlocksTrigger);
				F.Manager->SetWorldTimeOverrideForTest(11);
				F.Reload->RevalidateReloads();
				TestFalse(TEXT("Unlocked"), F.Info().bReloadBlocksTrigger || F.Info().bIsReloading);
			}
		});

		It("keeps the remote attempt window through reserve and active module changes", [this]()
		{
			FReloadFixture F;
			F.Rifle();
			auto* Module{ NewObject<UEquipmentDefinition>() };
			Module->PartRole = EEquipmentPartRole::IndependentSubEquipment;
			auto& Socket{ F.Def->AttachmentSlots.AddDefaulted_GetRef() };
			Socket.SlotTag = F.Reserve;
			Socket.DefaultPart = Module;
			F.Item = F.Add();
			if (!TestNotNull(TEXT("Coordinator"), F.Reload) || !TestNotNull(TEXT("Module root"), F.Item)) { return; }
			FEquipmentReloadInteractionRequest Request;
			for (int32 Attempt{ 1 }; Attempt <= 33; ++Attempt)
			{
				Request.Attempt = Attempt;
				const auto Result{ F.Reload->TestReloadRequest(Request) };
				TestTrue(TEXT("Remote requests are bounded"), (Result.Reason == EEquipmentReloadDenial::RateLimit) == (Attempt > 32));
			}
			F.Manager->NotifyReserveChanged(F.Reserve);
			TestTrue(TEXT("Switch active module"), F.Manager->RequestSetActiveModule(F.Item, Socket.SlotTag));
			TestTrue(TEXT("Last denial remains cached"), F.Reload->TestReloadRequest(Request).Reason == EEquipmentReloadDenial::RateLimit);
			++Request.Attempt;
			TestTrue(TEXT("Changing contexts did not reset the rate limiter"), F.Reload->TestReloadRequest(Request).Reason == EEquipmentReloadDenial::RateLimit);
			F.Reload->ResetControllerState();
			Request.Attempt = 1;
			TestTrue(TEXT("New controller has a fresh window"), F.Reload->TestReloadRequest(Request).Reason == EEquipmentReloadDenial::InvalidEntry);
		});

		It("keeps a handoff during cancellation out of the new controller's disposition window", [this]()
		{
			FReloadFixture F;
			F.Interactive(EGate::Interaction, 0);
			F.Bind();
			if (!TestTrue(TEXT("Begin"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			FEquipmentReloadInteractionRequest Request;
			Request.Entry = F.Info().ReloadEntry;
			Request.Root = F.Item->GetRootInstance();
			Request.Attempt = 1;
			Request.Action = EquipmentTags::Interaction_Reload_Cancel;
			bool bHandedOff{};
			const auto Listener{ F.Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
			{
				if (Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
				{
					bHandedOff = true;
					F.Reload->ResetControllerState();
				}
			}) };
			const auto Original{ F.Reload->TestReloadRequest(Request) };
			F.Item->OnEquipmentEventNative.Remove(Listener);
			TestTrue(TEXT("Cancellation crossed controller handoff"), bHandedOff && Original.Result == EReceipt::Advanced);
			TestTrue(TEXT("New owner cannot cancel the retired entry"), F.Reload->TestReloadRequest(Request).Result == EReceipt::Stale);
			TestTrue(TEXT("A retry replays only the new disposition"), F.Reload->TestReloadRequest(Request).Result == EReceipt::Stale);
		});

		It("routes an attachment interaction to the underbarrel and interrupts the outgoing partition once", [this]()
		{
			FReloadFixture F;
			F.Interactive(EGate::Interaction, 0);
			auto* SourceDef{ NewObject<UEquipmentDefinition>() };
			SourceDef->PartRole = EEquipmentPartRole::HostModifier;
			auto& Binding{ SourceDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>().Bindings.AddDefaulted_GetRef() };
			Binding.InteractionTag = Binding.EquipmentActionTag = EquipmentTags::Interaction_Reload_InsertShell;
			Binding.bAllowStowed = Binding.bAuthorityAI = true;
			auto& Slot{ F.Def->AttachmentSlots.AddDefaulted_GetRef() };
			Slot.SlotTag = EquipmentTags::AttachSlot_Magazine;
			Slot.DefaultPart = SourceDef;
			auto* Root{ F.MountUnderbarrel() };
			if (!TestNotNull(TEXT("Mounted"), Root)) { return; }
			auto* Source{ F.Item->FindAttachedPart(Slot.SlotTag) };
			if (!TestTrue(TEXT("Nested native reload"), F.Reload->StartNativeReload(Source, {}, false, true))) { return; }
			auto Info{ F.Info() };
			TestTrue(TEXT("Only child owns the reload"), !Root->FindReloadHistory(0) && Info.bCanSubmitReloadInteraction
				&& Info.ReloadEntry.HostSerial == F.Item->GetInstanceSerialId());
			TestTrue(TEXT("Nested interaction"), F.Reload->RequestReloadInteraction(Source, {}, Info.ReloadEntry, Info.InteractionTag));
			TestEqual(TEXT("Filled child pool"), F.Info().CurrentAmount, 3.f);
			TestTrue(TEXT("Paid child shot"), F.Item->CommitConsumeResource({}));
			F.Provider->Balances.Add(F.Reserve, 1);
			if (!TestTrue(TEXT("Restart"), F.Reload->StartNativeReload(Source, {}, false, true))) { return; }
			int32 Interruptions{};
			const auto Listener{ F.Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance& Host, const FEquipmentEvent& Event)
			{
				if (Event.EventTag == EquipmentTags::Event_Reload_Interrupted && Host.GetReplicatedStateView(0).IsValid()) { ++Interruptions; }
			}) };
			TestTrue(TEXT("Detach live host"), F.Manager->DetachPartFromEquipment(Root, EquipmentTags::AttachSlot_Underbarrel));
			F.Item->OnEquipmentEventNative.Remove(Listener);
			TestEqual(TEXT("One interruption with retained writable state"), Interruptions, 1);
			TestTrue(TEXT("Outgoing history retired"), F.Reload->GetHistoryForTest().Items.IsEmpty());
		});

		It("publishes interruption locally before retiring history on removal", [this]()
		{
			FReloadFixture F;
			F.Rifle();
			F.Item = F.Add();
			if (!TestTrue(TEXT("Started"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			int32 Interruptions{};
			bool bTerminalVisible{};
			const auto Listener{ F.Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance& Host, const FEquipmentEvent& Event)
			{
				if (Event.EventTag == EquipmentTags::Event_Reload_Interrupted)
				{
					++Interruptions;
					const auto* Row{ Host.FindReloadHistory(0) };
					bTerminalVisible = Row && !Row->RecentTransitions.IsEmpty()
						&& Row->RecentTransitions.Last().EventType == EEquipmentReloadEventType::Interrupted;
				}
			}) };
			TestTrue(TEXT("Remove live item"), F.Manager->RemoveEquipment(F.Slot, EquipmentTags::RemoveReason_Dropped));
			F.Item->OnEquipmentEventNative.Remove(Listener);
			TestEqual(TEXT("Local terminal delivered exactly once"), Interruptions, 1);
			TestTrue(TEXT("Terminal record visible during teardown"), bTerminalVisible);
			TestTrue(TEXT("No retired rows"), F.Reload->GetHistoryForTest().Items.IsEmpty());
		});

		It("rejects early, duplicate and stale input while latching AND without history or payment", [this]()
		{
			FReloadFixture F;
			F.Interactive(EGate::TimedAndInteraction, 1).EarliestInteractionFraction = 0.5f;
			F.Bind();
			if (!TestTrue(TEXT("Begin"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			FEquipmentReloadInteractionRequest Req;
			Req.Entry = F.Info().ReloadEntry;
			Req.Root = F.Item->GetRootInstance();
			Req.Attempt = 1;
			Req.Action = EquipmentTags::Interaction_Reload_InsertShell;
			TestTrue(TEXT("Early"), F.Reload->TestReloadRequest(Req).Reason == EEquipmentReloadDenial::TooEarly);
			F.Manager->SetWorldTimeOverrideForTest(10.5);
			TestTrue(TEXT("Cached denial"), F.Reload->TestReloadRequest(Req).Result == EReceipt::Denied);
			++Req.Attempt;
			const auto Receipt{ F.Reload->TestReloadRequest(Req) };
			TestTrue(TEXT("Accepted"), Receipt.Result == EReceipt::AcceptedWaiting && Receipt.GateRevision == 1);
			TestTrue(TEXT("Duplicate"), F.Reload->TestReloadRequest(Req).Result == EReceipt::AcceptedWaiting);
			++Req.Attempt;
			TestTrue(TEXT("Latch rejects fresh ID"), F.Reload->TestReloadRequest(Req).Reason == EEquipmentReloadDenial::Latched);
			TestTrue(TEXT("Countdown only"), F.Info().bHasReloadTimer && !F.Info().bWaitingForReloadInteraction && !F.Info().bReloadDurationIsIndeterminate);
			TestEqual(TEXT("No extra history"), F.Item->FindReloadHistory(0)->RecentTransitions.Num(), 2);
			TestEqual(TEXT("Unpaid"), F.Provider->PartialCalls, 0);
			F.Manager->SetWorldTimeOverrideForTest(11);
			F.Reload->RevalidateReloads();
			++Req.Attempt;
			TestTrue(TEXT("Consumed key"), F.Reload->TestReloadRequest(Req).Result == EReceipt::Stale);
			TestEqual(TEXT("Exactly one commit"), F.Provider->PartialCalls, 1);
		});

		It("restores an elapsed AND from a detached save without persisting an interaction", [this]()
		{
			for (bool bLatch : { true, false })
			{
				FReloadFixture F;
				F.Pool.ReloadInterruptPolicy = EPolicy::PreservePartialStageTime;
				F.Pool.bPersistReloadProgress = true;
				F.Interactive(EGate::TimedAndInteraction, 1);
				F.Bind();
				if (!TestTrue(TEXT("Begin"), F.Start())) { return; }
				F.Manager->SetWorldTimeOverrideForTest(bLatch ? 10.5 : 11);
				const FEquipmentReloadSignal Signal{ bLatch ? ESignal::Interaction : ESignal::Timer, F.Step.InteractionTag };
				TestTrue(TEXT("One gate"), F.Item->ProcessReloadSignal(F.Step.Key, Signal, F.Step));
				TestEqual(TEXT("Static once elapsed"), F.Info().bRequiresContinuousRefresh, bLatch);
				auto* Save{ NewObject<UTestEquipmentResourceSaveGame>() };
				Save->Snapshot = F.Manager->CaptureLoadoutSnapshot();
				TArray<uint8> Bytes;
				if (!TestTrue(TEXT("Serialize"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return; }
				auto* Loaded{ Cast<UTestEquipmentResourceSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)) };
				if (!Loaded || !TestTrue(TEXT("Saved"), !Loaded->Snapshot.Entries.IsEmpty())) { return; }
				TestEqual(TEXT("Unchanged latch"), F.Info().bInteractionSatisfied, bLatch);
				auto* Destination{ F.NewManager() };
				auto* Restored{ Destination->AddEquipment({ F.Def, F.Slot, false }) };
				Restored->ApplyPersistentStates(Loaded->Snapshot.Entries[0].States);
				FEquipmentReloadStepResult NewStep;
				if (!TestTrue(TEXT("Resume"), Restored->BeginReload({}, Restored->AllocateReloadRequest(0), NewStep))) { return; }
				TestEqual(TEXT("Remaining timer"), NewStep.bNeedsTimer, bLatch);
				TestFalse(TEXT("No saved interaction"), NewStep.bInteractionSatisfied);
				TestTrue(TEXT("Fresh input"), Restored->ProcessReloadSignal(NewStep.Key, { ESignal::Interaction, NewStep.InteractionTag }, NewStep));
				TestEqual(TEXT("Only elapsed AND pays now"), F.Provider->PartialCalls, bLatch ? 0 : 1);
			}
		});

		It("gives OR deadlines precedence and never spins on a zero AND", [this]()
		{
			for (double Time : { 10.7, 11.0 })
			{
				FReloadFixture F;
				F.Interactive(EGate::TimedOrInteraction, 1).EarliestInteractionFraction = 0.6f;
				F.Bind();
				if (!TestTrue(TEXT("Start OR"), F.Start())) { return; }
				F.Manager->SetWorldTimeOverrideForTest(Time);
				TestTrue(TEXT("OR"), F.Item->ProcessReloadSignal(F.Step.Key, { ESignal::Interaction, F.Step.InteractionTag }, F.Step));
				const auto& Record{ F.Item->FindReloadHistory(0)->RecentTransitions.Last(1) };
				TestTrue(TEXT("Winning cause"), Record.Cause == (Time == 11 ? EEquipmentReloadCause::Deadline : EEquipmentReloadCause::Interaction));
				TestEqual(TEXT("One debit"), F.Provider->PartialCalls, 1);
			}
			FReloadFixture F;
			F.Interactive(EGate::TimedAndInteraction, 0);
			F.Bind();
			F.Reload->SetReloadControl(EEquipmentReloadControl::AuthorityAI);
			if (!TestTrue(TEXT("Start AI"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			const auto Info{ F.Info() };
			TestTrue(TEXT("Waiting"), Info.bWaitingForReloadInteraction && Info.bTimeSatisfied && !Info.bHasReloadTimer);
			TestTrue(TEXT("AI insert"), F.Reload->RequestAIReload(F.Item, Info.ReloadEntry, Info.InteractionTag));
			TestEqual(TEXT("One payment"), F.Provider->PartialCalls, 1);
		});

		It("disallows malformed stages, unavailable validators and logical fallback on physical-only weapons", [this]()
		{
			FReloadFixture F;
			auto& Stage{ F.Interactive(EGate::Interaction, 1) };
			TestFalse(TEXT("Pure duration"), F.Start());
			Stage.Duration = 0;
			TestFalse(TEXT("No binding"), F.Start());
			FReloadFixture G;
			G.Interactive(EGate::Interaction, 0);
			G.Bind();
			G.Reload->SetReloadControl(EEquipmentReloadControl::PhysicalOnly);
			TestFalse(TEXT("Missing validator"), G.Reload->StartNativeReload(G.Item, {}, false, true));
			G.Reload->SetReloadControl(EEquipmentReloadControl::Logical);
			TestTrue(TEXT("Logical input"), G.Reload->StartNativeReload(G.Item, {}, false, true));
			TestTrue(TEXT("Cancel"), G.Reload->RequestReloadInteraction(G.Item, {}, G.Info().ReloadEntry, EquipmentTags::Interaction_Reload_Cancel));
			TestFalse(TEXT("Canceled"), G.Info().bIsReloading);
			TestEqual(TEXT("No payment"), G.Provider->PartialCalls, 0);
		});

		It("yields a large instant loop after 128 commits and stops on a static prompt", [this]()
		{
			FReloadFixture F;
			F.Pool.MaxCapacity = 130;
			F.Provider->Balances[F.Reserve] = 130;
			F.Stage(F.Slot, 0, EMode::SingleUnit, true).bLoopUntilFull = true;
			auto& Close{ F.Stage(F.Reserve, 0, EMode::None, false) };
			Close.CompletionMode = EGate::Interaction;
			Close.InteractionTag = EquipmentTags::Interaction_Reload_Finish;
			F.Bind();
			if (!TestTrue(TEXT("Begin"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			TestEqual(TEXT("Budget"), F.Provider->PartialCalls, 128);
			F.Reload->RevalidateReloads();
			TestEqual(TEXT("Remaining inserts"), F.Provider->PartialCalls, 130);
			const auto Live{ F.Info() };
			TestTrue(TEXT("Recovery"), Live.bReloadBlocksTrigger && Live.bWaitingForReloadInteraction && !Live.bRequiresContinuousRefresh);
			TestTrue(TEXT("External cancellation"), F.Item->InterruptReload({}, Live.ReloadEntry.Run));
			TestTrue(TEXT("Fresh registration"), F.Reload->StartNativeReload(F.Item, {}, false, true));
			TestTrue(TEXT("Close"), F.Reload->RequestReloadInteraction(F.Item, {}, F.Info().ReloadEntry, Live.InteractionTag));
			TestFalse(TEXT("No remaining lock"), F.Info().bReloadBlocksTrigger);
		});

		It("exits a waiting loop immediately on reserve loss and preserves the inherited lock", [this]()
		{
			FReloadFixture F;
			F.Stage(F.Reserve, 0, EMode::None, true);
			auto& Insert{ F.Interactive(EGate::Interaction, 0, EMode::SingleUnit) };
			Insert.bLoopUntilFull = true;
			Insert.bBlocksTriggerAfterCompletion = false;
			F.Stage(EquipmentTags::ReloadStage_Default, 1, EMode::None, false);
			F.Bind();
			if (!TestTrue(TEXT("Begin"), F.Reload->StartNativeReload(F.Item, {}, false, true))) { return; }
			F.Provider->Balances[F.Reserve] = 0;
			F.Manager->NotifyReserveChanged(F.Reserve);
			const auto Info{ F.Info() };
			TestTrue(TEXT("Close keeps Open lock"), Info.bReloadBlocksTrigger && Info.ActiveReloadStageIndex == 2);
			TestEqual(TEXT("No insert"), Info.CompletedLoopIterations, 0);
			TestEqual(TEXT("No debit"), F.Provider->PartialCalls, 0);
			const auto& Skip{ F.Item->FindReloadHistory(0)->RecentTransitions.Last(1) };
			TestTrue(TEXT("Exhaustion"), Skip.EventType == EEquipmentReloadEventType::StageSkipped && Skip.Cause == EEquipmentReloadCause::SupplyExhausted);
		});

		It("retains mandatory empty-path recovery across save, transfer and reset-all without charging twice", [this]()
		{
			for (bool bEmpty : { true, false })
			{
				FReloadFixture F;
				F.Pool.InitialAmount = bEmpty ? 0.0f : 1.0f;
				F.Pool.ReloadInterruptPolicy = EPolicy::ResetAllStages;
				F.Pool.bPersistReloadProgress = false;
				F.Rifle();
				if (!TestTrue(TEXT("Begin"), F.Start())) { return; }
				TestEqual(TEXT("Applicable path"), F.Info().TotalReloadStages, bEmpty ? 3 : 2);
				TestTrue(TEXT("Nominal time"), FMath::IsNearlyEqual(F.Info().TotalReloadDuration, bEmpty ? 1.7f : 1.3f, KINDA_SMALL_NUMBER));
				const auto Old{ F.Step };
				FEquipmentReloadStepResult Other;
				TestFalse(TEXT("No second begin"), F.Item->BeginReload({}, F.Item->AllocateReloadRequest(0), Other));
				TestTrue(TEXT("Early callback rearmed"), F.Item->ProcessReloadSignal(Old.Key, {}, Other));
				TestEqual(TEXT("Same entry"), Other.EntrySequence, Old.EntrySequence);
				TestTrue(TEXT("MagOut"), F.Advance());
				TestTrue(TEXT("Mechanical lock"), F.Item->IsTriggerBlockedByReload({}));
				TestFalse(TEXT("Zero cost blocked"), F.Item->CanConsumeResource({}, 0));
				TestFalse(TEXT("Zero commit blocked"), F.Item->CommitConsumeResource({}, 0));
				TestTrue(TEXT("Interrupt"), F.Stop());
				TestTrue(TEXT("Resume without optional progress"), F.Start());
				TestEqual(TEXT("MagIn required"), F.Step.StageIndex, 1);
				TestFalse(TEXT("Old callback rejected"), F.Item->ProcessReloadSignal(Old.Key, {}, Other));
				TestTrue(TEXT("MagIn"), F.Advance());
				TestEqual(TEXT("One withdrawal"), F.Provider->PartialCalls, 1);
				TestEqual(TEXT("Full magazine"), F.Info().CurrentAmount, 3.0f);
				if (!bEmpty)
				{
					TestTrue(TEXT("Tactical ready immediately"), F.Item->CanConsumeResource({}));
					TestFalse(TEXT("No chamber"), F.Info().bIsReloading);
					continue;
				}
				TestEqual(TEXT("Chamber"), F.Step.StageIndex, 2);
				TestEqual(TEXT("Empty reserve"), F.Info().ReserveAmount, 0.0f);
				auto* Save{ NewObject<UTestEquipmentResourceSaveGame>() };
				Save->Snapshot = F.Manager->CaptureLoadoutSnapshot();
				TArray<uint8> Bytes;
				if (!TestTrue(TEXT("Write"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return; }
				auto* Loaded{ Cast<UTestEquipmentResourceSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)) };
				if (!TestNotNull(TEXT("Read"), Loaded) || Loaded->Snapshot.Entries.IsEmpty()) { return; }
				TestTrue(TEXT("Save left timeline running"), F.Info().bIsReloading);
				TestTrue(TEXT("Pause live item"), F.Stop());
				TArray<FEquipmentPersistentStateRecord> Records;
				F.Item->CapturePersistentStates(Records);
				for (const auto* States : { &Records, &Loaded->Snapshot.Entries[0].States })
				{
					auto* Destination{ F.NewManager() };
					auto* Restored{ Destination->AddEquipment({ F.Def, F.Slot, false }) };
					if (!TestNotNull(TEXT("Restore"), Restored)) { return; }
					Restored->ApplyPersistentStates(*States);
					FEquipmentResourceQuery Info;
					TestTrue(TEXT("Resource pool resolves"), Restored->QueryResourceInfo({}, Info));
					TestTrue(TEXT("Full paused rifle can chamber"), Info.bCanReload && Info.bReloadBlocksTrigger && !Info.bIsReloading);
					TestTrue(TEXT("Finish"), FinishTestReload(*Restored));
					TestTrue(TEXT("Can shoot"), Restored->CanConsumeResource({}));
					TestEqual(TEXT("No extra debit"), F.Provider->PartialCalls, 1);
				}
			}
		});

		It("preserves normalized progress across repeated pauses and applies stats over the whole path", [this]()
		{
			for (bool bEmpty : { true, false })
			{
				for (bool bOverride : { true, false })
				{
					FReloadFixture F;
					F.Pool.InitialAmount = bEmpty ? 0 : 1;
					F.Rifle();
					F.Pool.ReloadInterruptPolicy = EPolicy::PreservePartialStageTime;
					auto& Mod{ F.Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_StatModifiers>().Modifiers.AddDefaulted_GetRef() };
					Mod.StatTag = EquipmentTags::Stat_ReloadDuration;
					Mod.Operation = bOverride ? EEquipmentStatModOp::Override : EEquipmentStatModOp::Add;
					Mod.Value = bOverride ? 1.0f : -0.34f;
					if (!TestTrue(TEXT("Start"), F.Start())) { return; }
					TestTrue(TEXT("Scaled total"), FMath::IsNearlyEqual(F.Info().TotalReloadDuration, bOverride ? 1.0f : bEmpty ? 1.36f : 0.96f, KINDA_SMALL_NUMBER));
					const float Duration{ F.Step.EffectiveStageDuration };
					for (float Fraction : { 0.4f, 0.7f })
					{
						F.Manager->SetWorldTimeOverrideForTest(F.Step.Deadline - Duration * (1 - Fraction));
						TestTrue(TEXT("Pause"), F.Stop());
						TestTrue(TEXT("Saved fraction"), FMath::IsNearlyEqual(F.Info().SavedReloadStageProgress, Fraction, KINDA_SMALL_NUMBER));
						TestTrue(TEXT("Resume"), F.Start());
						TestTrue(TEXT("Remainder"), FMath::IsNearlyEqual(F.Step.WaitDuration, Duration * (1 - Fraction), KINDA_SMALL_NUMBER));
					}
				}
			}
		});

		It("keeps a looping first stage distinct across duplicates and exits through Close on depleted reserve", [this]()
		{
			for (bool bBlocking : { true, false })
			{
				FReloadFixture F;
				F.Stage(F.Slot, 0.4f, EMode::SingleUnit, bBlocking).bLoopUntilFull = true;
				F.Stage(F.Reserve, 0.3f, EMode::None, false);
				if (!TestTrue(TEXT("Begin"), F.Start())) { return; }
				const auto Old{ F.Step };
				TestTrue(TEXT("Insert"), F.Advance());
				FEquipmentReloadStepResult Extra;
				TestFalse(TEXT("Duplicate entry"), F.Item->ProcessReloadSignal(Old.Key, {}, Extra));
				TestEqual(TEXT("Count shell separately"), F.Info().CompletedLoopIterations, 1);
				TestEqual(TEXT("Loop incomplete"), F.Info().CompletedReloadStageCount, 0);
				TestEqual(TEXT("Lock matches design"), F.Item->IsTriggerBlockedByReload({}), bBlocking);
				TestTrue(TEXT("Pause"), F.Stop());
				TestTrue(TEXT("Resume"), F.Start());
				TestEqual(TEXT("Index zero"), F.Step.StageIndex, 0);
				TestEqual(TEXT("Iteration two"), F.Step.StageIteration, 2);
				TestEqual(TEXT("Same cycle"), F.Step.Handle.ReloadCycleId, Old.Handle.ReloadCycleId);
				TestTrue(TEXT("New activation"), F.Step.Handle != Old.Handle);
				TestTrue(TEXT("Pause again"), F.Stop());
				F.Provider->Balances[F.Reserve] = 0;
				TestTrue(TEXT("Skip unavailable repeat"), F.Start());
				TestEqual(TEXT("Close"), F.Step.StageIndex, 1);
				TestTrue(TEXT("Close finishes"), F.Advance());
				TestTrue(TEXT("Ready"), F.Item->CanConsumeResource({}));
				TestEqual(TEXT("One shell retained"), F.Info().CurrentAmount, 1.0f);
				TestEqual(TEXT("One draw"), F.Provider->PartialCalls, 1);
			}
		});

		It("recovers when supply disappears and never discards loaded rounds on a zero grant", [this]()
		{
			for (bool bShotgun : { true, false })
			{
				FReloadFixture F;
				F.Pool.InitialAmount = 1;
				if (bShotgun)
				{
					F.Stage(F.Slot, 0, EMode::None, true);
					F.Stage(F.Reserve, 0, EMode::SingleUnit, true).bLoopUntilFull = true;
					F.Stage(EquipmentTags::ReloadStage_Default, 0, EMode::None, false);
				}
				else
				{
					F.Rifle();
					F.Pool.bDiscardRemainingOnReload = true;
					F.Provider->bRejectPartial = true;
				}
				if (!TestTrue(TEXT("Begin"), F.Start())) { return; }
				if (bShotgun) { F.Provider->Balances[F.Reserve] = 0; }
				TestTrue(TEXT("Open"), F.Advance());
				TestEqual(TEXT("Next operation"), F.Step.StageIndex, bShotgun ? 2 : 1);
				TestTrue(TEXT("Recover"), F.Advance());
				TestEqual(TEXT("No transfer"), F.Step.AmountTransferred, 0.0f);
				TestEqual(TEXT("Preserve ammo"), F.Info().CurrentAmount, 1.0f);
				TestTrue(TEXT("Ready"), F.Item->CanConsumeResource({}));
			}
		});

		It("joins either delivery order without replaying old effects and preserves outstanding shots", [this]()
		{
			for (bool bEndFirst : { true, false })
			{
				FResourcePeers P;
				if (!TestTrue(TEXT("Peers"), P.Initialize())) { return; }
				TestTrue(TEXT("Paid shot"), P.Server->CommitConsumeResource({}));
				P.Deliver();
				int32 Terminals{}, Starts{}, Entries{}, Commits{};
				const auto Handler{ P.Client->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
				{
					if (const auto* Data{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() })
					{
						Starts += Data->EventType == EEquipmentReloadEventType::Started;
						Entries += Data->EventType == EEquipmentReloadEventType::StageEntered;
						Terminals += Data->EventType == EEquipmentReloadEventType::Completed;
						Commits += Data->EventType == EEquipmentReloadEventType::StageCompleted && Data->bCommittedResource;
					}
				}) };
				// Reuse a client key only after the first result has been consumed.
				const FEquipmentReloadRequest Request{ 73, P.Server->GetInstanceSerialId() };
				for (int32 I{ 1 }; I <= 2; ++I)
				{
					FEquipmentReloadStepResult Predicted, Live;
					TestTrue(TEXT("Owner prediction"), P.Client->BeginReload({}, Request, Predicted));
					TestTrue(TEXT("Authority start"), P.Server->BeginReload({}, Request, Live));
					P.DeliverHistory();
					TestEqual(TEXT("Future history withheld"), Starts, I);
					P.Deliver();
					TestEqual(TEXT("Confirmed entry deduplicated"), Entries, I);
					int32 Debit{};
					TestTrue(TEXT("Independent pending shot"), P.Client->CommitConsumeResourcePredicted({}, Debit, 1, { 92, I }));
					if (bEndFirst)
					{
						P.Client->ReleaseReloadPrediction({}, Request, false);
						TestEqual(TEXT("No inferred outcome"), Terminals, I - 1);
					}
					P.Authority->SetWorldTimeOverrideForTest(Live.Deadline);
					TestTrue(TEXT("Finish live"), P.Server->ProcessReloadSignal(Live.Key, {}, Live));
					// Apply the snapshot before the history callback in the same frame.
					*P.ClientState = *P.ServerState;
					P.DeliverHistory();
					P.Deliver();
					P.DeliverHistory();
					P.Client->ReleaseReloadPrediction({}, Request, false);
					TestEqual(TEXT("Exactly one result"), Terminals, I);
					TestEqual(TEXT("Only authority reports the transfer"), Commits, I);
					FEquipmentResourceQuery Query;
					TestTrue(TEXT("Resource pool resolves"), P.Client->QueryResourceInfo({}, Query));
					TestTrue(TEXT("Shot still pending"), Query.bHasPendingPrediction);
					TestTrue(TEXT("Settle paid shot"), P.Commit({ 92, I }));
					P.Deliver();
				}
				P.Client->OnEquipmentEventNative.Remove(Handler);
			}
		});

		It("joins delayed history across frames and performs only one StateSync on timeout", [this]()
		{
			FResourcePeers P;
			if (!TestTrue(TEXT("Peers"), P.Initialize())) { return; }
			auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(P.Owner) };
			if (!TestNotNull(TEXT("Replica coordinator"), Reload)) { return; }
			P.Deliver();
			int32 Syncs{}, Transitions{};
			const auto Listener{ P.Client->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
			{
				const auto* Data{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
				if (!Data) { return; }
				if (Data->EventType == EEquipmentReloadEventType::StateSync) { ++Syncs; }
				else { ++Transitions; }
			}) };
			TestTrue(TEXT("Fire before reload"), P.Server->CommitConsumeResource({}));
			TestTrue(TEXT("Complete cycle"), FinishTestReload(*P.Server));
			P.Deliver();
			for (double Now : { 10.05, 10.15, 10.25 })
			{
				P.Owner->SetWorldTimeOverrideForTest(Now);
				Reload->PumpPendingJoinsForTest();
				P.Deliver();
				TestEqual(TEXT("One bounded wait"), Reload->GetPendingJoinCountForTest(), 1);
				TestEqual(TEXT("No premature fallback"), Syncs, 0);
			}
			P.DeliverHistory();
			TestEqual(TEXT("Joined four transitions"), Transitions, 4);
			TestEqual(TEXT("Wait removed"), Reload->GetPendingJoinCountForTest(), 0);

			TestTrue(TEXT("Start second gap"), P.Server->ResetReloadProgress({}));
			P.Deliver();
			P.Owner->SetWorldTimeOverrideForTest(10.50);
			P.Deliver();
			P.Owner->SetWorldTimeOverrideForTest(10.65);
			Reload->PumpPendingJoinsForTest();
			TestEqual(TEXT("Wait expired from the original deadline"), Reload->GetPendingJoinCountForTest(), 0);
			P.DeliverHistory();
			P.Deliver();
			Reload->PumpPendingJoinsForTest();
			TestEqual(TEXT("Only one fallback"), Syncs, 1);
			TestEqual(TEXT("No late replay"), Transitions, 4);
			TestTrue(TEXT("Another gap before teardown"), P.Server->ResetReloadProgress({}));
			P.Deliver();
			TestEqual(TEXT("Waiting for unrelated final record"), Reload->GetPendingJoinCountForTest(), 1);
			P.Owner->SetReplicatedSlotStateForTest(P.Client->GetSlotTag(), {});
			TestEqual(TEXT("Unslot cancels join without terminal history"), Reload->GetPendingJoinCountForTest(), 0);
			P.Owner->SetWorldTimeOverrideForTest(11.5);
			Reload->PumpPendingJoinsForTest();
			P.DeliverHistory();
			TestEqual(TEXT("No fallback for a removed replica"), Syncs, 1);
			TestEqual(TEXT("Retired host ignores late transitions"), Transitions, 4);
			P.Client->OnEquipmentEventNative.Remove(Listener);
		});

		It("replays exactly sixteen records and converges to idle on overflow, reset or a late history", [this]()
		{
			FResourcePeers P;
			if (!TestTrue(TEXT("Peers"), P.Initialize())) { return; }
			P.Deliver();
			int32 Syncs{}, Transitions{};
			const auto Handler{ P.Client->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
			{
				const auto* Data{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
				if (!Data) { return; }
				if (Data->EventType == EEquipmentReloadEventType::StateSync && !Data->bIsReloading) { ++Syncs; }
				else { ++Transitions; }
			}) };
			TestTrue(TEXT("Reset before first run"), P.Server->ResetReloadProgress({}));
			P.DeliverHistory();
			P.Deliver();
			TestEqual(TEXT("Idle reset"), Syncs, 1);
			for (int32 Count : { 4, 5 })
			{
				for (int32 I{}; I < Count; ++I)
				{
					TestTrue(TEXT("Fire"), P.Server->CommitConsumeResource({}));
					TestTrue(TEXT("Full cycle"), FinishTestReload(*P.Server));
				}
				P.DeliverHistory();
				P.Deliver();
				P.Deliver();
				P.DeliverHistory();
				TestEqual(TEXT("Only the complete range replays"), Transitions, 16);
				TestEqual(TEXT("One extra idle sync on overflow"), Syncs, Count == 4 ? 1 : 2);
			}
			P.Server->ResetReloadProgress({});
			P.Deliver();
			P.Client->NotifyReloadHistory(0, true);
			P.DeliverHistory();
			TestEqual(TEXT("Late history cannot replay"), Syncs, 3);
			P.Client->OnEquipmentEventNative.Remove(Handler);
		});

		It("keeps the paid insert and suppresses the next entry when a provider cancels synchronously", [this]()
		{
			FReloadFixture F;
			F.Stage(F.Slot, 0, EMode::SingleUnit, false).bLoopUntilFull = true;
			if (!TestTrue(TEXT("Start"), F.Start())) { return; }
			const auto Old{ F.Step };
			F.Provider->OnWithdrawal = [&]()
			{
				FEquipmentReloadStepResult Out;
				TestFalse(TEXT("No recursive advance"), F.Item->ProcessReloadSignal(Old.Key, {}, Out));
				TestTrue(TEXT("Cancel pending transfer"), F.Item->InterruptReload({}, Old.Handle));
			};
			TestFalse(TEXT("Advance interrupted"), F.Advance());
			F.Provider->OnWithdrawal = {};
			TestEqual(TEXT("One debit"), F.Provider->PartialCalls, 1);
			TestEqual(TEXT("One paid unit retained"), F.Info().CurrentAmount, 1.0f);
			TestFalse(TEXT("No live run"), F.Info().bIsReloading);
			const auto& History{ F.Item->FindReloadHistory(0)->RecentTransitions };
			TestEqual(TEXT("No extra entry"), History.Num(), 4);
			TestTrue(TEXT("One interruption"), History.Last().EventType == EEquipmentReloadEventType::Interrupted);
		});

		It("remaps a renamed chamber after a transfer without replaying MagIn", [this]()
		{
			FReloadFixture F;
			F.Rifle();
			if (!TestTrue(TEXT("Begin"), F.Start()) || !F.Advance() || !F.Advance()) { return; }
			TArray<FEquipmentPersistentStateRecord> Records;
			F.Item->CapturePersistentStates(Records);
			F.Pool.ReloadStages.Last().StageTag = EquipmentTags::Action_Reload;
			F.Pool.ReloadStages.Last().Duration = 1.2f;
			auto* Manager{ F.NewManager() };
			auto* Restored{ Manager->AddEquipment({ F.Def, F.Slot, false }) };
			if (!TestNotNull(TEXT("Restored"), Restored)) { return; }
			Restored->ApplyPersistentStates(Records);
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Restored->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Compatible mandatory role"), Info.MandatoryReloadStageTag, EquipmentTags::Action_Reload.GetTag());
			TestTrue(TEXT("Blocked until recovery"), Info.bReloadBlocksTrigger);
			TestTrue(TEXT("Finish"), FinishTestReload(*Restored));
			TestEqual(TEXT("No second debit"), F.Provider->PartialCalls, 1);
		});

		It("isolates paid child shots from both root and independent reload histories", [this]()
		{
			FReloadFixture F;
			F.Stage(F.Slot, 0, EMode::FullMagazine, false);
			auto* Root{ F.MountUnderbarrel() };
			if (!TestNotNull(TEXT("Mounted"), Root) || !TestTrue(TEXT("Refilled"), F.Start() && F.Advance())) { return; }
			auto* History{ F.Item->FindReloadHistory(0) };
			if (!TestNotNull(TEXT("Child history"), History)) { return; }
			const int32 Key{ History->ReplicationKey };
			TestTrue(TEXT("Paid shot"), F.Item->CommitConsumeResource({}));
			TestEqual(TEXT("No history dirty"), F.Item->FindReloadHistory(0)->ReplicationKey, Key);
			TestNull(TEXT("No root history created"), Root->FindReloadHistory(0));
		});

		It("bounds history separately from ammo and preserves the last terminal until another result", [this]()
		{
			FReloadFixture F;
			F.Stage(F.Slot, 0, EMode::FullMagazine, false);
			F.Provider->InfiniteTags.Add(F.Reserve);
			for (int32 I{}; I < 6; ++I)
			{
				if (!TestTrue(TEXT("Start"), F.Start()) || !TestTrue(TEXT("Instant refill"), F.Advance())) { return; }
				auto* History{ F.Item->FindReloadHistory(0) };
				if (!TestNotNull(TEXT("History"), History)) { return; }
				TestEqual(TEXT("Bound"), History->RecentTransitions.Num(), FMath::Min(16, 4 * (I + 1)));
				TestEqual(TEXT("Continuous"), History->RecentTransitions.Last().Sequence, int64{ 4 * (I + 1) });
				const int32 Key{ History->ReplicationKey };
				TestTrue(TEXT("Paid shot"), F.Item->CommitConsumeResource({}));
				TestEqual(TEXT("No history dirty"), F.Item->FindReloadHistory(0)->ReplicationKey, Key);
			}
			TestTrue(TEXT("Start again"), F.Start());
			TestEqual(TEXT("Last terminal retained"), F.Item->GetReplicatedStateView(0).Get<FComponentState_Resource>().Reload.LastTerminal.Sequence, int64{24});
			TestTrue(TEXT("Explicit reset"), F.Item->ResetReloadProgress({}));
			TestFalse(TEXT("Timer invalidated"), F.Advance());
			TestEqual(TEXT("No implicit refill"), F.Info().CurrentAmount, 2.0f);
		});
	});

	Describe("FEquipmentComponent_Resource & UEquipmentGlobalSystem_Resource", [this]()
	{
		It("round-trips evaluated energy and overheat through SaveGame across a clock reset", [this]()
		{
			FResourceFixture F;
			F.ConfigureEnergy(10.0f, 2.0f);
			auto* Source{ F.Manager };
			Source->SetWorldTimeOverrideForTest(1000.0);
			auto* Original{ F.Add() };
			if (!TestNotNull(TEXT("Source pool"), Original))
			{
				return;
			}
			int32 PredictionId{};
			TestTrue(TEXT("Empty pool"), Original->CommitConsumeResourcePredicted({}, PredictionId, 100.0f, { 17, 1 }));
			const auto& Live{ Original->GetReplicatedStateView(0).Get<FComponentState_Resource>() };
			Source->SetWorldTimeOverrideForTest(1005.0);
			auto* Save{ NewObject<UTestEquipmentResourceSaveGame>(GetTransientPackage()) };
			Save->Snapshot = Source->CaptureLoadoutSnapshot();
			TestEqual(TEXT("Live anchor is untouched"), Live.AnchorServerTime, 1000.0);
			TestEqual(TEXT("Live amount stays lazy"), Live.AnchorAmount, 0.0f);
			TestTrue(TEXT("Live receipt retained"), Live.HasResolved({ 17, 1 }));
			if (!TestEqual(TEXT("One saved item"), Save->Snapshot.Entries.Num(), 1)
				|| !TestEqual(TEXT("One pool"), Save->Snapshot.Entries[0].States.Num(), 1))
			{
				return;
			}
			const auto& Saved{ Save->Snapshot.Entries[0].States[0].State.Get<FComponentState_Resource>() };
			TestEqual(TEXT("Three seconds of earned regen"), Saved.AnchorAmount, 30.0f);
			TestEqual(TEXT("Snapshot uses zero-relative time"), Saved.AnchorServerTime, -2.0);
			TestTrue(TEXT("No in-memory receipts"), Saved.ResolvedOperations.IsEmpty());
			TestEqual(TEXT("No previous debit count"), Saved.ConsumeSequence, 0);
			TestEqual(TEXT("No previous revision"), Saved.Revision, 0);

			TArray<uint8> Bytes;
			if (!TestTrue(TEXT("Serialize a real USaveGame"), UGameplayStatics::SaveGameToMemory(Save, Bytes)))
			{
				return;
			}
			auto* Loaded{ Cast<UTestEquipmentResourceSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)) };
			if (!TestNotNull(TEXT("Deserialize save"), Loaded))
			{
				return;
			}
			auto* Destination{ F.NewManager() };
			Destination->SetWorldTimeOverrideForTest(1.0);
			Destination->RegisterDefinitionForTest(F.Def);
			Destination->ApplyLoadoutSnapshot(Loaded->Snapshot);
			auto* Restored{ Destination->GetSlotInstance(F.Slot) };
			if (!TestNotNull(TEXT("Restored pool"), Restored))
			{
				return;
			}
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Can query restored pool"), Restored->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Balance at restore"), Info.CurrentAmount, 30.0f);
			TestTrue(TEXT("Still locked below threshold"), Info.bIsOverheated);
			Destination->SetWorldTimeOverrideForTest(2.0);
			TestTrue(TEXT("Resource pool resolves"), Restored->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Regen resumes immediately"), Info.CurrentAmount, 40.0f);
			TestFalse(TEXT("Recovers at threshold"), Info.bIsOverheated);
			TestTrue(TEXT("Old receipt cannot reject new shot"), Restored->CommitConsumeResourcePredicted({}, PredictionId, 1.0f, { 17, 1 }));

			Source->SetWorldTimeOverrideForTest(1006.0);
			TArray<FEquipmentPersistentStateRecord> Recovered;
			Original->CapturePersistentStates(Recovered);
			if (TestEqual(TEXT("Recaptured recovered pool"), Recovered.Num(), 1))
			{
				TestFalse(TEXT("Capture evaluates lockout too"), Recovered[0].State.Get<FComponentState_Resource>().bOverheated);
			}
		});

		It("requires unique explicit resource IDs for checks, predicted debits, queries and reloads", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag Named{ EquipmentTags::Action_Reload.GetTag() };
			const auto CheckMissing{ [&](UEquipmentInstance& Item)
			{
				FEquipmentResourceQuery Info;
				TestFalse(TEXT("No query fallback"), Item.QueryResourceInfo(Named, Info));
				TestFalse(TEXT("No preflight fallback"), Item.CanConsumeResource(Named));
				TestFalse(TEXT("No direct debit"), Item.CommitConsumeResource(Named));
				int32 Prediction{ 17 };
				TestFalse(TEXT("No predicted debit"), Item.CommitConsumeResourcePredicted(Named, Prediction, 1.0f, { 12, 1 }));
				TestEqual(TEXT("Prediction cleared"), Prediction, 0);
				TestFalse(TEXT("No reload fallback"), FinishTestReload(Item, Named));
			} };
			auto* Uninitialized{ NewObject<UEquipmentInstance>() };
			CheckMissing(*Uninitialized);
			auto* Manager{ CreateTestManager(Registry, Slot, nullptr) };
			auto* Free{ Manager->AddEquipment({ NewObject<UEquipmentDefinition>(), Slot, false }) };
			if (!TestNotNull(TEXT("Resource-free item"), Free))
			{
				return;
			}
			CheckMissing(*Free);
			TestFalse(TEXT("No implicit waiver for a requested debit"), Free->CanConsumeResource({}));
			TestTrue(TEXT("No payment source"), Free->TryDebitExact({}, 1.0f) == EEquipmentPaymentResult::Absent);
			TestTrue(TEXT("Pending definition"), Uninitialized->TryDebitExact({}, 1.0f) == EEquipmentPaymentResult::Pending);
			Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped);
			auto* Def{ NewObject<UEquipmentDefinition>() };
			for (const FName Id : { FName{ TEXT("One") }, FName{ TEXT("Two") } })
			{
				auto& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
				Pool.ResourceIdTag = Named;
				Pool.ComponentId = Id;
				Pool.InitialAmount = 7.0f;
			}
			auto* Item{ Manager->AddEquipment({ Def, Slot, false }) };
			if (!TestNotNull(TEXT("Simulate a cooked ambiguous definition"), Item))
			{
				return;
			}
			CheckMissing(*Item);
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Primary remains ordered"), Item->QueryResourceInfo({}, Info) && Info.CurrentAmount == 7.0f);
			TestTrue(TEXT("Unnamed payment requires a unique pool"), Item->TryDebitExact({}, 1.0f) == EEquipmentPaymentResult::Ambiguous);
			TestTrue(TEXT("Duplicate named balance"), Item->QueryBalance(Named, Info) == EEquipmentPaymentResult::Ambiguous);
			TestTrue(TEXT("No debit on ambiguity"), Item->QueryResourceInfo({}, Info) && Info.CurrentAmount == 7.0f);
		});

		It("preserves partial delay and tagged pool identities on transfer to a later clock", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag Primary{ EquipmentTags::RemoveReason_Consumed.GetTag() };
			const FGameplayTag Secondary{ EquipmentTags::RemoveReason_ReturnedToInventory.GetTag() };
			auto* Source{ CreateTestManager(Registry, Slot, nullptr) };
			auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			Def->AllowedSlotTags.AddTag(Slot);
			auto& Energy{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Energy.ResourceIdTag = Primary;
			Energy.RefillMode = EEquipmentResourceRefillMode::PassiveRegen;
			Energy.RegenDelaySeconds = 2.0f;
			Energy.RegenRatePerSecond = 5.0f;
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>().ResourceIdTag = Secondary;
			auto* Instance{ Source->AddEquipment({ Def, Slot, false }) };
			if (!TestNotNull(TEXT("Two resource pools"), Instance))
			{
				return;
			}
			TestTrue(TEXT("Spend primary"), Instance->CommitConsumeResource(Primary, 15.0f));
			TestTrue(TEXT("Spend secondary"), Instance->CommitConsumeResource(Secondary, 3.0f));
			Source->SetWorldTimeOverrideForTest(11.0);
			FEquipmentAddParams Transfer;
			Transfer.Definition = Def;
			Transfer.SlotTag = Slot;
			Transfer.bHasInitialState = true;
			TestTrue(TEXT("Capture transfer"), Source->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped, &Transfer.InitialState));
			Def->Components.Swap(0, 1);
			auto* Destination{ CreateTestManager(Registry, Slot, nullptr) };
			Destination->SetWorldTimeOverrideForTest(5000.0);
			auto* Restored{ Destination->AddEquipment(Transfer) };
			if (!TestNotNull(TEXT("Transferred item"), Restored))
			{
				return;
			}
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Secondary found"), Restored->QueryResourceInfo(Secondary, Info));
			TestEqual(TEXT("Secondary follows tag"), Info.CurrentAmount, 27.0f);
			TestTrue(TEXT("Primary found"), Restored->QueryResourceInfo(Primary, Info));
			TestEqual(TEXT("No time earned in transit"), Info.CurrentAmount, 15.0f);
			const auto& State{ Restored->GetReplicatedStateView(1).Get<FComponentState_Resource>() };
			TestEqual(TEXT("Unkeyed debit count reset"), State.UnkeyedConsumeSequence, 0);
			Destination->SetWorldTimeOverrideForTest(5001.0);
			TestTrue(TEXT("Resource pool resolves"), Restored->QueryResourceInfo(Primary, Info));
			TestEqual(TEXT("Remaining second elapses"), Info.CurrentAmount, 15.0f);
			Destination->SetWorldTimeOverrideForTest(5002.0);
			TestTrue(TEXT("Resource pool resolves"), Restored->QueryResourceInfo(Primary, Info));
			TestEqual(TEXT("One second of regen"), Info.CurrentAmount, 20.0f);
		});

		It("covers Gun manual reload (FullMagazine, partial reserve, bDiscardRemainingOnReload, SaveGame bInitialized)", [this]()
		{
			FResourceFixture F;
			F.SetReserve(25.0f);
			F.Pool.MaxCapacity = F.Pool.InitialAmount = 30.0f;
			F.Pool.RefillMode = EEquipmentResourceRefillMode::ManualReload;
			F.Pool.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::FullMagazine;
			auto* Inst{ F.Add() };
			if (!TestNotNull(TEXT("Gun slotted"), Inst))
			{
				return;
			}

			FEquipmentResourceQuery Info;
			TestTrue(TEXT("QueryResourceInfo succeeds"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Initial mag = 30"), FMath::IsNearlyEqual(Info.CurrentAmount, 30.0f, 1e-4f));
			TestFalse(TEXT("Full mag cannot reload"), Info.bCanReload);

			// Consume 10 rounds
			for (int32 i = 0; i < 10; ++i)
			{
				TestTrue(TEXT("Shot consumes 1"), Inst->CommitConsumeResource(FGameplayTag()));
			}
			TestTrue(TEXT("Query after 10 shots"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Mag = 20"), FMath::IsNearlyEqual(Info.CurrentAmount, 20.0f, 1e-4f));
			TestTrue(TEXT("Can reload with 20/30"), Info.bCanReload);

			// Reload draws 10 from 25 reserve -> 30 mag, 15 reserve
			TestTrue(TEXT("Reload succeeds"), FinishTestReload(*Inst));
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Mag refilled to 30"), FMath::IsNearlyEqual(Info.CurrentAmount, 30.0f, 1e-4f));
			TestTrue(TEXT("Reserve reduced to 15"), FMath::IsNearlyEqual(F.Provider->Balances[F.Reserve], 15.0f, 1e-4f));

			// SaveGame snapshot preservation: capture at 20 rounds and re-apply to fresh instance
			for (int32 i = 0; i < 10; ++i)
			{
				TestTrue(TEXT("Shot before saving consumes one round"), Inst->CommitConsumeResource(FGameplayTag()));
			}
			TArray<FEquipmentPersistentStateRecord> SavedRecords;
			Inst->CapturePersistentStates(SavedRecords);
			TestEqual(TEXT("1 persistent record captured"), SavedRecords.Num(), 1);

			auto* Manager2{ F.NewManager() };
			auto* RestoredInst{ Manager2->AddEquipment({ F.Def, F.Slot, false }) };
			if (!TestNotNull(TEXT("Restored gun slotted"), RestoredInst))
			{
				return;
			}
			RestoredInst->ApplyPersistentStates(SavedRecords);
			TestTrue(TEXT("Resource pool resolves"), RestoredInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Restored mag retains 20 rounds"), FMath::IsNearlyEqual(Info.CurrentAmount, 20.0f, 1e-4f));

			// Partial reserve (15 left), consume 20 -> mag=0, reload fills to 15 and leaves 0 reserve
			for (int32 i = 0; i < 20; ++i)
			{
				TestTrue(TEXT("Shot after restoring consumes one round"), RestoredInst->CommitConsumeResource(FGameplayTag()));
			}
			TestFalse(TEXT("Empty mag fails CanConsumeResource"), RestoredInst->CanConsumeResource(FGameplayTag()));
			TestTrue(TEXT("Partial reserve reload commits"), FinishTestReload(*RestoredInst));
			TestTrue(TEXT("Resource pool resolves"), RestoredInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Mag partial refill = 15"), FMath::IsNearlyEqual(Info.CurrentAmount, 15.0f, 1e-4f));
			TestTrue(TEXT("Reserve exhausted = 0"), FMath::IsNearlyEqual(F.Provider->Balances[F.Reserve], 0.0f, 1e-4f));
			TestFalse(TEXT("Cannot reload when reserve = 0"), Info.bCanReload);
		});

		It("covers Shotgun SingleUnit reload and bDiscardRemainingOnReload", [this]()
		{
			FResourceFixture F;
			F.ConfigureShotgun();
			auto* Inst{ F.Add() };
			if (!TestNotNull(TEXT("Shotgun slotted"), Inst))
			{
				return;
			}

			TestTrue(TEXT("Reload 1st shell"), FinishTestReload(*Inst));
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Shotgun shells = 2"), FMath::IsNearlyEqual(Info.CurrentAmount, 2.0f, 1e-4f));
			TestTrue(TEXT("Reserve = 9"), FMath::IsNearlyEqual(F.Provider->Balances[F.Reserve], 9.0f, 1e-4f));
			TestTrue(TEXT("Still reloadable"), Info.bCanReload);

			// Tactical mag-drop reload discards unspent rounds before refilling from reserve
			auto* DropMagDef{ NewObject<UEquipmentDefinition>() };
			DropMagDef->AllowedSlotTags.AddTag(F.Slot);
			auto& Drop{ DropMagDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Drop.ReserveResourceTag = F.Reserve;
			Drop.MaxCapacity = 4.0f;
			Drop.InitialAmount = 2.0f;
			Drop.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::FullMagazine;
			Drop.bDiscardRemainingOnReload = true;

			F.Manager->RemoveEquipment(F.Slot, EquipmentTags::RemoveReason_Replaced);
			auto* DropMagInst{ F.Manager->AddEquipment({ DropMagDef, F.Slot, false }) };
			if (!TestNotNull(TEXT("DropMag gun slotted"), DropMagInst))
			{
				return;
			}
			TestTrue(TEXT("DropMag reload commits"), FinishTestReload(*DropMagInst));
			TestTrue(TEXT("Resource pool resolves"), DropMagInst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("DropMag refilled to 4"), FMath::IsNearlyEqual(Info.CurrentAmount, 4.0f, 1e-4f));
			TestTrue(TEXT("DropMag discarded remaining 2 and consumed full 4 from 9 -> 5"), FMath::IsNearlyEqual(F.Provider->Balances[F.Reserve], 5.0f, 1e-4f));
		});

		It("fills a SingleUnit magazine with a stale discard flag and stops at capacity for both reserve types", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			for (const bool bInfinite : { false, true })
			{
				FResourceFixture F{ Registry };
				F.ConfigureShotgun();
				F.Pool.bInfiniteReserve = bInfinite;
				F.Pool.bDiscardRemainingOnReload = true;
				auto* Inst{ F.Add() };
				if (!TestNotNull(TEXT("Shotgun slotted"), Inst))
				{
					return;
				}

				// Bound the loop even when testing the infinite-reserve failure case.
				for (int32 Step{ 1 }; Step <= 3; ++Step)
				{
					TestTrue(TEXT("Insert succeeds"), FinishTestReload(*Inst));
					FEquipmentResourceQuery Info;
					TestTrue(TEXT("Query succeeds"), Inst->QueryResourceInfo(FGameplayTag(), Info));
					TestEqual(TEXT("Each insert retains earlier shells"), Info.CurrentAmount, 1.0f + Step);
					TestEqual(TEXT("Loop ends when full"), Info.bCanReload, Step < 3);
				}
				TestFalse(TEXT("Full magazine rejects further inserts"), FinishTestReload(*Inst));
				TestEqual(TEXT("Only missing shells consumed"), F.Provider->Balances[F.Reserve], bInfinite ? 10.0f : 7.0f);
			}
		});

		It("covers Bow DirectFromProvider and InfiniteReserve", [this]()
		{
			FResourceFixture F;
			F.SetReserve(2.0f);
			F.Pool.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			F.Pool.RefillMode = EEquipmentResourceRefillMode::None;
			auto* Inst{ F.Add() };
			if (!TestNotNull(TEXT("Bow slotted"), Inst))
			{
				return;
			}

			TestFalse(TEXT("DirectFromProvider cannot reload"), Inst->CanReloadResource(FGameplayTag()));
			TArray<FEquipmentPersistentStateRecord> ProviderRecords;
			Inst->CapturePersistentStates(ProviderRecords);
			TestTrue(TEXT("Provider-owned reserves stay out of item saves"), ProviderRecords.IsEmpty());
			TestTrue(TEXT("Arrow 1 commits"), Inst->CommitConsumeResource(FGameplayTag()));
			TestTrue(TEXT("Arrow 2 commits"), Inst->CommitConsumeResource(FGameplayTag()));
			TestFalse(TEXT("Quiver empty fails check"), Inst->CanConsumeResource(FGameplayTag()));

			F.Provider->InfiniteTags.Add(F.Reserve);
			TestTrue(TEXT("HasInfiniteResource allows unlimited fire"), Inst->CanConsumeResource(FGameplayTag()));
			TestTrue(TEXT("Commit succeeds with infinite reserve"), Inst->CommitConsumeResource(FGameplayTag()));
		});

		It("covers explicit energy prices, lazy regeneration and overheat recovery", [this]()
		{
			FResourceFixture F;
			F.ConfigureEnergy(20.0f, 1.0f);
			auto* Inst{ F.Add() };
			if (!TestNotNull(TEXT("Energy weapon slotted"), Inst))
			{
				return;
			}

			TestTrue(TEXT("Invalid price"), Inst->TryDebitExact({}, -1.0f) == EEquipmentPaymentResult::InvalidAmount);
			TestTrue(TEXT("Unaffordable price"), Inst->TryDebitExact({}, 101.0f) == EEquipmentPaymentResult::Insufficient);
			TestTrue(TEXT("Shot 1 consumes 50"), Inst->CommitConsumeResource(FGameplayTag(), 50.0f));
			TestTrue(TEXT("Shot 2 consumes remaining 50"), Inst->CommitConsumeResource(FGameplayTag(), 50.0f));

			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Weapon is overheated"), Info.bIsOverheated);
			TestFalse(TEXT("Overheated weapon blocks fire even if free shot"), Inst->CanConsumeResource(FGameplayTag(), 0.0f));

			// Advance time to t=11.5 (0.5s past 1.0s delay -> 10 energy < 40 recovery threshold -> still overheated)
			F.Manager->SetWorldTimeOverrideForTest(11.5);
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Regenerated to 10"), FMath::IsNearlyEqual(Info.CurrentAmount, 10.0f, 1e-4f));
			TestTrue(TEXT("Still overheated below 40%"), Info.bIsOverheated);
			TestFalse(TEXT("Still blocked while overheated"), Inst->CanConsumeResource(FGameplayTag(), 10.0f));

			// Advance time to t=13.0 (2.0s past delay -> 40 energy >= 40 -> overheat clears!)
			F.Manager->SetWorldTimeOverrideForTest(13.0);
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Regenerated to 40"), FMath::IsNearlyEqual(Info.CurrentAmount, 40.0f, 1e-4f));
			TestFalse(TEXT("Overheat cleared at 40%"), Info.bIsOverheated);
			TestTrue(TEXT("Explicit cost 25 permitted"), Inst->CanConsumeResource(FGameplayTag(), 25.0f));
		});

		It("requires an exact provider debit for shots while allowing partial reloads", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag Reserve{ EquipmentTags::RemoveReason_ReturnedToInventory.GetTag() };
			auto* Provider{ NewObject<UTestEquipmentResourceProvider>(GetTransientPackage()) };
			Provider->Balances.Add(Reserve, 3.0f);
			Provider->bRejectExact = true;
			auto* Manager{ CreateTestManager(Registry, Slot, Provider) };
			auto* Direct{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			auto& Cost{ Direct->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Cost.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			Cost.ReserveResourceTag = Reserve;

			auto* Item{ Manager->AddEquipment({ Direct, Slot, false }) };
			if (!TestNotNull(TEXT("Direct item"), Item))
			{
				return;
			}
			int32 Changes{};
			const auto Listener{ Item->OnResourceStateChanged.AddLambda([&](UEquipmentInstance&, int32) { ++Changes; }) };
			TestTrue(TEXT("Preflight sees sufficient reserve"), Item->CanConsumeResource({}, 2.0f));
			TestTrue(TEXT("Provider refuses at commit"), Item->TryDebitExact({}, 2.0f) == EEquipmentPaymentResult::Refused);
			TestEqual(TEXT("Exact request made"), Provider->ExactCalls, 1);
			TestEqual(TEXT("No partial fallback"), Provider->PartialCalls, 0);
			TestEqual(TEXT("Refusal preserves balance"), Provider->Balances.FindChecked(Reserve), 3.0f);
			TestEqual(TEXT("Refusal is silent"), Changes, 0);
			Provider->bRejectExact = false;
			TestTrue(TEXT("Successful exact debit"), Item->CommitConsumeResource({}, 2.0f));
			TestEqual(TEXT("Two units charged"), Provider->Balances.FindChecked(Reserve), 1.0f);
			TestEqual(TEXT("One notification"), Changes, 1);
			Item->OnResourceStateChanged.Remove(Listener);
			Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced);
			auto* Magazine{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			auto& Pool{ Magazine->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Pool.MaxCapacity = 4.0f;
			Pool.InitialAmount = 0.0f;
			Pool.RefillMode = EEquipmentResourceRefillMode::ManualReload;
			Pool.ReserveResourceTag = Reserve;
			auto* Reloadable{ Manager->AddEquipment({ Magazine, Slot, false }) };
			if (!TestNotNull(TEXT("Reloadable item"), Reloadable))
			{
				return;
			}
			TestTrue(TEXT("Last reserve unit partially fills magazine"), FinishTestReload(*Reloadable));
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Reloadable->QueryResourceInfo({}, Info));
			TestEqual(TEXT("One unit loaded"), Info.CurrentAmount, 1.0f);
			TestEqual(TEXT("Reload used partial API"), Provider->PartialCalls, 1);
		});

		It("keeps the real spread provider through the final shot before automatic removal", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag Reserve{ EquipmentTags::RemoveReason_ReturnedToInventory.GetTag() };
			for (const bool bDirect : { false, true })
			{
				auto* Provider{ NewObject<UTestEquipmentResourceProvider>(GetTransientPackage()) };
				Provider->Balances.Add(Reserve, 1.0f);
				auto* Manager{ CreateTestManager(Registry, Slot, Provider) };
				auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
				Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_InvalidSlot;
				auto& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
				Pool.StorageMode = bDirect ? EEquipmentResourceStorageMode::DirectFromProvider : EEquipmentResourceStorageMode::PerItem;
				Pool.ReserveResourceTag = Reserve;
				Pool.MaxCapacity = 1.0f;
				Pool.InitialAmount = 1.0f;

				Pool.DepletionPolicy = EEquipmentResourceDepletionPolicy::RemoveItemWhenEmpty;
				Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();
				auto* Item{ Manager->AddEquipment({ Def, Slot, true }) };
				Manager->CompleteTransitionForTest(Slot);
				if (!TestNotNull(TEXT("Consumable slotted"), Item))
				{
					return;
				}
				int32 SequenceAtNotification{ INDEX_NONE };
				const auto Listener{ Item->OnResourceStateChanged.AddLambda([&](UEquipmentInstance& Source, int32)
				{
					SequenceAtNotification = Source.GetShotState().Sequence;
				}) };
				const bool bFired{ Item->RunWithDeferredResourceNotifications([&]()
				{
					if (!Item->CommitConsumeResource({}))
					{
						return false;
					}
					TestFalse(TEXT("Debit immediately visible"), Item->CanConsumeResource({}));
					TestTrue(TEXT("Slot retained until shot"), Manager->GetSlotInstance(Slot) == Item);
					Item->NotifyShotFired();
					return true;
				}) };
				TestTrue(TEXT("Paid final shot"), bFired);
				TestEqual(TEXT("Spread advanced before notifications"), SequenceAtNotification, 1);
				TestNull(TEXT("Empty item removed after shot"), Manager->GetSlotInstance(Slot));
				Item->OnResourceStateChanged.Remove(Listener);
			}
		});

		It("removes depleted consumables with RemoveItemWhenEmpty", [this]()
		{
			FResourceFixture F;
			F.Pool.MaxCapacity = F.Pool.InitialAmount = 2.0f;
			F.Pool.RefillMode = EEquipmentResourceRefillMode::None;
			F.Pool.DepletionPolicy = EEquipmentResourceDepletionPolicy::RemoveItemWhenEmpty;
			auto* Inst{ F.Add() };
			if (!TestNotNull(TEXT("Consumable slotted"), Inst))
			{
				return;
			}

			TestTrue(TEXT("Use 1 succeeds"), Inst->CommitConsumeResource(FGameplayTag()));
			TestNotNull(TEXT("Still slotted with 1 left"), F.Manager->GetSlotInstance(F.Slot));

			TestTrue(TEXT("Use 2 depletes consumable"), Inst->CommitConsumeResource(FGameplayTag()));
			TestNull(TEXT("Depleted consumable automatically removed"), F.Manager->GetSlotInstance(F.Slot));
		});

		It("rechecks item identity and remaining balance after depletion callbacks for both storage modes", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag Reserve{ EquipmentTags::RemoveReason_ReturnedToInventory.GetTag() };
			const FGameplayTag Empty{ EquipmentTags::RemoveReason_Consumed.GetTag() };
			for (const bool bDirect : { false, true })
			{
				for (const bool bReplace : { false, true })
				{
					auto* Provider{ NewObject<UTestEquipmentResourceProvider>(GetTransientPackage()) };
					Provider->Balances.Add(Reserve, 1.0f);
					auto* Manager{ CreateTestManager(Registry, Slot, Provider) };
					auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
					auto Component{ TInstancedStruct<FEquipmentComponent>::Make<FEquipmentComponent_Resource>() };
					auto& Resource{ Component.GetMutable<FEquipmentComponent_Resource>() };
					Resource.StorageMode = bDirect ? EEquipmentResourceStorageMode::DirectFromProvider : EEquipmentResourceStorageMode::PerItem;
					Resource.RefillMode = bDirect ? EEquipmentResourceRefillMode::None : EEquipmentResourceRefillMode::ManualReload;
					Resource.ReserveResourceTag = bDirect ? Reserve : FGameplayTag{};
					Resource.DepletionPolicy = EEquipmentResourceDepletionPolicy::RemoveItemWhenEmpty;
					Resource.MaxCapacity = 1.0f;
					Resource.InitialAmount = 1.0f;

					Resource.EmptyEventTag = Empty;
					Def->Components.Add(MoveTemp(Component));
					auto* Item{ Manager->AddEquipment({ Def, Slot, false }) };
					if (!TestNotNull(TEXT("Original consumable"), Item))
					{
						return;
					}
					UEquipmentInstance* Expected{ Item };
					int32 EmptyEvents{};
					const auto Handle{ Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance& Source, const FEquipmentEvent& Event)
					{
						if (Event.EventTag != Empty)
						{
							return;
						}
						++EmptyEvents;
						if (bReplace)
						{
							Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced);
							Expected = Manager->AddEquipment({ Def, Slot, false });
						}
						else if (bDirect)
						{
							Provider->Balances.Add(Reserve, 1.0f);
						}
						else
						{
							TestTrue(TEXT("Refill during callback"), FinishTestReload(Source));
						}
					}) };
					TestTrue(TEXT("Final use committed"), Item->CommitConsumeResource({}));
					Item->OnEquipmentEventNative.Remove(Handle);
					TestEqual(TEXT("One empty callback"), EmptyEvents, 1);
					TestTrue(TEXT("Intended item survives"), Expected && Manager->GetSlotInstance(Slot) == Expected);
					if (!bReplace)
					{
						TestTrue(TEXT("Refill is usable"), Item->CommitConsumeResource({}));
						TestNull(TEXT("Uninterrupted depletion still removes"), Manager->GetSlotInstance(Slot));
					}
				}
			}
		});

		It("clears pending consumption on controller change without a new resource revision", [this]()
		{
			auto* PredDef{ NewObject<UEquipmentDefinition>() };
			auto& Pool{ PredDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Pool.MaxCapacity = Pool.InitialAmount = 2.0f;

			UEquipmentInstance* ClientInst = NewObject<UEquipmentInstance>(GetTransientPackage());
			ClientInst->InitializeFromDefinition(*PredDef);
			FComponentState_Resource* ClientRep = FEquipmentTestAccess::Replicated(*ClientInst, 0).GetPtr<FComponentState_Resource>();
			FComponentLocalState_Resource* ClientLocal = FEquipmentTestAccess::Local(*ClientInst, 0).GetPtr<FComponentLocalState_Resource>();
			ClientRep->AnchorAmount = 2.0f;
			ClientRep->bInitialized = true;
			ClientRep->Revision = 1;
			ClientRep->ConsumeSequence = 1;

			ClientLocal->ResetPredictions(ClientRep);
			ClientLocal->PendingPredictions.Add({ 1, { 17, 2 }, 1.0f, 0.0 });
			ClientLocal->NextPredictionId = 1;

			int32 ResourceNotifyCount{ 0 };
			const FDelegateHandle NotifyHandle{ ClientInst->OnResourceStateChanged.AddLambda([&ResourceNotifyCount](UEquipmentInstance&, int32)
			{
				++ResourceNotifyCount;
			}) };

			FEquipmentGlobalContext Context{ *ClientInst };
			Context.ComponentIndex = 0;
			FEquipmentTestAccess::Bind(Context, 0);
			GetDefault<UEquipmentGlobalSystem_Resource>()->OnOwnerControllerChanged(Context, PredDef->GetComponentAt(0));
			TestFalse(TEXT("Controller change discards predicted consumption"), ClientLocal->HasPendingPredictions());
			TestEqual(TEXT("Controller change notifies resource listeners"), ResourceNotifyCount, 1);
			TestEqual(TEXT("Authoritative amount preserved"), ClientRep->AnchorAmount, 2.0f);
			ClientInst->OnResourceStateChanged.Remove(NotifyHandle);

			ClientRep->AnchorAmount = 1.0f;
			ClientRep->Revision = 2;
			ClientRep->ConsumeSequence = 2;
			float OutAmt = 0.0f;
			bool bOutOverheated = false;
			UEquipmentGlobalSystem_Resource::EvaluateLazyRegen(Pool, *ClientRep, 0.0, OutAmt, bOutOverheated);
			TestTrue(TEXT("Evaluated anchor amount = 1.0"), FMath::IsNearlyEqual(OutAmt, 1.0f, 1e-4f));
		});

		It("keeps A rejectable after B is confirmed and ignores a late acknowledgement after expiry", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			const FEquipmentResourceOperation A{ 101, 1 };
			const FEquipmentResourceOperation B{ 102, 1 };
			int32 IdA{}, IdB{};
			TestTrue(TEXT("Predict A"), Peers.Client->CommitConsumeResourcePredicted({}, IdA, 3.0f, A));
			TestTrue(TEXT("Predict B"), Peers.Client->CommitConsumeResourcePredicted({}, IdB, 1.0f, B));
			TestTrue(TEXT("Only B accepted"), Peers.Commit(B));
			TestFalse(TEXT("Duplicate B cannot debit twice"), Peers.Commit(B));
			Peers.Deliver();
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Only A's cost remains pending"), Info.CurrentAmount, 26.0f);
			TestFalse(TEXT("B already confirmed"), Peers.Client->RejectPredictedConsumeResource({}, IdB));
			TestTrue(TEXT("Late rejection finds A"), Peers.Client->RejectPredictedConsumeResource({}, IdA));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("No double debit"), Info.CurrentAmount, 29.0f);
			TestFalse(TEXT("No pending operation"), Info.bHasPendingPrediction);

			const FEquipmentResourceOperation Late{ 103, 1 };
			const FEquipmentResourceOperation Next{ 103, 2 };
			TestTrue(TEXT("Predict delayed shot"), Peers.Client->CommitConsumeResourcePredicted({}, IdA, 1.0f, Late));
			Peers.Owner->SetWorldTimeOverrideForTest(10.6);
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestFalse(TEXT("Delayed prediction expired"), Info.bHasPendingPrediction);
			TestTrue(TEXT("Predict next shot"), Peers.Client->CommitConsumeResourcePredicted({}, IdB, 1.0f, Next));
			TestTrue(TEXT("Late server commit"), Peers.Commit(Late));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Next shot still applied over corrected balance"), Info.CurrentAmount, 27.0f);
			TestTrue(TEXT("Next remains independently rejectable"), Peers.Client->RejectPredictedConsumeResource({}, IdB));
		});

		It("keeps anonymous partial confirmations separate from keyed operations and late rejections", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			int32 First{}, Second{}, Keyed{};
			TestTrue(TEXT("Anonymous A"), Peers.Client->CommitConsumeResourcePredicted({}, First));
			TestTrue(TEXT("Anonymous B"), Peers.Client->CommitConsumeResourcePredicted({}, Second));
			TestTrue(TEXT("Keyed shot"), Peers.Client->CommitConsumeResourcePredicted({}, Keyed, 2.0f, { 13, 1 }));
			TestTrue(TEXT("Anonymous debit"), Peers.Server->CommitConsumeResource({}));
			Peers.Deliver();
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("One anonymous cost and keyed cost remain"), Info.CurrentAmount, 26.0f);
			TestTrue(TEXT("Late rejection still finds A"), Peers.Client->RejectPredictedConsumeResource({}, First));
			TestFalse(TEXT("Anonymous B now settled"), Peers.Client->RejectPredictedConsumeResource({}, Second));
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Keyed debit survives"), Info.CurrentAmount, 27.0f);
			TestTrue(TEXT("Keyed shot remains rejectable"), Peers.Client->RejectPredictedConsumeResource({}, Keyed));
		});

		It("settles rejected attempts and closed activations even when no debit replicates", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			int32 Id{};
			for (const FEquipmentResourceOperation Shot : { FEquipmentResourceOperation{ 31, 1 }, FEquipmentResourceOperation{ 31, 2 }, FEquipmentResourceOperation{ 32, 1 } })
			{
				TestTrue(TEXT("Predict shot"), Peers.Client->CommitConsumeResourcePredicted({}, Id, 1.0f, Shot));
			}
			Peers.Server->ResolveResourceOperation({}, { 31, 2 });
			Peers.Deliver();
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Only the rejected shot was refunded"), Info.CurrentAmount, 28.0f);
			Peers.Server->ResolveResourceOperation({}, { 31, 0 });
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Closing one activation preserves the other"), Info.CurrentAmount, 29.0f);
			TestTrue(TEXT("Other activation still pending"), Peers.Client->RejectPredictedConsumeResource({}, Id));
			TestEqual(TEXT("No debit revision"), Peers.ServerState->Revision, 0);
			TestEqual(TEXT("No paid shots"), Peers.ServerState->ConsumeSequence, 0);
		});

		It("compacts consecutive fire decisions without confirming a missing attempt", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			int32 Id{};
			TestTrue(TEXT("Predict missing shot"), Peers.Client->CommitConsumeResourcePredicted({}, Id, 1.0f, { 71, 2 }));
			TestTrue(TEXT("Commit first shot"), Peers.Commit({ 71, 1 }));
			for (int32 Attempt{ 3 }; Attempt <= 42; ++Attempt)
			{
				Peers.Server->ResolveResourceOperation({}, { 71, Attempt });
			}
			TestEqual(TEXT("Two contiguous ranges"), Peers.ServerState->ResolvedOperations.Num(), 2);
			Peers.Deliver();
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Attempt two remains pending"), Info.CurrentAmount, 28.0f);
			TestTrue(TEXT("Unresolved gap"), Info.bHasPendingPrediction);
			Peers.Server->ResolveResourceOperation({}, { 71, 0 });
			Peers.Deliver();
			TestEqual(TEXT("Closure supersedes both ranges"), Peers.ClientState->ResolvedOperations.Num(), 1);
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestEqual(TEXT("Only the first shot cost ammo"), Info.CurrentAmount, 29.0f);
			TestFalse(TEXT("Activation settled"), Info.bHasPendingPrediction);
		});

		It("interleaves free attempts without confirming paid shots or resetting regeneration", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			int32 PaidId{}, FreeId{};
			const FEquipmentResourceOperation Paid{ 13, 1 };
			const FEquipmentResourceOperation Free{ 13, 2 };
			const double InitialTime{ Peers.ServerState->AnchorServerTime };
			Peers.Authority->SetWorldTimeOverrideForTest(10.2);
			TestTrue(TEXT("Paid prediction"), Peers.Client->CommitConsumeResourcePredicted({}, PaidId, 1.0f, Paid));
			TestTrue(TEXT("Free prediction"), Peers.Client->CommitConsumeResourcePredicted({}, FreeId, 0.0f, Free));
			TestEqual(TEXT("No prediction allocated for free shot"), FreeId, 0);
			TestTrue(TEXT("Free commit"), Peers.Commit(Free, 0.0f));
			Peers.Deliver();
			TestEqual(TEXT("Free shot leaves time unchanged"), Peers.ServerState->AnchorServerTime, InitialTime);
			TestEqual(TEXT("Free shot leaves revision unchanged"), Peers.ServerState->Revision, 0);
			TestEqual(TEXT("Free shot leaves sequence unchanged"), Peers.ServerState->ConsumeSequence, 0);
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestTrue(TEXT("Paid shot still pending"), Info.bHasPendingPrediction);
			TestEqual(TEXT("Paid prediction remains visible"), Info.CurrentAmount, 29.0f);
			TestTrue(TEXT("Paid commit"), Peers.Commit(Paid));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Peers.Client->QueryResourceInfo({}, Info));
			TestFalse(TEXT("Paid shot settled"), Info.bHasPendingPrediction);
			TestEqual(TEXT("Exactly one debit"), Info.CurrentAmount, 29.0f);
		});

		It("reconciles per-operation predictions across rapid fire, partial acks, coalesced acks, rejections, and timeout expiration", [this]()
		{
			FResourcePeers Peers;
			if (!TestTrue(TEXT("Paired resource instances"), Peers.Initialize()))
			{
				return;
			}
			UEquipmentInstance* Inst{ Peers.Client };
			UEquipmentManagerComponent* Manager{ Peers.Owner };

			// Predict 3 rapid shots: 30 -> 27
			int32 Pred1{ 0 }, Pred2{ 0 }, Pred3{ 0 };
			TestTrue(TEXT("Predict shot 1"), Inst->CommitConsumeResourcePredicted({}, Pred1, 1.0f, { 11, 1 }));
			TestTrue(TEXT("Predict shot 2"), Inst->CommitConsumeResourcePredicted({}, Pred2, 1.0f, { 11, 2 }));
			TestTrue(TEXT("Predict shot 3"), Inst->CommitConsumeResourcePredicted({}, Pred3, 1.0f, { 11, 3 }));
			TestTrue(TEXT("Unique positive PredictionIds"), Pred1 > 0 && Pred2 > Pred1 && Pred3 > Pred2);

			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Query after 3 predictions"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Effective = 27"), FMath::IsNearlyEqual(Info.CurrentAmount, 27.0f, 1e-4f));
			TestTrue(TEXT("bHasPendingPrediction = true"), Info.bHasPendingPrediction);

			// Server confirms shot 1 only (29, Rev=1, Seq=1) -> effective stays 27 (2 unconfirmed shots left)
			TestTrue(TEXT("Commit 11/1"), Peers.Commit({ 11, 1 }));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("After shot 1 ack effective stays 27"), FMath::IsNearlyEqual(Info.CurrentAmount, 27.0f, 1e-4f));
			TestTrue(TEXT("Still has pending predictions"), Info.bHasPendingPrediction);

			// Predict 2 more shots (27 -> 25)
			int32 Pred4{ 0 }, Pred5{ 0 };
			TestTrue(TEXT("Predict shot 4"), Inst->CommitConsumeResourcePredicted({}, Pred4, 1.0f, { 11, 4 }));
			TestTrue(TEXT("Predict shot 5"), Inst->CommitConsumeResourcePredicted({}, Pred5, 1.0f, { 11, 5 }));
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Effective = 25"), FMath::IsNearlyEqual(Info.CurrentAmount, 25.0f, 1e-4f));

			// Coalesced server confirmation for shots 2 & 3 (27, Rev=3, Seq=3) -> effective stays 25
			TestTrue(TEXT("Commit 11/2"), Peers.Commit({ 11, 2 }));
			TestTrue(TEXT("Commit 11/3"), Peers.Commit({ 11, 3 }));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("After coalesced ack 2&3 effective stays 25"), FMath::IsNearlyEqual(Info.CurrentAmount, 25.0f, 1e-4f));
			TestTrue(TEXT("Shots 4&5 still pending"), Info.bHasPendingPrediction);

			// Coalesced confirmation for shots 4 & 5 (25, Rev=5, Seq=5) -> settles cleanly
			TestTrue(TEXT("Commit 11/4"), Peers.Commit({ 11, 4 }));
			TestTrue(TEXT("Commit 11/5"), Peers.Commit({ 11, 5 }));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Settled at 25"), FMath::IsNearlyEqual(Info.CurrentAmount, 25.0f, 1e-4f));
			TestFalse(TEXT("No pending predictions remain"), Info.bHasPendingPrediction);

			// Explicit rejection recovery: predict 3 shots (25 -> 22), reject 1st -> 23, confirm remaining 2 -> stays 23
			int32 Rej1{ 0 }, Rej2{ 0 }, Rej3{ 0 };
			TestTrue(TEXT("Predict rej shot 1"), Inst->CommitConsumeResourcePredicted({}, Rej1, 1.0f, { 12, 1 }));
			TestTrue(TEXT("Predict rej shot 2"), Inst->CommitConsumeResourcePredicted({}, Rej2, 1.0f, { 12, 2 }));
			TestTrue(TEXT("Predict rej shot 3"), Inst->CommitConsumeResourcePredicted({}, Rej3, 1.0f, { 12, 3 }));
			TestTrue(TEXT("Reject first shot succeeds"), Inst->RejectPredictedConsumeResource(FGameplayTag(), Rej1));
			TestFalse(TEXT("Duplicate reject ignored"), Inst->RejectPredictedConsumeResource(FGameplayTag(), Rej1));
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Rejection immediately restores 23"), FMath::IsNearlyEqual(Info.CurrentAmount, 23.0f, 1e-4f));

			TestTrue(TEXT("Commit 12/2"), Peers.Commit({ 12, 2 }));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("After shot 2 ack effective stays 23"), FMath::IsNearlyEqual(Info.CurrentAmount, 23.0f, 1e-4f));

			TestTrue(TEXT("Commit 12/3"), Peers.Commit({ 12, 3 }));
			Peers.Deliver();
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("After shot 3 ack settled at 23"), FMath::IsNearlyEqual(Info.CurrentAmount, 23.0f, 1e-4f));
			TestFalse(TEXT("Pending cleared after acks"), Info.bHasPendingPrediction);

			// Silent rejection timeout expiration: predict 2 shots with unchanged server revision -> expires at 0.5s
			Manager->SetWorldTimeOverrideForTest(20.0);
			int32 Exp1{ 0 }, Exp2{ 0 };
			TestTrue(TEXT("Predict expiring shot 1"), Inst->CommitConsumeResourcePredicted({}, Exp1, 1.0f, { 13, 1 }));
			TestTrue(TEXT("Predict expiring shot 2"), Inst->CommitConsumeResourcePredicted({}, Exp2, 1.0f, { 13, 2 }));

			Manager->SetWorldTimeOverrideForTest(20.4);
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("Before timeout effective = 21"), FMath::IsNearlyEqual(Info.CurrentAmount, 21.0f, 1e-4f));
			TestTrue(TEXT("Before timeout bHasPendingPrediction = true"), Info.bHasPendingPrediction);

			Manager->SetWorldTimeOverrideForTest(20.6);
			TestTrue(TEXT("Resource pool resolves"), Inst->QueryResourceInfo(FGameplayTag(), Info));
			TestTrue(TEXT("After timeout effective recovers to 23"), FMath::IsNearlyEqual(Info.CurrentAmount, 23.0f, 1e-4f));
			TestFalse(TEXT("After timeout bHasPendingPrediction = false"), Info.bHasPendingPrediction);
			TestTrue(TEXT("Balance check ignores expired entries"), Inst->CanConsumeResource({}, 23.0f));
			TestEqual(TEXT("Read-only queries leave reconciliation to updates"),
				Inst->GetLocalStateView(0).Get<FComponentLocalState_Resource>().PendingPredictions.Num(), 2);
			TestTrue(TEXT("Explicit mutation prunes expired entries"), Inst->CommitConsumeResource({}));
			TestEqual(TEXT("Only new debit pending"), Inst->GetLocalStateView(0).Get<FComponentLocalState_Resource>().PendingPredictions.Num(), 1);
		});

#if WITH_EDITOR
		It("rejects malformed paths on either side of the empty condition", [this]()
		{
			FReloadFixture F;
			const auto Invalid{ [&]()
			{
				FDataValidationContext Validation;
				F.Pool.ValidateComponent(0, Validation);
				return Validation.GetNumErrors() > 0;
			} };
			TestTrue(TEXT("No stages"), Invalid());
			F.Rifle();
			TestFalse(TEXT("Valid rifle"), Invalid());
			auto& Stages{ F.Pool.ReloadStages };
			Stages[1].Condition = EEquipmentReloadStageCondition::OnlyWhenEmpty;
			TestTrue(TEXT("Missing tactical transfer"), Invalid());
			Stages[1].Condition = EEquipmentReloadStageCondition::OnlyWhenNotEmpty;
			TestTrue(TEXT("Missing empty transfer"), Invalid());
			Stages[1].Condition = EEquipmentReloadStageCondition::Always;
			Stages[0].bLoopUntilFull = true;
			TestTrue(TEXT("Loop without inserts"), Invalid());
			Stages[0].bLoopUntilFull = false;
			Stages[0].ReferenceAnimLength = -1;
			TestTrue(TEXT("Invalid reference"), Invalid());
			Stages[0].ReferenceAnimLength = 0;
			Stages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
			F.Pool.bDiscardRemainingOnReload = true;
			TestTrue(TEXT("Discard after a paid insert"), Invalid());
			F.Pool.bDiscardRemainingOnReload = false;
			Stages[0].StageTag = Stages[2].StageTag;
			TestTrue(TEXT("Repeated stable ID"), Invalid());
		});

		It("validates duplicate persistence keys and respects explicit resource IDs", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
			Def->AllowedSlotTags.AddTag(EquipmentTags::RemoveReason_Dropped.GetTag());
			Def->WieldingRule.bWieldable = false;
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>();
			auto& Second{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			FDataValidationContext Duplicate;
			TestTrue(TEXT("Definition reports Invalid"), Def->IsDataValid(Duplicate) == EDataValidationResult::Invalid);
			TestEqual(TEXT("Both ambiguous components flagged"), Duplicate.GetNumErrors(), 2);
			Second.ResourceIdTag = EquipmentTags::RemoveReason_Consumed.GetTag();
			FDataValidationContext Tagged;
			TestTrue(TEXT("Definition reports Valid"), Def->IsDataValid(Tagged) == EDataValidationResult::Valid);
			TestEqual(TEXT("Tagged pool coexists with a default pool"), Tagged.GetNumErrors(), 0);
			Second.ComponentId = FName(TEXT("StableBattery"));
			TestEqual(TEXT("Explicit key overrides gameplay tag"), Def->GetComponentPersistenceId(1), Second.ComponentId);
		});

		It("validates duplicate resource IDs separately from save keys and checks manual reload support", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			const FGameplayTag Tag{ EquipmentTags::Action_Reload.GetTag() };
			const auto ReloadErrors = [Def](FGameplayTag Pool)
			{
				FDataValidationContext Context;
				Def->ValidateResourceBinding(Context, TEXT("Reload"), Pool, true);
				return Context.GetNumErrors();
			};
			TestEqual(TEXT("Default reload requires a primary pool"), ReloadErrors({}), 1u);
			auto& First{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			First.ResourceIdTag = Tag;
			First.ComponentId = TEXT("Primary");
			First.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			TestEqual(TEXT("Direct pool cannot reload"), ReloadErrors(Tag), 1u);
			First.StorageMode = EEquipmentResourceStorageMode::PerItem;
			First.RefillMode = EEquipmentResourceRefillMode::PassiveRegen;
			TestEqual(TEXT("Passive primary cannot reload"), ReloadErrors({}), 1u);
			First.RefillMode = EEquipmentResourceRefillMode::ManualAndPassive;
			TestEqual(TEXT("Mixed refill accepts reload"), ReloadErrors(Tag), 0u);
			auto& Second{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Second.ResourceIdTag = Tag;
			Second.ComponentId = TEXT("Secondary");
			FDataValidationContext Duplicates;
			Def->ValidateComponentAt(1, Duplicates);
			TestEqual(TEXT("Distinct save keys cannot disambiguate resource IDs"), Duplicates.GetNumErrors(), 1u);
			Def->ValidateResourceBinding(Duplicates, TEXT("Fire"), Tag);
			TestEqual(TEXT("Ambiguous reference also diagnosed at consumer"), Duplicates.GetNumErrors(), 2u);
		});

		It("flags invalid resource configs in ValidateComponent", [this]()
		{
			const auto Errors = [](const FEquipmentComponent_Resource& Pool)
			{
				FDataValidationContext Context;
				Pool.ValidateComponent(0, Context);
				return Context.GetNumErrors();
			};
			TestEqual(TEXT("Default config valid"), Errors(FEquipmentComponent_Resource{}), 0);

			FResourceFixture Chambers;
			Chambers.ConfigureDoubleBarrel();
			TestEqual(TEXT("Direct chamber inserts valid"), Errors(Chambers.Pool), 0);
			Chambers.Pool.bEnableChamber = false;
			TestTrue(TEXT("Zero capacity needs chambers"), Errors(Chambers.Pool) > 0);
			Chambers.Pool.bEnableChamber = true;
			Chambers.Pool.ChamberCapacity = 33;
			TestTrue(TEXT("Mask overflow flagged"), Errors(Chambers.Pool) > 0);
			Chambers.Pool.ChamberCapacity = 2;
			Chambers.Pool.InitialAmount = 1.5f;
			TestTrue(TEXT("Fractional rounds flagged"), Errors(Chambers.Pool) > 0);
			Chambers.Pool.InitialAmount = 2;
			Chambers.Pool.MaxCapacity = 10;
			Chambers.Pool.RefillMode = EEquipmentResourceRefillMode::ManualAndPassive;
			Chambers.Pool.RegenRatePerSecond = 1;
			TestTrue(TEXT("Passive refill with chambers flagged"), Errors(Chambers.Pool) > 0);
			Chambers.Pool.RefillMode = EEquipmentResourceRefillMode::ManualReload;
			Chambers.Pool.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			Chambers.Pool.bInfiniteReserve = true;
			TestTrue(TEXT("Direct provider with chambers flagged"), Errors(Chambers.Pool) > 0);

			FEquipmentComponent_Resource BadReload;
			BadReload.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
			BadReload.bDiscardRemainingOnReload = true;
			TestEqual(TEXT("Single-unit discard flagged"), Errors(BadReload), 1);

			FEquipmentComponent_Resource BadRes;
			BadRes.StorageMode = EEquipmentResourceStorageMode::PerItem;
			BadRes.MaxCapacity = 10.0f;
			BadRes.InitialAmount = 20.0f;
			TestTrue(TEXT("InitialAmount > MaxCapacity flagged"), Errors(BadRes) >= 1);

			FEquipmentComponent_Resource BadDirect;
			BadDirect.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			BadDirect.ReserveResourceTag = FGameplayTag();
			BadDirect.bInfiniteReserve = false;
			TestTrue(TEXT("DirectFromProvider without tag/infinite flagged"), Errors(BadDirect) >= 1);
		});
#endif
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
