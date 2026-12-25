#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Blueprint/UserWidget.h"
#include "Components/EquipmentComponent_HUD.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/PanelWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "Tests/EquipmentTestManager.h"
#include "Tests/EquipmentTestWorld.h"
#include "EquipmentUITestTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HUD/EquipmentHUDSlotWidget.h"
#include "HUD/EquipmentHUDTypes.h"
#include "HUD/EquipmentReticleLayout.h"
#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "HUD/EquipmentReticleWidget.h"
#include "Layout/Geometry.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/Casts.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "ViewModels/EquipmentHUDViewModel.h"
#include "Widgets/SWidget.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

BEGIN_DEFINE_SPEC(
	FCommonEquipmentUISpec,
	"Equipment.Common.UI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	static UEquipmentDefinition* MakeWeaponUIDef(
		const FGameplayTag SlotTag,
		const FGameplayTag PointTag,
		const FString& DisplayName,
		const float InitialAmmo,
		const float MaxAmmo,
		const EEquipmentResourceRefillMode RefillMode)
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
		Def->AllowedSlotTags.AddTag(SlotTag);
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointTag;

		auto& Meta{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Metadata>() };
		Meta.DisplayName = FText::FromString(DisplayName);
		Meta.Description = FText::FromString(DisplayName + TEXT(" description"));
		Meta.Manufacturer = FText::FromString(TEXT("Kestrel Armory"));
		Meta.MetadataTags.AddTag(EquipmentTags::Action_CycleTriggerMode.GetTag());

		auto& Resource{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
		Resource.StorageMode = EEquipmentResourceStorageMode::PerItem;
		Resource.InitialAmount = InitialAmmo;
		Resource.MaxCapacity = MaxAmmo;
		Resource.RefillMode = RefillMode;
		Resource.RegenRatePerSecond = 20.0f;
		Resource.RegenDelaySeconds = 1.0f;
		Resource.bOverheatWhenDepleted = RefillMode == EEquipmentResourceRefillMode::PassiveRegen;

		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>().DisplayName = FText::FromString(TEXT("Instant"));
		return Def;
	}

END_DEFINE_SPEC(FCommonEquipmentUISpec)

void FCommonEquipmentUISpec::Define()
{
	Describe("UEquipmentHUDViewModel & FEquipmentComponent_HUD", [this]()
	{
		It("refreshes idle shared reserve displays for pickup, reload, direct use, replication and provider replacement", [this]()
		{
			const FGameplayTag A{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag B{ EquipmentTags::RemoveReason_Consumed.GetTag() };
			const FGameplayTag Pool{ EquipmentTags::Action_Reload.GetTag() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ A, B }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			auto* Provider{ NewObject<UTestEquipmentHUDReserve>() };
			Manager->SetResourceProvider(Provider);
			auto* Magazine{ MakeWeaponUIDef(A, A, TEXT("Magazine"), 0, 3, EEquipmentResourceRefillMode::ManualReload) };
			Magazine->Components[1].GetMutable<FEquipmentComponent_Resource>().ReserveResourceTag = Pool;
			auto* Direct{ MakeWeaponUIDef(B, B, TEXT("Direct"), 0, 3, EEquipmentResourceRefillMode::ManualReload) };
			auto& PoolData{ Direct->Components[1].GetMutable<FEquipmentComponent_Resource>() };
			PoolData.StorageMode = EEquipmentResourceStorageMode::DirectFromProvider;
			PoolData.ReserveResourceTag = Pool;
			auto* Gun{ Manager->AddEquipment({ Magazine, A, true }) };
			auto* Bow{ Manager->AddEquipment({ Direct, B, true }) };
			if (!TestNotNull(TEXT("Magazine"), Gun) || !TestNotNull(TEXT("Direct consumer"), Bow))
			{
				return;
			}
			auto* GunVM{ NewObject<UEquipmentHUDViewModel>() };
			auto* BowVM{ NewObject<UEquipmentHUDViewModel>() };
			Provider->BalanceReads = 0;
			GunVM->InitializeForEquipment(Gun);
			BowVM->InitializeForEquipment(Bow);
			TestEqual(TEXT("One provider read per view"), Provider->BalanceReads, 2);
			TestFalse(TEXT("No refresh polling"), GunVM->NeedsContinuousRefresh() || BowVM->NeedsContinuousRefresh());
			TestFalse(TEXT("Empty reserve"), GunVM->CanReload());
			Manager->NotifyReserveChanged(A);
			TestEqual(TEXT("Unrelated tag ignored"), Provider->BalanceReads, 2);
			TestEqual(TEXT("Pickup"), Manager->AddReserveResource(Pool, 5.0f), 5.0f);
			TestTrue(TEXT("Pickup enables reload"), GunVM->CanReload());
			TestEqual(TEXT("Direct amount updated"), BowVM->GetCurrentResourceInt(), 5);
			TestTrue(TEXT("Direct debit"), Bow->CommitConsumeResource({}, 1.f));
			TestEqual(TEXT("Sibling reserve debited"), GunVM->GetReserveResourceInt(), 4);
			FEquipmentReloadStepResult Reload;
			TestTrue(TEXT("Begin reload"), Gun->BeginReload({}, Gun->AllocateReloadRequest(0), Reload));
			Manager->SetWorldTimeOverrideForTest(Reload.Deadline);
			TestTrue(TEXT("Reload"), Gun->ProcessReloadSignal(Reload.Key, {}, Reload));
			TestEqual(TEXT("Shared reserve after reload"), BowVM->GetCurrentResourceInt(), 1);
			auto* Replacement{ NewObject<UTestEquipmentHUDReserve>() };
			Replacement->bInfinite = true;
			Manager->SetResourceProvider(Replacement);
			TestTrue(TEXT("Both see unlimited supply"), GunVM->HasInfiniteReserve() && BowVM->HasInfiniteReserve());
			TestFalse(TEXT("A direct unlimited supply is never empty"), BowVM->IsEmpty());
			TestEqual(TEXT("Infinite supply does not synthesize a balance"), BowVM->GetCurrentResourceInt(), 0);
			TestEqual(TEXT("Previous reserve amount cleared"), GunVM->GetReserveResourceInt(), 0);
			Manager->SetSimulatePredictingClientForTest(true);
			TestEqual(TEXT("No client pickup"), Manager->AddReserveResource(Pool, 9.0f), 0.0f);
			Replacement->bInfinite = false;
			Replacement->Balance = 8.0f;
			Manager->NotifyReserveChanged(Pool);
			TestEqual(TEXT("Provider replication refresh"), BowVM->GetCurrentResourceInt(), 8);
			GunVM->Deinitialize();
			Replacement->BalanceReads = 0;
			Manager->NotifyReserveChanged(Pool);
			TestEqual(TEXT("Only mounted view reads reserve"), Replacement->BalanceReads, 1);
			Manager->SetResourceProvider(nullptr);
			TestTrue(TEXT("Removed provider clears direct amount"), BowVM->IsEmpty());
			BowVM->Deinitialize();
			TestFalse(TEXT("All subscriptions removed"), Manager->OnReserveChangedNative.IsBound());
		});

		It("stops polling an elapsed AND and accepts the confirmed action after rebinding", [this]()
		{
			const auto Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ Slot }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			Manager->SetWorldTimeOverrideForTest(10.0);
			auto* Def{ MakeWeaponUIDef(Slot, Slot, TEXT("Interactive"), 1, 3, EEquipmentResourceRefillMode::ManualReload) };
			auto& Pool{ Def->Components[Def->FindComponentIndex<FEquipmentComponent_Resource>()].GetMutable<FEquipmentComponent_Resource>() };
			Pool.ReloadStages[0].CompletionMode = EEquipmentReloadStageCompletionMode::TimedAndInteraction;
			Pool.ReloadStages[0].InteractionTag = EquipmentTags::Interaction_Reload_SeatMagazine;
			auto& B{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>().Bindings.AddDefaulted_GetRef() };
			B.InteractionTag = B.EquipmentActionTag = EquipmentTags::Interaction_Reload_SeatMagazine;
			B.bAllowStowed = true;
			auto* Item{ Manager->AddEquipment({ Def, Slot, true }) };
			auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
			if (!TestNotNull(TEXT("Reload sibling"), Reload)) { return; }
			if (!TestTrue(TEXT("Begin"), Reload->StartNativeReload(Item, {}, false, true))) { return; }
			auto* VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Item);
			TestTrue(TEXT("Timer running"), VM->NeedsContinuousRefresh());
			Manager->SetWorldTimeOverrideForTest(13.0);
			Reload->RevalidateReloads();
			VM->InitializeForEquipment(Item);
			TestTrue(TEXT("Full time, still waiting"), VM->IsReloading() && VM->GetReloadStageProgress() == 1 && !VM->NeedsContinuousRefresh());
			FEquipmentResourceQuery Info;
			TestTrue(TEXT("Resource pool resolves"), Item->QueryResourceInfo({}, Info));
			TestTrue(TEXT("Submit"), Reload->RequestReloadInteraction(Item, {}, Info.ReloadEntry, Info.InteractionTag));
			TestFalse(TEXT("Clear wait"), VM->IsReloading());
			VM->Deinitialize();
		});

		It("isolates a named secondary reload and restores progress after a remount", [this]()
		{
			const auto Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const auto Secondary{ EquipmentTags::Action_Reload.GetTag() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ Slot }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			Manager->SetWorldTimeOverrideForTest(10.0);
			auto* Def{ MakeWeaponUIDef(Slot, Slot, TEXT("Dual"), 1, 3, EEquipmentResourceRefillMode::ManualReload) };
			auto& Pool{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Pool.ResourceIdTag = Secondary;
			Pool.InitialAmount = 2;
			Pool.ReloadInterruptPolicy = EEquipmentReloadInterruptPolicy::PreservePartialStageTime;
			auto* Item{ Manager->AddEquipment({ Def, Slot, true }) };
			if (!TestNotNull(TEXT("Two pools"), Item)) { return; }
			auto* VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Item);
			FEquipmentReloadStepResult Step;
			TestTrue(TEXT("Reload secondary"), Item->BeginReload(Secondary, Item->AllocateReloadRequest(0), Step));
			TestFalse(TEXT("Primary ignores secondary"), VM->IsReloading());
			Manager->SetWorldTimeOverrideForTest(11.0);
			VM->InitializeForEquipment(Item, Secondary);
			TestTrue(TEXT("Remount active"), VM->IsReloading() && VM->NeedsContinuousRefresh());
			TestEqual(TEXT("Halfway"), VM->GetReloadStageProgress(), 0.5f);
			Item->InterruptReload(Secondary, Step.Handle);
			TestTrue(TEXT("Paused without polling"), VM->HasSavedReloadProgress() && !VM->IsReloading() && !VM->NeedsContinuousRefresh());
			VM->Deinitialize();
		});

		It("switches display snapshots with the active module and clears missing fields", [this]()
		{
			const auto Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const auto Part{ EquipmentTags::AttachSlot_Underbarrel.GetTag() };
			auto* Pawn{ NewObject<ATestEquipmentReticlePawn>() };
			auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
			Manager->SetSlotConfigsForTest({ { Slot, {} } });
			auto* Rifle{ MakeWeaponUIDef(Slot, Slot, TEXT("Rifle"), 5, 10, EEquipmentResourceRefillMode::ManualReload) };
			Rifle->WieldingRule.EquipDuration = 0.f;
			auto& RifleHUD{ Rifle->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
			RifleHUD.ReticleStyle.MinimumGap = 18.f;
			RifleHUD.HitConfirmMessage = EquipmentTags::Action_Reload;
			auto* Launcher{ NewObject<UEquipmentDefinition>() };
			Launcher->PartRole = EEquipmentPartRole::IndependentSubEquipment;
			auto& LauncherHUD{ Launcher->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
			LauncherHUD.ReticleStyle.MinimumGap = 41.f;
			LauncherHUD.ReticleStyle.Visibility = EEquipmentReticleVisibility::OnlyWhenAiming;
			auto& Mount{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
			Mount.SlotTag = Part;
			Mount.DefaultPart = Launcher;
			Manager->RegisterDefinitionForTest(Rifle);
			Manager->RegisterDefinitionForTest(Launcher);
			auto* Root{ Manager->AddEquipment({ Rifle, Slot, true }) };
			if (!TestNotNull(TEXT("Root with launcher"), Root)) return;
			auto* VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Root);
			TestEqual(TEXT("Root style"), VM->GetReticleStyle().MinimumGap, 18.f);
			TestTrue(TEXT("Existing HUD with no idle widget"), VM->ShouldShowEquipmentReticle(false));
			TestFalse(TEXT("Automatic defers to the idle widget"), VM->ShouldShowEquipmentReticle(true));
			const auto FirstBinding{ Pawn->Listening };
			TestTrue(TEXT("Subscribes to selected channel"), FirstBinding.IsValid() && *FirstBinding.Pin() == RifleHUD.HitConfirmMessage);
			VM->RefreshAllFields();
			TestTrue(TEXT("Refreshing metadata keeps one listener"), FirstBinding.IsValid());
			TestEqual(TEXT("Root resource"), VM->GetCurrentResourceInt(), 5);
			TestTrue(TEXT("Activate launcher"), Manager->RequestSetActiveModule(Root, Part));
			TestFalse(TEXT("Old subscription released"), FirstBinding.IsValid());
			TestFalse(TEXT("Empty channel disables the listener"), Pawn->Listening.IsValid());
			TestEqual(TEXT("Launcher style on same widget"), VM->GetReticleStyle().MinimumGap, 41.f);
			TestFalse(TEXT("Aim-only module leaves an empty idle view"), VM->ShouldShowEquipmentReticle(false));
			TestFalse(TEXT("No inherited pool"), VM->HasResource());
			TestEqual(TEXT("No inherited mode"), VM->GetTriggerModeIndex(), INDEX_NONE);
			TestTrue(TEXT("No inherited metadata"), VM->GetDisplayName().IsEmpty());
			TestTrue(TEXT("Change inactive rifle"), Root->CommitConsumeResource({}, 1.f));
			TestEqual(TEXT("Inactive updates ignored"), VM->GetCurrentResourceInt(), 0);
			TestTrue(TEXT("Return to rifle"), Manager->RequestSetActiveModule(Root, FGameplayTag{}));
			TestEqual(TEXT("Rifle now shows its own current amount"), VM->GetCurrentResourceInt(), 4);
			TestEqual(TEXT("Restored style"), VM->GetReticleStyle().MinimumGap, 18.f);
			TestTrue(TEXT("Restored root visibility"), VM->ShouldShowEquipmentReticle(false));
			TestTrue(TEXT("Restores the root listener"), Pawn->Listening.IsValid());
			VM->Deinitialize();
			TestFalse(TEXT("Unmount releases the listener"), Pawn->Listening.IsValid());
			TestFalse(TEXT("Unmount clears pool"), VM->HasResource());
			TestTrue(TEXT("Unmount clears metadata"), VM->GetDisplayName().IsEmpty());
			TestEqual(TEXT("Unmount clears style"), VM->GetReticleStyle().MinimumGap, FEquipmentReticleStyle{}.MinimumGap);
		});

		It("swaps the player idle widget with the equipped reticle without remounting on aim", [this]()
		{
			if (!FSlateApplication::IsInitialized())
			{
				AddInfo(TEXT("HUD widget test requires Slate"));
				return;
			}
			auto* Registry{ UEquipmentGlobalSystemRegistry::Get() };
			UE::Equipment::Tests::FScopedTestWorld Fixture;
			if (!TestNotNull(TEXT("Registry"), Registry) || !TestNotNull(TEXT("World"), Fixture.World)) return;
			auto* Pawn{ Fixture.World->SpawnActor<ATestEquipmentReticlePawn>() };
			auto* Player{ Fixture.World->SpawnActor<APlayerController>() };
			if (!TestNotNull(TEXT("Pawn"), Pawn) || !TestNotNull(TEXT("Player"), Player)) return;
			auto* LocalPlayer{ NewObject<ULocalPlayer>(Registry->GetOuter()) };
			Player->SetPlayer(LocalPlayer);
			LocalPlayer->PlayerAdded(nullptr, LocalPlayer->GetPlatformUserId());
			ON_SCOPE_EXIT { LocalPlayer->PlayerRemoved(); };
			Player->Possess(Pawn);
			Player->SetViewTarget(Pawn);
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped };
			auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
			Manager->SetSlotConfigsForTest({ { Slot, {} } });
			Manager->RegisterComponent();
			Pawn->DispatchBeginPlay();
			Manager->ApplyLoadout();

			auto* HUD{ CreateWidget<UTestEquipmentHUDSlot>(Player) };
			if (!TestNotNull(TEXT("Local HUD"), HUD)) return;
			HUD->IdleReticleWidgetClass = UTestEquipmentHUDWidget::StaticClass();
			const auto SlateHUD{ HUD->TakeWidget() };
			const auto Tick{ [&]() { SlateHUD->Tick(FGeometry{}, 0., 0.016f); } };
			auto* Panel{ Cast<UPanelWidget>(HUD->GetRootWidget()) };
			if (!TestNotNull(TEXT("Panel"), Panel) || !TestEqual(TEXT("Unarmed idle"), Panel->GetChildrenCount(), 1)) return;
			auto* Idle{ Cast<UTestEquipmentHUDWidget>(Panel->GetChildAt(0)) };
			if (!TestNotNull(TEXT("Player's idle widget"), Idle)) return;
			TArray<UUserWidget*> Mounted;
			HUD->GetMountedWidgets(Mounted);
			TestTrue(TEXT("Idle is independent of equipment"), Mounted.IsEmpty() && Idle->IsVisible());

			const auto Equip{ [&](UClass* WidgetClass, EEquipmentReticleVisibility Mode)
			{
				auto* Def{ NewObject<UEquipmentDefinition>() };
				Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_InvalidSlot;
				Def->WieldingRule.EquipDuration = 0.f;
				auto& Settings{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
				Settings.ReticleWidgetClass = WidgetClass;
				Settings.ReticleStyle.Visibility = Mode;
				if (!TestNotNull(TEXT("Equipped"), Manager->AddEquipment({ Def, Slot, true }))) return false;
				HUD->GetMountedWidgets(Mounted);
				return TestEqual(TEXT("One equipment widget"), Mounted.Num(), 1);
			} };
			const auto Unequip{ [&]()
			{
				TestTrue(TEXT("Remove current weapon"), Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced));
				HUD->GetMountedWidgets(Mounted);
				TestTrue(TEXT("Unarmed restores the same idle widget"), Mounted.IsEmpty() && Idle->IsVisible()
					&& Panel->GetChildrenCount() == 1 && Panel->GetChildAt(0) == Idle);
			} };
			if (!Equip(UEquipmentReticleWidget::StaticClass(), EEquipmentReticleVisibility::Automatic)) return;
			auto* Weapon{ Mounted[0] };
			TestTrue(TEXT("At rest only idle is visible"), Idle->IsVisible() && !Weapon->IsVisible());
			Pawn->Feedback.bAiming = true;
			Tick();
			HUD->GetMountedWidgets(Mounted);
			TestTrue(TEXT("Aiming replaces idle in place"), !Idle->IsVisible() && Weapon->IsVisible()
				&& Mounted.Num() == 1 && Mounted[0] == Weapon);
			Pawn->Feedback.bAiming = false;
			Tick();
			TestTrue(TEXT("Release restores idle"), Idle->IsVisible() && !Weapon->IsVisible());
			Pawn->Feedback.HitMarkerOpacity = 1.f;
			Tick();
			TestTrue(TEXT("Native hit overlay during hip fire"), Idle->IsVisible() && Weapon->IsVisible());
			Pawn->Feedback.HitMarkerOpacity = 0.f;
			Tick();
			TestFalse(TEXT("Hit overlay expires"), Weapon->IsVisible());
			Pawn->Feedback.bAiming = true;
			Tick();
			Unequip();

			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			auto* Gun{ MakeWeaponUIDef(Slot, Slot, TEXT("Reload"), 0.f, 30.f, EEquipmentResourceRefillMode::ManualReload) };
			Gun->WieldingRule.EquipDuration = 0.f;
			auto& ReloadHUD{ Gun->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
			ReloadHUD.ReticleWidgetClass = UEquipmentReticleWidget::StaticClass();
			ReloadHUD.ReticleStyle.Visibility = EEquipmentReticleVisibility::OnlyWhenAiming;
			ReloadHUD.ReticleStyle.bShowReloadReticle = true;
			Pawn->Feedback.bAiming = false;
			auto* Item{ Manager->AddEquipment({ Gun, Slot, true }) };
			HUD->GetMountedWidgets(Mounted);
			if (!TestNotNull(TEXT("Reloadable weapon"), Item) || !TestEqual(TEXT("One reticle"), Mounted.Num(), 1)) return;
			FEquipmentReloadStepResult Step;
			if (!TestTrue(TEXT("Reload from hip"), Item->BeginReload({}, Item->AllocateReloadRequest(0), Step))) return;
			Tick();
			TestTrue(TEXT("Hip reload replaces idle"), Mounted[0]->IsVisible() && !Idle->IsVisible());
			Item->InterruptReload({}, Step.Handle);
			Tick();
			TestTrue(TEXT("Cancel restores idle"), !Mounted[0]->IsVisible() && Idle->IsVisible());
			Unequip();

			Pawn->Feedback.bAiming = true;
			if (!Equip(UTestEquipmentHUDWidget::StaticClass(), EEquipmentReticleVisibility::OnlyWhenAiming)) return;
			TestTrue(TEXT("Switch during aim selects the new widget"), !Idle->IsVisible() && Mounted[0]->IsVisible());
			auto* ClearHUD{ CreateWidget<UEquipmentHUDSlotWidget>(Player) };
			if (!TestNotNull(TEXT("HUD without an idle class"), ClearHUD)) return;
			const auto ClearSlate{ ClearHUD->TakeWidget() };
			TArray<UUserWidget*> ClearWidgets;
			ClearHUD->GetMountedWidgets(ClearWidgets);
			if (!TestEqual(TEXT("Only the equipment widget"), ClearWidgets.Num(), 1)) return;
			TestTrue(TEXT("Aim works without idle artwork"), ClearWidgets[0]->IsVisible());
			Pawn->Feedback.bAiming = false;
			Tick();
			ClearSlate->Tick(FGeometry{}, 0., 0.016f);
			TestFalse(TEXT("Aim-only leaves the view clear at rest"), ClearWidgets[0]->IsVisible());
			TestTrue(TEXT("Custom widget also yields to idle"), Idle->IsVisible() && !Mounted[0]->IsVisible());
			Pawn->Feedback.bAiming = true;
			Tick();
			TestTrue(TEXT("Custom widget returns on aim"), !Idle->IsVisible() && Mounted[0]->IsVisible());
			Unequip();
			Pawn->Feedback.bAiming = false;
			if (!Equip(UTestEquipmentHUDWidget::StaticClass(), EEquipmentReticleVisibility::AlwaysVisible)) return;
			TestTrue(TEXT("Always overrides idle"), !Idle->IsVisible() && Mounted[0]->IsVisible());
			Unequip();
			Pawn->Feedback.bAiming = true;
			if (!Equip(UTestEquipmentHUDWidget::StaticClass(), EEquipmentReticleVisibility::Hidden)) return;
			TestTrue(TEXT("Hidden leaves idle even during aim"), Idle->IsVisible() && !Mounted[0]->IsVisible());
			Unequip();

			auto* Bar{ CreateWidget<UTestEquipmentHUDSlot>(Player) };
			if (!TestNotNull(TEXT("Resource slot"), Bar)) return;
			Bar->WidgetRole = EEquipmentHUDWidgetRole::ResourceBar;
			Bar->IdleReticleWidgetClass = UTestEquipmentHUDWidget::StaticClass();
			const auto BarSlate{ Bar->TakeWidget() };
			BarSlate->Tick(FGeometry{}, 0., 0.016f);
			auto* BarPanel{ Cast<UPanelWidget>(Bar->GetRootWidget()) };
			TestTrue(TEXT("Resource slots ignore idle reticles"), BarPanel && !BarPanel->HasAnyChildren());
		});

		It("centers the arms and applies the prediction offset exactly once at any scale", [this]()
		{
			FEquipmentReticleStyle Style;
			const FVector2f Offset{ 11.0f, -6.0f };
			const FVector2f Full{ 1920.0f, 1200.0f };
			const FEquipmentReticleLayout Idle{ Style, Full, 0.0f, 0.0f, Offset, false };
			TestEqual(TEXT("Reference gap"), Idle.Gap, 34.0f);
			TestTrue(TEXT("Fallback dot"), Idle.Dot == Idle.Center);
			const FEquipmentReticleLayout Max{ Style, Full, 1.0f, 1.0f, Offset, true };
			TestEqual(TEXT("Full bloom plus pulse"), Max.Gap, 45.0f);
			TestTrue(TEXT("Arms stationary"), Max.Center == Idle.Center);
			const FEquipmentReticleLayout Half{ Style, Full * 0.5f, 1.0f, 0.0f, Offset, true };
			TestEqual(TEXT("Scaled gap"), Half.Gap, 21.5f);
			TestTrue(TEXT("Unscaled widget offset"), Half.Dot - Half.Center == Offset);
			Style.DotMode = EEquipmentReticleDotMode::FixedCenter;
			const FEquipmentReticleLayout Fixed{ Style, Full, 0.5f, 0.0f, Offset, true };
			TestTrue(TEXT("Center mode"), Fixed.bDrawDot && Fixed.Dot == Fixed.Center);
			Style.DotMode = EEquipmentReticleDotMode::Hidden;
			const FEquipmentReticleLayout Hidden{ Style, Full, 0.5f, 0.0f, Offset, true };
			TestFalse(TEXT("Hidden mode"), Hidden.bDrawDot);
		});

		It("gates the arms independently of target identification and hit confirmation", [this]()
		{
			using UE::Equipment::Reticle::EDot;
			FEquipmentReticleStyle Style;
			FEquipmentReticleFeedback Feedback;
			const auto Layout = [&](bool bBlocked = false)
			{
				return FEquipmentReticleLayout{ Style, { 1920.f, 1200.f }, 1.f, 1.f, { 0.f, 0.f }, false, Feedback, bBlocked };
			};
			TestEqual(TEXT("Dot matches the bar"), Style.CenterDotSize, Style.ArmThickness);
			TestTrue(TEXT("Existing items keep their arms"), Layout().bDrawArms);
			TestTrue(TEXT("No provider defaults to neutral"), Layout().DotState == EDot::Normal);
			Style.bArmsOnlyWhenAiming = true;
			Feedback.HitMarkerOpacity = 1.f;
			Feedback.Target = EEquipmentReticleTarget::Hostile;
			const FEquipmentReticleLayout HitOnly{ Style, { 1920.f, 1200.f }, 1.f, 1.f, { 64.f, 9.f }, true,
				Feedback, true, false };
			TestTrue(TEXT("Idle hit hides native and material aim marks"), !HitOnly.bDrawArms && !HitOnly.bDrawDot
				&& HitOnly.DotState == EDot::Hidden && HitOnly.Dot == HitOnly.Center);
			TestTrue(TEXT("Idle hit leaves arms hidden"), Layout().bDrawDot && !Layout().bDrawArms);
			TestTrue(TEXT("Hostile"), Layout().DotState == EDot::Hostile && Layout().DotTint == FLinearColor::Red);
			Feedback.bAiming = true;
			Feedback.Target = EEquipmentReticleTarget::Friendly;
			TestTrue(TEXT("ADS shows arms"), Layout().bDrawArms);
			TestTrue(TEXT("Friendly under the dot takes priority"), Layout(true).DotState == EDot::Friendly
				&& Layout(true).DotTint == FLinearColor::Green);
			Feedback = {};
			TestTrue(TEXT("Losing the target restores obstruction"), Layout(true).DotTint == Style.ObstructedTint);
			TestTrue(TEXT("Leaving ADS restores neutral dot only"), !Layout().bDrawArms && Layout().DotTint == Style.Tint);
			Style.DotMode = EEquipmentReticleDotMode::Hidden;
			TestTrue(TEXT("Explicitly hidden dot stays hidden"), Layout(true).DotState == EDot::Hidden);
		});

		It("keeps the split ring open at the axes and clears all aim marks on an idle hit", [this]()
		{
			using namespace UE::Equipment::Reticle;
			FEquipmentReticleStyle Style;
			TestTrue(TEXT("Ammo is opt-in"), Style.AmmoDisplay == EEquipmentReticleAmmoDisplay::None);
			Style.Shape = EEquipmentReticleShape::SplitRing;
			Style.AmmoDisplay = EEquipmentReticleAmmoDisplay::BottomDots;
			Style.bArmsOnlyWhenAiming = true;
			FEquipmentReticleFeedback Feedback;
			Feedback.bAiming = true;
			Feedback.Target = EEquipmentReticleTarget::Hostile;
			const FVector2f Size{ 960.f, 600.f };
			const FEquipmentReticleLayout Aim{ Style, Size, 0.f, 1.f, { 23.f, 6.f }, true, Feedback };
			TestTrue(TEXT("No arms, native dot or material dot"), Aim.bDrawRing && !Aim.bDrawArms && !Aim.bDrawDot
				&& Aim.DotState == EDot::Hidden && Aim.Dot == Aim.Center);
			TestTrue(TEXT("Ring receives targeting feedback"), Aim.DotTint == Style.TargetTint);
			TestEqual(TEXT("Radius includes pulse and HUD scale"), Aim.Gap, (Style.MinimumGap + Style.ShotPulseAmount) * .5f);
			for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
			{
				const auto Arc{ RingSegment(Aim.Gap, Quadrant) };
				const auto A{ Arc.Start.GetRotated(-90.f * Quadrant) };
				const auto B{ Arc.End.GetRotated(-90.f * Quadrant) };
				TestTrue(TEXT("Segment stays clear of both axes"), A.X > A.Y && A.Y > 0.f && B.Y > B.X && B.X > 0.f);
			}
			Feedback.bAiming = false;
			Feedback.HitMarkerOpacity = 1.f;
			const FEquipmentReticleLayout Idle{ Style, Size, 0.f, 0.f, {}, false, Feedback, false, false };
			TestTrue(TEXT("Hit only"), !Idle.bDrawRing && !Idle.bDrawDot && Idle.AmmoDisplay == EEquipmentReticleAmmoDisplay::None);
		});

		It("replaces either sight with clockwise reload progress and keeps aimed ammo visible", [this]()
		{
			using namespace UE::Equipment::Reticle;
			TestEqual(TEXT("Start at twelve"), ReloadSweep(0.f, 0), 0.f);
			TestEqual(TEXT("First quadrant complete"), ReloadSweep(.375f, 0), 90.f);
			TestEqual(TEXT("Second quadrant halfway"), ReloadSweep(.375f, 1), 45.f);
			TestEqual(TEXT("Third quadrant empty"), ReloadSweep(.375f, 2), 0.f);
			TestEqual(TEXT("Full circle"), ReloadSweep(1.f, 3), 90.f);
			FEquipmentReticleStyle Style;
			TestFalse(TEXT("Reload reticle is opt-in"), Style.bShowReloadReticle);
			Style.bShowReloadReticle = true;
			Style.AmmoDisplay = EEquipmentReticleAmmoDisplay::LowerRightArc;
			for (auto Shape : { EEquipmentReticleShape::Crosshair, EEquipmentReticleShape::SplitRing })
			{
				Style.Shape = Shape;
				const FEquipmentReticleLayout Aim{ Style, { 1920.f, 1200.f }, 1.f, 0.f, { 55.f, 5.f }, true, {}, false, true, true };
				TestTrue(TEXT("No sight or material dot while loading"), !Aim.bDrawArms && !Aim.bDrawRing && !Aim.bDrawDot
					&& Aim.DotState == EDot::Hidden && Aim.Dot == Aim.Center);
				TestTrue(TEXT("Aimed ammo remains visible"), Aim.AmmoDisplay == Style.AmmoDisplay);
				const FEquipmentReticleLayout Hip{ Style, { 1920.f, 1200.f }, 0.f, 0.f, {}, false, {}, false, false, true };
				TestTrue(TEXT("Hip reload leaves ammo hidden"), Hip.AmmoDisplay == EEquipmentReticleAmmoDisplay::None);
			}
		});

		It("drains the lower-right arc and restores one lower dot per shell reload", [this]()
		{
			using namespace UE::Equipment::Reticle;
			const auto Full{ AmmoFill(72.f, 1.f) };
			const auto Half{ AmmoFill(72.f, .5f) };
			TestTrue(TEXT("Full spans a quadrant"), Full.Start.Equals({ 72.f, 0.f }, .001f) && Full.End.Equals({ 0.f, 72.f }, .001f));
			TestTrue(TEXT("Half ends at the same base"), Half.End.Equals(Full.End) && Half.Start.Equals({ 50.912f, 50.912f }, .001f));
			TestTrue(TEXT("Single round centered below"), AmmoDot(60.f, 0, 1).Equals({ 0.f, 60.f }));
			const auto Left{ AmmoDot(60.f, 0, 6) };
			const auto Right{ AmmoDot(60.f, 5, 6) };
			TestTrue(TEXT("Six slots span the lower quadrant"), Left.X < 0.f && Left.Y > 0.f && Right.Equals({ -Left.X, Left.Y })
				&& FMath::IsNearlyEqual(Left.Y, -Left.X, .001f));

			const auto Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ Slot }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			Manager->SetWorldTimeOverrideForTest(10.0);
			auto* Gun{ MakeWeaponUIDef(Slot, Slot, TEXT("Shells"), 6.f, 6.f, EEquipmentResourceRefillMode::ManualReload) };
			auto& Pool{ Gun->Components[1].GetMutable<FEquipmentComponent_Resource>() };
			Pool.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
			Pool.ReloadStages[0].bLoopUntilFull = true;
			auto& HUD{ Gun->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
			HUD.ReticleStyle.bShowReloadReticle = true;
			HUD.ReticleStyle.Visibility = EEquipmentReticleVisibility::OnlyWhenAiming;
			auto* Item{ Manager->AddEquipment({ Gun, Slot, true }) };
			if (!TestNotNull(TEXT("Equipped"), Item)) return;
			auto* VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Item);
			TestTrue(TEXT("Fire three"), Item->CommitConsumeResource({}, 3.f));
			TestEqual(TEXT("Half arc"), VM->GetResourcePercent(), .5f);
			TestEqual(TEXT("Three dots"), VM->GetCurrentResourceInt(), 3);
			TestEqual(TEXT("Slot spacing remains fixed"), VM->GetMaxResourceInt(), 6);
			FEquipmentReloadStepResult Step;
			TestTrue(TEXT("Begin loading"), Item->BeginReload({}, Item->AllocateReloadRequest(0), Step));
			TestEqual(TEXT("No dot for an uncommitted shell"), VM->GetCurrentResourceInt(), 3);
			Manager->SetWorldTimeOverrideForTest((10.0 + Step.Deadline) * .5);
			VM->RefreshDynamicFields();
			TestTrue(TEXT("First shell halfway"), VM->ShouldShowReloadReticle() && FMath::IsNearlyEqual(VM->GetReloadStageProgress(), .5f));
			Manager->SetWorldTimeOverrideForTest(Step.Deadline);
			TestTrue(TEXT("One insert"), Item->ProcessReloadSignal(Step.Key, {}, Step));
			TestEqual(TEXT("Four dots"), VM->GetCurrentResourceInt(), 4);
			TestTrue(TEXT("Next shell restarts the sweep"), VM->ShouldShowReloadReticle() && VM->GetReloadStageProgress() == 0.f);
			for (int32 Shell = 5; Shell <= 6; ++Shell)
			{
				Manager->SetWorldTimeOverrideForTest(Step.Deadline);
				TestTrue(TEXT("Insert remaining shell"), Item->ProcessReloadSignal(Step.Key, {}, Step));
				TestEqual(TEXT("Committed count"), VM->GetCurrentResourceInt(), Shell);
			}
			TestFalse(TEXT("Full tube clears reload reticle"), VM->ShouldShowReloadReticle());
			VM->Deinitialize();
		});

		It("holds the dot at center inside a scaled circular dead zone", [this]()
		{
			const FVector2D Center{ 640.0, 360.0 };
			const auto Resolve{ UEquipmentReticleWidget::ResolvePredictedDot };
			TestTrue(TEXT("Subpixel jitter"), Resolve(Center, Center + FVector2D{ -0.4, 0.2 }, 1.0) == Center);
			TestTrue(TEXT("Inclusive boundary"), Resolve(Center, Center + FVector2D{ 0.0, -2.0 }, 1.0) == Center);
			const FVector2D Diagonal{ Center + FVector2D{ 1.5, -1.5 } };
			TestTrue(TEXT("Outside radius retains both coordinates"), Resolve(Center, Diagonal, 1.0) == Diagonal);
			TestTrue(TEXT("Scale affects the radius"), Resolve(Center, Diagonal, 1.5) == Center);

			const FEquipmentReticleStyle Style;
			const FVector2f Size{ 960.0f, 600.0f };
			const FEquipmentReticleLayout Near{ Style, Size, 1.0f, 0.0f, { -1.0f, 0.0f }, true };
			const FEquipmentReticleLayout Far{ Style, Size, 1.0f, 0.0f, { -1.25f, 0.0f }, true };
			TestTrue(TEXT("Native dot stays centered at half scale"), Near.Dot == Near.Center);
			TestTrue(TEXT("Native offset is preserved outside"), Far.Dot == Far.Center + FVector2f{ -1.25f, 0.0f });
			TestEqual(TEXT("Arm spread is independent of the dot"), Near.Gap, Far.Gap);
		});

		It("refreshes the live reticle without walking the attachment tree", [this]()
		{
			UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
			UWorld* const World{ FixtureWorld.World };
			if (!TestNotNull(TEXT("Test world"), World)) { return; }
			auto* Pawn{ World->SpawnActor<APawn>() };
			auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
			const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped };
			Manager->SetSlotConfigsForTest({ { Slot, {} } });
			Manager->RegisterComponent();
			Pawn->DispatchBeginPlay();
			Manager->ApplyLoadout();
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_InvalidSlot;
			Def->WieldingRule.EquipDuration = 0.f;
			auto* Barrel{ NewObject<UEquipmentDefinition>() };
			Barrel->PartRole = EEquipmentPartRole::HostModifier;
			Barrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Muzzle>();
			auto& Mount{ Def->AttachmentSlots.AddDefaulted_GetRef() };
			Mount.SlotTag = EquipmentTags::AttachSlot_Barrel;
			Mount.DefaultPart = Barrel;
			auto* Item{ Manager->AddEquipment({ Def, Slot, true }) };
			if (!TestNotNull(TEXT("Live weapon"), Item)) return;
			auto* VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Item);
			Item->NotifyShotFired();
			const auto Walks{ FEquipmentTestAccess::TreeWalks(*Item) };
			VM->RefreshReticle();
			VM->RefreshReticle();
			TestEqual(TEXT("Live solver delivered the shot"), VM->GetShotSequence(), 1);
			TestEqual(TEXT("Reticle polls reuse the partition cache"), FEquipmentTestAccess::TreeWalks(*Item), Walks);
			VM->Deinitialize();
		});

		It("exposes the shot preview to MVVM and clears it when detached", [this]()
		{
			UEquipmentInstance* const Item{ NewObject<UEquipmentInstance>() };
			Item->ResolveShot.BindLambda([](const UEquipmentInstance&, FEquipmentShotSolution& Shot)
			{
				Shot.bValid = true;
				Shot.SpreadAngle = 0.4f;
				Shot.NormalizedSpread = 0.75f;
				Shot.ShotSequence = 23;
				Shot.bIsMuzzleObstructed = true;
			});
			UEquipmentHUDViewModel* const VM{ NewObject<UEquipmentHUDViewModel>() };
			VM->InitializeForEquipment(Item);
			VM->RefreshReticle();
			TestEqual(TEXT("Half angle"), VM->GetSpreadAngle(), 0.4f);
			TestEqual(TEXT("Gap alpha"), VM->GetNormalizedSpread(), 0.75f);
			TestEqual(TEXT("Sequence"), VM->GetShotSequence(), 23);
			TestTrue(TEXT("Muzzle blocked"), VM->IsMuzzleObstructed());
			TestFalse(TEXT("No viewport"), VM->HasPredictedShot());
			TestTrue(TEXT("Listening for pulses"), Item->OnShotFiredNative.IsBound());
			VM->Deinitialize();
			TestFalse(TEXT("Unbound"), Item->OnShotFiredNative.IsBound());
			TestFalse(TEXT("Cleared obstruction"), VM->IsMuzzleObstructed());
			TestEqual(TEXT("Reset spread"), VM->GetNormalizedSpread(), 0.0f);
		});

		It("pushes FieldNotify updates for ammo, reload, trigger mode, and NeedsContinuousRefresh", [this]()
		{
			const FGameplayTag SlotRight = EquipmentTags::RemoveReason_Dropped.GetTag();
			const FGameplayTag PointRight = EquipmentTags::RejectReason_InvalidSlot.GetTag();

			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotRight }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			Manager->SetWorldTimeOverrideForTest(10.0);

			UEquipmentDefinition* GunDef = MakeWeaponUIDef(
				SlotRight,
				PointRight,
				TEXT("Rifle"),
				10.0f,
				20.0f,
				EEquipmentResourceRefillMode::ManualReload);

			FEquipmentAddParams Params;
			Params.Definition = GunDef;
			Params.SlotTag = SlotRight;
			UEquipmentInstance* Inst = Manager->AddEquipment(Params);
			TestNotNull(TEXT("Rifle slotted"), Inst);
			if (!Inst)
			{
				return;
			}

			Manager->RequestEquipSlot(SlotRight);
			Manager->CompleteTransitionForTest(SlotRight);

			UEquipmentHUDViewModel* VM = NewObject<UEquipmentHUDViewModel>(GetTransientPackage());
			int32 CurrentResourceChangedCount = 0;
			const FDelegateHandle ChangedHandle = VM->AddFieldValueChangedDelegate(
				UEquipmentHUDViewModel::FFieldNotificationClassDescriptor::CurrentResource,
				INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
					[&](UObject* /*Source*/, UE::FieldNotification::FFieldId /*FieldId*/)
					{
						++CurrentResourceChangedCount;
					}));

			VM->InitializeForEquipment(Inst);

			TestEqual(TEXT("DisplayName = Rifle"), VM->GetDisplayName().ToString(), FString(TEXT("Rifle")));
			TestEqual(TEXT("Description matches"), VM->GetDescription().ToString(), FString(TEXT("Rifle description")));
			TestEqual(TEXT("Manufacturer matches"), VM->GetManufacturer().ToString(), FString(TEXT("Kestrel Armory")));
			TestTrue(TEXT("MetadataTags includes tag"), VM->GetMetadataTags().HasTagExact(EquipmentTags::Action_CycleTriggerMode.GetTag()));
			TestEqual(TEXT("SlotTag matches"), VM->GetSlotTag(), SlotRight);
			TestEqual(TEXT("ActiveWieldingPoint = PointRight"), VM->GetActiveWieldingPoint(), PointRight);
			TestTrue(TEXT("bHasResource = true"), VM->HasResource());
			TestTrue(TEXT("CurrentResource = 10"), FMath::IsNearlyEqual(VM->GetCurrentResource(), 10.0f, 1e-4f));
			TestTrue(TEXT("MaxResource = 20"), FMath::IsNearlyEqual(VM->GetMaxResource(), 20.0f, 1e-4f));
			TestTrue(TEXT("GetResourcePercent = 0.5"), FMath::IsNearlyEqual(VM->GetResourcePercent(), 0.5f, 1e-4f));
			TestEqual(TEXT("GetCurrentResourceInt = 10"), VM->GetCurrentResourceInt(), 10);
			TestEqual(TEXT("TriggerModeName = Instant"), VM->GetTriggerModeName().ToString(), FString(TEXT("Instant")));
			TestFalse(TEXT("Static ammo gun does not need continuous tick refresh"), VM->NeedsContinuousRefresh());
			FEquipmentResourceQuery SelfContained;
			TestTrue(TEXT("Self-contained query"), Inst->QueryResourceInfo({}, SelfContained));
			TestTrue(TEXT("Unlimited internal spares reflected in HUD"), SelfContained.bHasInfiniteReserve
				&& SelfContained.bCanReload && VM->HasInfiniteReserve() && VM->CanReload());
			TestFalse(TEXT("No clock-driven change"), SelfContained.bRequiresContinuousRefresh);

			// Consume 1 round -> event refreshes FieldNotify
			TestTrue(TEXT("Consume 1"), Inst->CommitConsumeResource({}, 1.f));
			TestTrue(TEXT("CurrentResource = 9"), FMath::IsNearlyEqual(VM->GetCurrentResource(), 9.0f, 1e-4f));

			FEquipmentReloadStepResult Step;
			TestTrue(TEXT("Begin reload"), Inst->BeginReload({}, Inst->AllocateReloadRequest(0), Step));
			TestTrue(TEXT("Active reload refreshes"), VM->IsReloading() && VM->NeedsContinuousRefresh());
			Manager->SetWorldTimeOverrideForTest(Step.Deadline);
			TestTrue(TEXT("Reload commits"), Inst->ProcessReloadSignal(Step.Key, {}, Step));
			TestFalse(TEXT("bIsReloading = false"), VM->IsReloading());
			TestTrue(TEXT("Refilled to 20"), FMath::IsNearlyEqual(VM->GetCurrentResource(), 20.0f, 1e-4f));
			TestTrue(TEXT("CurrentResource FieldNotify delegate fired"), CurrentResourceChangedCount >= 2);

			VM->RemoveFieldValueChangedDelegate(
				UEquipmentHUDViewModel::FFieldNotificationClassDescriptor::CurrentResource,
				ChangedHandle);
			VM->Deinitialize();

			// Energy PassiveRegen gun: NeedsContinuousRefresh is true only while regenerating
			UEquipmentDefinition* EnergyDef = MakeWeaponUIDef(
				SlotRight,
				PointRight,
				TEXT("Plasma"),
				20.0f,
				20.0f,
				EEquipmentResourceRefillMode::PassiveRegen);
			Manager->RemoveEquipment(SlotRight, EquipmentTags::RemoveReason_Replaced.GetTag());
			Params.Definition = EnergyDef;
			UEquipmentInstance* EnergyInst = Manager->AddEquipment(Params);
			TestNotNull(TEXT("Energy weapon slotted"), EnergyInst);
			if (!EnergyInst)
			{
				return;
			}
			Manager->RequestEquipSlot(SlotRight);
			Manager->CompleteTransitionForTest(SlotRight);

			UEquipmentHUDViewModel* EnergyVM = NewObject<UEquipmentHUDViewModel>(GetTransientPackage());
			EnergyVM->InitializeForEquipment(EnergyInst);
			TestFalse(TEXT("Full energy weapon does not need continuous refresh"), EnergyVM->NeedsContinuousRefresh());
			TestFalse(TEXT("Passive-only energy has no implicit reserve"), EnergyVM->HasInfiniteReserve());

			TestTrue(TEXT("Spend 10 energy"), EnergyInst->CommitConsumeResource({}, 10.f));
			TestTrue(TEXT("Regenerating energy weapon needs continuous refresh"), EnergyVM->NeedsContinuousRefresh());

			// Advance time past delay + full recharge (10.0 + 1.0 + 0.5 = 11.5)
			Manager->SetWorldTimeOverrideForTest(Step.Deadline + 1.6);
			EnergyVM->RefreshDynamicFields();
			TestTrue(TEXT("Energy recharged to 20"), FMath::IsNearlyEqual(EnergyVM->GetCurrentResource(), 20.0f, 1e-4f));
			TestFalse(TEXT("Fully recharged weapon stops continuous refresh"), EnergyVM->NeedsContinuousRefresh());
			EnergyVM->Deinitialize();
		});

		It("exposes accurate dual-wield state across simultaneous equipped ViewModels", [this]()
		{
			const FGameplayTag SlotRight = EquipmentTags::RemoveReason_Dropped.GetTag();
			const FGameplayTag SlotLeft = EquipmentTags::RemoveReason_Consumed.GetTag();
			const FGameplayTag PointRight = EquipmentTags::RejectReason_InvalidSlot.GetTag();
			const FGameplayTag PointLeft = EquipmentTags::RejectReason_EmptySlot.GetTag();

			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotRight, SlotLeft }) };
			Manager->SetWorldTimeOverrideForTest(10.0);

			UEquipmentDefinition* RightDef = MakeWeaponUIDef(SlotRight, PointRight, TEXT("RightPistol"), 12.0f, 12.0f, EEquipmentResourceRefillMode::ManualReload);
			UEquipmentDefinition* LeftDef = MakeWeaponUIDef(SlotLeft, PointLeft, TEXT("LeftPistol"), 8.0f, 12.0f, EEquipmentResourceRefillMode::ManualReload);

			FEquipmentAddParams P1;
			P1.Definition = RightDef;
			P1.SlotTag = SlotRight;
			UEquipmentInstance* RightInst = Manager->AddEquipment(P1);

			FEquipmentAddParams P2;
			P2.Definition = LeftDef;
			P2.SlotTag = SlotLeft;
			UEquipmentInstance* LeftInst = Manager->AddEquipment(P2);

			TestNotNull(TEXT("RightPistol slotted"), RightInst);
			TestNotNull(TEXT("LeftPistol slotted"), LeftInst);
			if (!RightInst || !LeftInst)
			{
				return;
			}

			Manager->RequestEquipSlot(SlotRight, PointRight);
			Manager->CompleteTransitionForTest(SlotRight);

			UEquipmentHUDViewModel* RightVM = NewObject<UEquipmentHUDViewModel>(GetTransientPackage());
			RightVM->InitializeForEquipment(RightInst);
			TestFalse(TEXT("Single pistol: bIsDualWielding = false"), RightVM->IsDualWielding());
			TestEqual(TEXT("Single pistol: EquippedItemCount = 1"), RightVM->GetEquippedItemCount(), 1);
			TestTrue(TEXT("Occupied points has PointRight"), RightVM->GetOccupiedWieldingPoints().HasTagExact(PointRight));

			// Equip second pistol into Left point concurrently
			Manager->RequestEquipSlot(SlotLeft, PointLeft);
			Manager->CompleteTransitionForTest(SlotLeft);

			UEquipmentHUDViewModel* LeftVM = NewObject<UEquipmentHUDViewModel>(GetTransientPackage());
			LeftVM->InitializeForEquipment(LeftInst);
			RightVM->RefreshDualWieldState();

			TestTrue(TEXT("RightVM reports bIsDualWielding = true"), RightVM->IsDualWielding());
			TestTrue(TEXT("LeftVM reports bIsDualWielding = true"), LeftVM->IsDualWielding());
			TestEqual(TEXT("EquippedItemCount = 2"), RightVM->GetEquippedItemCount(), 2);
			TestEqual(TEXT("RightVM preserves PointRight"), RightVM->GetActiveWieldingPoint(), PointRight);
			TestEqual(TEXT("LeftVM preserves PointLeft"), LeftVM->GetActiveWieldingPoint(), PointLeft);
			TestTrue(TEXT("RightVM keeps independent ammo (12)"), FMath::IsNearlyEqual(RightVM->GetCurrentResource(), 12.0f, 1e-4f));
			TestTrue(TEXT("LeftVM keeps independent ammo (8)"), FMath::IsNearlyEqual(LeftVM->GetCurrentResource(), 8.0f, 1e-4f));

			// Unequip Left pistol -> Right returns to single wield
			Manager->RequestUnequipSlot(SlotLeft);
			Manager->CompleteTransitionForTest(SlotLeft);
			RightVM->RefreshDualWieldState();

			TestFalse(TEXT("After unequip: bIsDualWielding = false"), RightVM->IsDualWielding());
			TestEqual(TEXT("After unequip: EquippedItemCount = 1"), RightVM->GetEquippedItemCount(), 1);

			RightVM->Deinitialize();
			LeftVM->Deinitialize();
		});

		It("refreshes HUD after per-operation resource reconciliation without stale delegate ordering glitches", [this]()
		{
			const FGameplayTag SlotRight{ EquipmentTags::RemoveReason_Dropped.GetTag() };
			const FGameplayTag PointRight{ EquipmentTags::RejectReason_InvalidSlot.GetTag() };

			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotRight }) };
			UE::Equipment::Tests::AddReloadCoordinator(*Manager);
			Manager->SetWorldTimeOverrideForTest(10.0);

			UEquipmentDefinition* GunDef{ MakeWeaponUIDef(
				SlotRight,
				PointRight,
				TEXT("PredictedRifle"),
				30.0f,
				30.0f,
				EEquipmentResourceRefillMode::ManualReload) };

			UEquipmentInstance* Inst{ Manager->AddEquipment({ GunDef, SlotRight, true }) };
			TestNotNull(TEXT("Rifle equipped"), Inst);
			if (!Inst)
			{
				return;
			}

			FComponentState_Resource* Rep{ FEquipmentTestAccess::Replicated(*Inst, 1).GetPtr<FComponentState_Resource>() };
			TestNotNull(TEXT("Resource RepState valid"), Rep);
			if (!Rep)
			{
				return;
			}

			Manager->SetSimulatePredictingClientForTest(true);

			UEquipmentHUDViewModel* VM{ NewObject<UEquipmentHUDViewModel>(GetTransientPackage()) };
			TArray<int32> EmittedResourceValues;
			const FDelegateHandle ChangedHandle{ VM->AddFieldValueChangedDelegate(
				UEquipmentHUDViewModel::FFieldNotificationClassDescriptor::CurrentResource,
				INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
					[&](UObject* /*Source*/, UE::FieldNotification::FFieldId /*FieldId*/)
					{
						EmittedResourceValues.Add(VM->GetCurrentResourceInt());
					})) };

			float ObservedAmountOnRepDelegate{ -1.0f };
			const FDelegateHandle RepObserverHandle{ Inst->OnReplicatedStateChanged.AddLambda(
				[&ObservedAmountOnRepDelegate](UEquipmentInstance& ChangedInst, const int32 ChangedCompIdx)
				{
					if (ChangedCompIdx == 1)
					{
						FEquipmentResourceQuery Query;
						if (ChangedInst.QueryResourceInfo(FGameplayTag(), Query))
						{
							ObservedAmountOnRepDelegate = Query.CurrentAmount;
						}
					}
				}) };

			VM->InitializeForEquipment(Inst);
			TestEqual(TEXT("Initial ammo = 30"), VM->GetCurrentResourceInt(), 30);
			TestFalse(TEXT("Idle rifle needs no continuous refresh"), VM->NeedsContinuousRefresh());

			// Client predicts 3 shots: 30 -> 29 -> 28 -> 27
			int32 Pred1{ 0 }, Pred2{ 0 }, Pred3{ 0 };
			TestTrue(TEXT("Predict shot 1"), Inst->CommitConsumeResourcePredicted({}, Pred1, 1.0f, { 7, 1 }));
			TestTrue(TEXT("Predict shot 2"), Inst->CommitConsumeResourcePredicted({}, Pred2, 1.0f, { 7, 2 }));
			TestTrue(TEXT("Predict shot 3"), Inst->CommitConsumeResourcePredicted({}, Pred3, 1.0f, { 7, 3 }));
			TestEqual(TEXT("HUD displays 27"), VM->GetCurrentResourceInt(), 27);
			TestTrue(TEXT("HUD needs continuous refresh while predictions pending"), VM->NeedsContinuousRefresh());

			// Server confirms shot 1 (29, Rev=1, Seq=1): both OnReplicatedStateChanged listener AND HUD must see 27 (never 26 or 29).
			EmittedResourceValues.Reset();
			Rep->AnchorAmount = 29.0f;
			Rep->Revision = 1;
			Rep->ConsumeSequence = 1;
			Rep->ResolvedOperations.Add({ { 7, 1 }, 1 });
			Inst->NotifyReplicatedStateChanged(1);
			TestTrue(TEXT("External OnReplicatedStateChanged observer read reconciled 27"), FMath::IsNearlyEqual(ObservedAmountOnRepDelegate, 27.0f, 1e-4f));
			TestEqual(TEXT("HUD stays at 27 after partial ack"), VM->GetCurrentResourceInt(), 27);
			TestFalse(TEXT("HUD never emitted stale 26"), EmittedResourceValues.Contains(26));
			TestFalse(TEXT("HUD never emitted coarse 29"), EmittedResourceValues.Contains(29));

			// Explicit rejection of shot 2 immediately refreshes HUD to 28.
			TestTrue(TEXT("Reject shot 2"), Inst->RejectPredictedConsumeResource(FGameplayTag(), Pred2));
			TestEqual(TEXT("HUD displays 28 after rejection"), VM->GetCurrentResourceInt(), 28);
			TestTrue(TEXT("Shot 3 still pending -> continuous refresh stays on"), VM->NeedsContinuousRefresh());

			// Silent rejection timeout after 0.5s refreshes HUD to 29 and stops continuous refresh.
			Manager->SetWorldTimeOverrideForTest(10.6);
			VM->RefreshDynamicFields();
			TestEqual(TEXT("HUD displays 29 after timeout recovery"), VM->GetCurrentResourceInt(), 29);
			TestFalse(TEXT("Continuous refresh stops once all predictions expire"), VM->NeedsContinuousRefresh());

			Inst->OnReplicatedStateChanged.Remove(RepObserverHandle);
			VM->RemoveFieldValueChangedDelegate(
				UEquipmentHUDViewModel::FFieldNotificationClassDescriptor::CurrentResource,
				ChangedHandle);
			VM->Deinitialize();
			Manager->SetSimulatePredictingClientForTest(false);
		});

#if WITH_EDITOR
		It("validates the HUD resource ID without requiring a pool for reticle-only items", [this]()
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			auto& HUD{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
			FDataValidationContext Optional;
			UEquipmentDefinition::OnValidateDefinition().Broadcast(*Def, Optional);
			TestEqual(TEXT("Empty reference is optional"), Optional.GetNumErrors(), 0u);
			HUD.ResourceIdTag = EquipmentTags::Action_Reload;
			FDataValidationContext Missing;
			UEquipmentDefinition::OnValidateDefinition().Broadcast(*Def, Missing);
			TestEqual(TEXT("A missing named pool is optional"), Missing.GetNumErrors(), 0u);
			TestEqual(TEXT("Missing named pool diagnostic"), Missing.GetNumWarnings(), 1u);
			Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>().ResourceIdTag = EquipmentTags::Action_Reload;
			FDataValidationContext Found;
			UEquipmentDefinition::OnValidateDefinition().Broadcast(*Def, Found);
			TestEqual(TEXT("Named pool found"), Found.GetNumErrors(), 0u);
			TestEqual(TEXT("No warning for bound pool"), Found.GetNumWarnings(), 0u);
		});

		It("warns in ValidateComponent when both ReticleWidgetClass and ResourceBarWidgetClass are unset", [this]()
		{
			FDataValidationContext Ctx;
			FEquipmentComponent_HUD HUDComp;
			HUDComp.ValidateComponent(0, Ctx);
			TestTrue(TEXT("Empty HUD component emits warning"), Ctx.GetNumWarnings() >= 1);
		});
#endif
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
