#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/EquipmentComponent_HUD.h"
#include "Components/InputComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Core/CameraAssetReference.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentSlotTypes.h"
#include "GameDelegates.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayCameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayAbilitySpec.h"
#include "GameplayTagContainer.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "GlobalSystems/EquipmentGlobalSystem_Resource.h"
#include "HAL/PlatformTime.h"
#include "HUD/EquipmentHUDSlotWidget.h"
#include "HUD/EquipmentHUDSubsystem.h"
#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "HUD/EquipmentReticleWidget.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/Optional.h"
#include "PlayInEditorDataTypes.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileBeam.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Templates/Casts.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UnrealClient.h"
#include "ViewModels/EquipmentHUDViewModel.h"

namespace UE::GameplaySample::Tests
{
	// Exercise the live providers and both visual actors, including their migration on a swap.
	[[nodiscard]] static bool Mounted(const UEquipmentManagerComponent& Manager, const UEquipmentInstance& Weapon, FGameplayTag Point)
	{
		FEquipmentAttachTarget Target;
		const auto* Actor{ Weapon.GetPrimaryVisualActor() };
		const auto* Root{ Actor ? Actor->GetRootComponent() : nullptr };
		return Root && !Actor->IsHidden() && Manager.FindAttachTarget(Point, Target) && Target.IsValid()
			&& Root->GetAttachParent() == Target.TargetComponent.Get() && Root->GetAttachSocketName() == Target.SocketName;
	}

	[[nodiscard]] static APlayerController* FindPlayer(bool bNetwork, const APlayerController* Exclude = nullptr)
	{
		APlayerController* First{};
		int32 Clients{};
		bool bServer{};
		for (const auto& Context : GEditor->GetWorldContexts())
		{
			auto* World{ Context.World() };
			if (!World || World->WorldType != EWorldType::PIE || !World->HasBegunPlay()) { continue; }
			if (World->GetNetMode() == NM_DedicatedServer) { bServer = true; continue; }
			if (World->GetNetMode() != (bNetwork ? NM_Client : NM_Standalone)) { continue; }
			auto* Controller{ World->GetFirstPlayerController() };
			if (Controller && Controller->GetCharacter())
			{
				++Clients;
				if (!First && Controller != Exclude) { First = Controller; }
			}
		}
		return !bNetwork || (bServer && Clients == 2) ? First : nullptr;
	}

	[[nodiscard]] static ACharacter* FindServerCharacter(const APlayerController& Client)
	{
		const auto* Owner{ Client.GetPlayerState<APlayerState>() };
		if (!Owner) { return nullptr; }
		for (const auto& Context : GEditor->GetWorldContexts())
		{
			const auto* World{ Context.World() };
			if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() != NM_DedicatedServer) { continue; }
			for (auto It{ World->GetPlayerControllerIterator() }; It; ++It)
			{
				const auto* Controller{ It->Get() };
				const auto* State{ Controller ? Controller->GetPlayerState<APlayerState>() : nullptr };
				if (State && State->GetPlayerId() == Owner->GetPlayerId()) { return Controller->GetCharacter(); }
			}
		}
		return nullptr;
	}

	static void SendRangeKey(APlayerController& Player, const FKey& Button, bool bDown)
	{
		Player.InputKey(FInputKeyEventArgs{ nullptr, IPlatformInputDeviceMapper::Get().GetDefaultInputDevice(),
			Button, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64() });
	}

	// Both slots grant the same class. Only the in-hand weapon's spec should activate.
	[[nodiscard]] static bool AimMatches(const ACharacter& Pawn, const UEquipmentInstance& Weapon, bool bActive)
	{
		const auto* ASC{ Pawn.FindComponentByClass<UAbilitySystemComponent>() };
		const auto Aiming{ FGameplayTag::RequestGameplayTag(TEXT("State.Aiming")) };
		const auto Action{ FGameplayTag::RequestGameplayTag(TEXT("EquipmentAction.Aim")) };
		if (!ASC || ASC->HasMatchingGameplayTag(Aiming) != bActive) { return false; }
		bool bFound{};
		for (const auto& Spec : ASC->GetActivatableAbilities())
		{
			if (!Spec.GetDynamicSpecSourceTags().HasTagExact(Action)) { continue; }
			const bool bOwns{ UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Spec.Handle) == &Weapon };
			if (Spec.IsActive() != (bOwns && bActive)) { return false; }
			bFound |= bOwns;
		}
		return bFound && (!bActive || Pawn.GetCharacterMovement()->MaxWalkSpeed == 230.f);
	}

	class FRangeInputRun final : public IAutomationLatentCommand
	{
	public:
		FRangeInputRun(FAutomationTestBase& InTest, bool bInNetwork, bool bInReticle)
			: Test{ InTest }, bNetwork{ bInNetwork }, bReticle{ bInReticle } {}

		virtual ~FRangeInputRun() override
		{
			if (ViewTargetChanged.IsValid())
			{
				FGameDelegates::Get().GetViewTargetChangedDelegate().Remove(ViewTargetChanged);
			}
		}

		virtual bool Update() override
		{
			if (Phase == EPhase::End && !GEditor->IsPlaySessionInProgress()) { return true; }
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test.AddError(FString::Printf(TEXT("Range controls timed out waiting for %s"), *WaitingFor));
				if (Phase == EPhase::End) { return true; }
				End();
				return false;
			}
			if (Phase == EPhase::End) { return false; }
			if (!Player.IsValid()) { Player = FindPlayer(bNetwork); }
			auto* Character{ Player.IsValid() ? Player->GetCharacter() : nullptr };
			if (!Character) { return false; }

			// Give Enhanced Input a frame to process each edge, then wait on the actual result.
			if (Tapped.IsValid())
			{
				Key(Tapped, false);
				Tapped = FKey{};
				return false;
			}
			auto* Manager{ Character->FindComponentByClass<UEquipmentManagerComponent>() };
			const auto* Rig{ Character->FindComponentByClass<UGameplayCameraComponent>() };
			const auto* Camera{ Player->PlayerCameraManager.Get() };
			if (!Manager || !Rig || !Camera) { return false; }
			// Measure the final view so the tests also cover rig evaluation and camera manager handoff.
			const FVector LocalView{ Camera->GetCameraRotation().UnrotateVector(Camera->GetCameraLocation() - Rig->GetComponentLocation()) };
			const double Distance{ -LocalView.X };
			auto* Primary{ Manager->GetSlotInstance(PrimarySlot) };
			auto* Secondary{ Manager->GetSlotInstance(SecondarySlot) };
			if (!Primary || !Secondary || !Primary->IsClientReady() || !Secondary->IsClientReady()) { return false; }
			const auto Equipped{ [&](const UEquipmentInstance& Held, const UEquipmentInstance& Stowed)
			{
				return Held.IsReadyForUse() && !Stowed.IsReadyForUse()
					&& Mounted(*Manager, Held, Hand) && Mounted(*Manager, Stowed, Back);
			} };
			FEquipmentResourceQuery Ammo;
			if (!Primary->QueryResourceInfo(Magazine, Ammo)) { return false; }
			const double Now{ Character->GetWorld()->GetTimeSeconds() };
			const auto* HUD{ UEquipmentHUDSubsystem::GetForPawn(Character) };
			auto* Reticle{ HUD ? HUD->FindViewModel(Primary) : nullptr };
			// NullRHI mounts the slot but never ticks Slate. Exercise the same view model refresh explicitly.
			if (Reticle && !FApp::CanEverRender()) Reticle->RefreshReticle();
			if (Phase == EPhase::Fire || Phase == EPhase::CheckSwapKey || Phase == EPhase::Cycle)
			{
				bSawRecoil |= FRotator::NormalizeAxis(Camera->GetCameraRotation().Pitch - AimingPitch) > .01;
			}
			switch (Phase)
			{
			case EPhase::Ready:
				if (!Character->InputComponent || (bNetwork && Player->AcknowledgedPawn != Character)
					|| !Equipped(*Primary, *Secondary) || Ammo.CurrentAmount <= 0) { break; }
				Trigger = Primary->FindComponentIndexByType(FEquipmentComponent_TriggerMode::StaticStruct());
				if (Trigger == INDEX_NONE) { break; }
				Full = Ammo.CurrentAmount;
				Test.TestEqual(TEXT("Carbine spawns with 30 plus one"), Full, 31.f);
				InitialMode = Manager->GetEffectiveTriggerModeIndex(Primary, Trigger);
				// Enhanced Input installs the pawn's mapping context at the end of the possession frame.
				Next(bReticle ? EPhase::Idle : EPhase::Aim, TEXT("input bindings"));
				break;
			case EPhase::Idle:
				if (Now - PhaseStart < 1.0) { break; }
				CaptureReticle(TEXT("RangeIdle.png"));
				Next(EPhase::Aim, TEXT("idle reticle"));
				break;
			case EPhase::Aim:
			{
				if (!Reticle) { break; }
				const auto Style{ Reticle->GetReticleStyle() };
				Test.TestTrue(TEXT("Carbine tracks the next shot and shows arms only while aiming"), Style.bArmsOnlyWhenAiming
					&& Style.DotMode == EEquipmentReticleDotMode::PredictedShot && !Style.Material.IsNull());
				CheckHitChannel(*Primary);
				Test.TestFalse(TEXT("Hip fire starts with just the dot"), Reticle->GetReticleFeedback().bAiming);
				if (bReticle)
				{
					TArray<UUserWidget*> Slots;
					UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Character, Slots, UEquipmentHUDSlotWidget::StaticClass());
					Test.TestEqual(TEXT("Single player HUD slot"), Slots.Num(), 1);
					TArray<UUserWidget*> Widgets;
					if (Slots.Num() == 1) CastChecked<UEquipmentHUDSlotWidget>(Slots[0])->GetMountedWidgets(Widgets);
					Test.TestTrue(TEXT("One native reticle"), Widgets.Num() == 1 && Widgets[0]->IsA<UEquipmentReticleWidget>());
					if (FApp::CanEverRender())
					{
						TArray<UObject*> Children;
						if (Widgets.Num() == 1) GetObjectsWithOuter(Widgets[0], Children);
						for (auto* Child : Children)
						{
							if (auto* Material{ Cast<UMaterialInstanceDynamic>(Child) })
							{
								ReticleMaterial = Material;
								break;
							}
						}
						Test.TestTrue(TEXT("Reticle loaded its material instance"), ReticleMaterial.IsValid());
					}
					Test.TestTrue(TEXT("Predicted shot hits the raised plate"), Reticle->GetReticleFeedback().Target == EEquipmentReticleTarget::Hostile);
					Test.TestEqual(TEXT("Preview never confirms a hit"), Reticle->GetReticleFeedback().HitMarkerOpacity, 0.f);
				}
				ReadyFov = Camera->GetFOVAngle();
				ReadyDistance = Distance;
				ReadyPitch = Camera->GetCameraRotation().Pitch;
				ReadyYaw = Camera->GetCameraRotation().Yaw;
				RightOffset = LocalView.Y;
				Test.TestTrue(TEXT("The owning player evaluates a Gameplay Camera asset"),
					Rig->IsActive() && Rig->CameraReference.IsValid() && Rig->HasEvaluationContext() && Rig->GetOutputCameraComponent());
				Test.TestEqual(TEXT("Ready FOV"), ReadyFov, 72.f, .01f);
				Test.TestEqual(TEXT("Ready distance"), ReadyDistance, 230., .1);
				Test.TestEqual(TEXT("Starts over the right shoulder"), RightOffset, 35., .01);
				Test.TestEqual(TEXT("Ready view is level with the pivot"), LocalView.Z, 0., .01);
				Test.TestEqual(TEXT("Pivot above the operator's center"), Rig->GetComponentLocation().Z - Character->GetActorLocation().Z, 75., .01);
				if (!bNetwork)
				{
					// Only the single-player spawn is lined up with the center of the first plate.
					const FVector Eye{ Camera->GetCameraLocation() };
					const FVector Forward{ Camera->GetCameraRotation().Vector() };
					FHitResult Hit;
					if (Character->GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + 1500. * Forward, ECC_Visibility)
						&& Hit.GetComponent())
					{
						AimPoint = Hit.ImpactPoint;
						Test.TestTrue(TEXT("Opens on the 10 m bullseye"),
							FMath::IsNearlyEqual(FVector::Dist2D(Character->GetActorLocation(), AimPoint), 1000., 20.)
							&& FMath::PointDistToLine(Hit.GetComponent()->GetBounds().Origin, Forward, Eye) < 3.);
					}
					else { Test.AddError(TEXT("Opening sightline missed the 10 m plate")); }
				}
				Key(EKeys::RightMouseButton, true);
				Next(EPhase::CheckAim, TEXT("aim view"));
				break;
			}
			case EPhase::CheckAim:
			case EPhase::ReAim:
				CheckSightline(*Camera);
				if (Now - PhaseStart < .35 || !CheckAimState(*Primary, true)) { break; }
				AimingFov = Camera->GetFOVAngle();
				AimingHeight = Camera->GetCameraLocation().Z - Character->GetActorLocation().Z;
				AimingPitch = Camera->GetCameraRotation().Pitch;
				Test.TestEqual(TEXT("Aiming narrows the lens"), AimingFov, 54.f, .01f);
				Test.TestEqual(TEXT("Aiming brings the camera forward"), Distance, 160., .1);
				Test.TestEqual(TEXT("Aiming lowers the camera toward the weapon"), LocalView.Z, -20., .01);
				Test.TestEqual(TEXT("Aim starts on the right"), LocalView.Y, RightOffset, .01);
				Test.TestTrue(TEXT("Full reticle follows aim"), Reticle && Reticle->GetReticleFeedback().bAiming);
				if (bReticle)
				{
					CaptureReticle(TEXT("RangeAim.png"));
					Next(EPhase::ShootPlate, TEXT("shot on the opening bullseye"));
					break;
				}
				if (Phase == EPhase::ReAim)
				{
					Next(EPhase::Move, TEXT("aim speed"));
					break;
				}
				Tap(EKeys::LeftShift, EPhase::CheckLeft, TEXT("left shoulder"));
				break;
			case EPhase::ShootPlate:
				if (Now - PhaseStart < .15) { break; }
				Key(EKeys::LeftMouseButton, true);
				Next(EPhase::ConfirmHit, TEXT("confirmed projectile hit"));
				break;
			case EPhase::ConfirmHit:
				if (!Reticle || Reticle->GetReticleFeedback().HitMarkerOpacity <= 0.f) { break; }
				Test.TestTrue(TEXT("Bullseye is critical"), Reticle->GetReticleFeedback().bCriticalHit);
				CaptureReticle(TEXT("RangeCritical.png"));
				Test.TestTrue(TEXT("Real round consumed"), Ammo.CurrentAmount < Full);
				// The opening shots are accurate. Keep firing until bloom moves the next round off center.
				Next(EPhase::Spread, TEXT("carbine spread during automatic fire"));
				break;
			case EPhase::Spread:
				if (Now - PhaseStart < .3 || !Reticle) { break; }
				if (auto* Material{ ReticleMaterial.Get() })
				{
					const FLinearColor Window{ Material->K2_GetVectorParameterValue(TEXT("ReticleWindow")) };
					const FVector2D Dot{ Window.B, Window.A };
					// Samples within the center dead zone intentionally leave the dot still.
					if (Dot.Size() < 5. && Now - PhaseStart < 1.) { break; }
					Test.TestTrue(TEXT("Material dot follows projected spread"), Reticle->HasPredictedShot()
						&& !Dot.IsNearlyZero() && Dot.GetSafeNormal().Equals(Reticle->GetPredictedShotOffset().GetSafeNormal(), .001));
					CaptureReticle(TEXT("RangeSpread.png"));
				}
				Test.TestTrue(TEXT("Sustained fire widens the cone"), Reticle->GetSpreadAngle() > 0.f);
				Key(EKeys::LeftMouseButton, false);
				Next(EPhase::Release, TEXT("release aim"));
				break;
			case EPhase::Release:
				Key(EKeys::RightMouseButton, false);
				Next(EPhase::Fade, TEXT("hit marker fade"));
				break;
			case EPhase::Fade:
				if (Now - PhaseStart < .45 || !Reticle) { break; }
				Test.TestEqual(TEXT("Marker expires"), Reticle->GetReticleFeedback().HitMarkerOpacity, 0.f);
				Test.TestFalse(TEXT("Critical state expires"), Reticle->GetReticleFeedback().bCriticalHit);
				Test.TestFalse(TEXT("Release hides the arms"), Reticle->GetReticleFeedback().bAiming);
				Test.TestEqual(TEXT("Spread recovers after the burst"), Reticle->GetSpreadAngle(), 0.f);
				// The plate resets after 1.6 s. Aim roughly 32 cm off center at the 10 m line.
				Player->SetControlRotation(FRotator{ ReadyPitch, ReadyYaw + 1.8, 0. });
				Next(EPhase::OuterRing, TEXT("outer ring raised"));
				break;
			case EPhase::OuterRing:
				if (Now - PhaseStart < 1.4 || !Reticle || Reticle->GetReticleFeedback().Target != EEquipmentReticleTarget::Hostile) { break; }
				Key(EKeys::LeftMouseButton, true);
				Next(EPhase::NormalHit, TEXT("normal hit confirmation"));
				break;
			case EPhase::NormalHit:
				if (!Reticle || Reticle->GetReticleFeedback().HitMarkerOpacity <= 0.f) { break; }
				Key(EKeys::LeftMouseButton, false);
				Test.TestFalse(TEXT("Outer ring is a normal hit"), Reticle->GetReticleFeedback().bCriticalHit);
				CaptureReticle(TEXT("RangeHit.png"));
				Next(EPhase::PlaceFriendly, TEXT("second shot recovery"));
				break;
			case EPhase::PlaceFriendly:
			{
				if (Now - PhaseStart < .6) { break; }
				// Put another operator between the player and the plate. The pawn ignores Visibility.
				FRotator Facing{ Camera->GetCameraRotation() };
				Facing.Pitch = 0.;
				FVector Location{ Camera->GetCameraLocation() + Facing.Vector() * 720. };
				Location.Z = Character->GetActorLocation().Z;
				auto* Other{ Character->GetWorld()->SpawnActor<ACharacter>(Character->GetClass(), Location, FRotator::ZeroRotator) };
				if (!Test.TestNotNull(TEXT("Other operator"), Other)) { End(); break; }
				Facing.Pitch = -3.;
				Player->SetControlRotation(Facing);
				Next(EPhase::Friendly, TEXT("friendly under the dot"));
				break;
			}
			case EPhase::Friendly:
				if (Now - PhaseStart < .2 || !Reticle) { break; }
				Test.TestTrue(TEXT("Other operator is friendly"), Reticle->GetReticleFeedback().Target == EEquipmentReticleTarget::Friendly);
				CaptureReticle(TEXT("RangeFriendly.png"));
				Next(EPhase::Captured, TEXT("friendly reticle"));
				break;
			case EPhase::Captured:
				End();
				break;
			case EPhase::CheckLeft:
			case EPhase::CheckRight:
			case EPhase::ExitAimLeft:
				CheckSightline(*Camera);
				Test.TestEqual(TEXT("Shoulder swaps keep camera height constant"),
					Camera->GetCameraLocation().Z - Character->GetActorLocation().Z, AimingHeight, .01);
				Test.TestEqual(TEXT("Shoulder swaps keep aim pitch constant"), Camera->GetCameraRotation().Pitch, AimingPitch, .01);
				if (Phase == EPhase::CheckRight)
				{
					if (!FMath::IsNearlyEqual(LocalView.Y, RightOffset, .01)) { break; }
					// Keep this swap press held across aim release to test the shared key.
					Key(EKeys::LeftShift, true);
					Next(EPhase::ExitAimLeft, TEXT("left shoulder before aim release"));
					break;
				}
				if (!FMath::IsNearlyEqual(LocalView.Y, -RightOffset - 10., .01)) { break; }
				if (Phase == EPhase::CheckLeft)
				{
					Tap(EKeys::LeftShift, EPhase::CheckRight, TEXT("manual right shoulder swap"));
					break;
				}
				Key(EKeys::RightMouseButton, false);
				Next(EPhase::CheckReturn, TEXT("automatic return to right shoulder"));
				break;
			case EPhase::CheckReturn:
				CheckSightline(*Camera);
				if (Now - PhaseStart < .45) { break; }
				Test.TestEqual(TEXT("Ending aim on the left restores the right shoulder"), LocalView.Y, RightOffset, .01);
				Test.TestEqual(TEXT("Shoulder return finishes with the ready FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				Test.TestEqual(TEXT("Shoulder return restores ready distance"), Distance, ReadyDistance, .1);
				Test.TestEqual(TEXT("Shoulder return restores ready height"), LocalView.Z, 0., .01);
				Test.TestEqual(TEXT("Shoulder return restores ready pitch"),
					FRotator::NormalizeAxis(Camera->GetCameraRotation().Pitch - ReadyPitch), 0., .01);
				Key(EKeys::RightMouseButton, true);
				Next(EPhase::ReAim, TEXT("re-enter aim on the right"));
				break;
			case EPhase::Move:
				if (Character->GetCharacterMovement()->MaxWalkSpeed != 230.f) { break; }
				Origin = Character->GetActorLocation();
				Key(Movement[Direction], true);
				Next(EPhase::CheckMovement, *Movement[Direction].ToString());
				break;
			case EPhase::CheckMovement:
			{
				const FVector Axis{ Direction < 2 ? Character->GetActorForwardVector() : Character->GetActorRightVector() };
				const double Sign{ Direction % 2 == 0 ? 1. : -1. };
				if (Sign * FVector::DotProduct(Character->GetLastMovementInputVector(), Axis) <= .5) { break; }
				// Input can precede the first movement tick. Allow a blocked strafe at adjacent spawns.
				const bool bAdvanced{ Sign * FVector::DotProduct(Character->GetActorLocation() - Origin, Axis) > 1. };
				if (!bAdvanced && Now - PhaseStart < .25) { break; }
				bMoved |= bAdvanced;
				Key(Movement[Direction], false);
				if (++Direction < UE_ARRAY_COUNT(Movement)) { Next(EPhase::Move, TEXT("next direction")); break; }
				Test.TestTrue(TEXT("Character moved in the requested direction"), bMoved);
				Key(EKeys::LeftMouseButton, true);
				Next(EPhase::EmptyCarbine, TEXT("automatic reload during sustained fire"));
				break;
			}
			case EPhase::EmptyCarbine:
				if (!Ammo.bIsReloading) { break; }
				CheckEmptyMagazine(PrimarySlot);
				Key(EKeys::LeftMouseButton, false);
				Next(EPhase::ConfirmCarbine, TEXT("confirmed reload of the empty carbine"));
				break;
			case EPhase::ConfirmCarbine:
				// GAS can request the reload before the last server debit reaches the owner.
				if (!Ammo.bEntryConfirmed) { break; }
				Test.TestEqual(TEXT("Owner sees an empty carbine at the confirmed start"), Ammo.CurrentAmount, 0.f);
				Next(EPhase::CarbineRefilled, TEXT("automatic magazine replacement"));
				break;
			case EPhase::CarbineRefilled:
				if (Ammo.bIsReloading)
				{
					if (!bSawChamber && Ammo.bEntryConfirmed && Ammo.ActiveReloadStageTag == EquipmentTags::ReloadStage_Chamber)
					{
						bSawChamber = true;
						CheckCarbine(*Primary, 30, 0);
						Test.TestTrue(TEXT("Bolt must close before firing"), Ammo.bReloadBlocksTrigger);
					}
					break;
				}
				if (Ammo.CurrentAmount != Full - 1.f || Ammo.bHasPendingPrediction) { break; }
				if (!bNetwork) { Test.TestTrue(TEXT("Empty reload chambers a round"), bSawChamber); }
				CheckCarbine(*Primary, 29, 1);
				Key(EKeys::LeftMouseButton, true);
				Next(EPhase::Fire, TEXT("fire after automatic reload"));
				break;
			case EPhase::Fire:
				if (Ammo.CurrentAmount >= Full - 1.f) { break; }
				Key(EKeys::LeftMouseButton, false);
				Key(EKeys::RightMouseButton, false);
				Key(EKeys::W, true);
				Next(EPhase::CheckSwapKey, TEXT("move with the shoulder swap key held"));
				break;
			case EPhase::CheckSwapKey:
				if (Now - PhaseStart < .15) { break; }
				Test.TestEqual(TEXT("A shoulder swap cannot become a sprint on aim release"),
					Character->GetCharacterMovement()->MaxWalkSpeed, 480.f);
				// Leave enough runway for the sprint test before the first plate at 10 m.
				Key(EKeys::LeftShift, false);
				Key(EKeys::W, false);
				Next(EPhase::Cycle, TEXT("finish releasing aim"));
				break;
			case EPhase::Cycle:
				if (Now - PhaseStart < .3 || !CheckAimState(*Primary, false)) { break; }
				Test.TestTrue(TEXT("The gameplay camera follows the carbine's pitch kick"), bSawRecoil);
				Test.TestEqual(TEXT("Releasing aim restores normal FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				Test.TestEqual(TEXT("Releasing aim restores camera distance"), Distance, ReadyDistance, .1);
				Tap(EKeys::B, EPhase::Reload, TEXT("trigger mode change"));
				break;
			case EPhase::Reload:
				if (Manager->GetEffectiveTriggerModeIndex(Primary, Trigger) == InitialMode) { break; }
				Test.TestTrue(TEXT("Partial magazine waits for manual reload"), !Ammo.bIsReloading && Ammo.CurrentAmount > 0.f && Ammo.CurrentAmount < Full);
				Tap(EKeys::R, EPhase::Secondary, TEXT("full magazine"));
				break;
			case EPhase::Secondary:
				if (Ammo.bIsReloading)
				{
					Test.TestTrue(TEXT("Tactical reload skips bolt"), Ammo.ActiveReloadStageTag != EquipmentTags::ReloadStage_Chamber);
					if (!bSawMagOut && Ammo.bEntryConfirmed && Ammo.ActiveReloadStageTag == EquipmentTags::ReloadStage_MagIn)
					{
						bSawMagOut = true;
						CheckCarbine(*Primary, 0, 1);
					}
					break;
				}
				if (Ammo.CurrentAmount != Full) { break; }
				if (!bNetwork) { Test.TestTrue(TEXT("Tactical reload removes magazine"), bSawMagOut); }
				CheckCarbine(*Primary, 30, 1);
				Tap(EKeys::Two, EPhase::Primary, TEXT("secondary in hand and primary on back"));
				break;
			case EPhase::Primary:
				if (Equipped(*Secondary, *Primary))
				{
					CheckHitChannel(*Secondary);
					const auto* View{ HUD ? HUD->FindViewModel(Secondary) : nullptr };
					Test.TestTrue(TEXT("Scattergun takes over the aim reticle"), !Reticle && View
						&& View->GetReticleStyle().DotMode == EEquipmentReticleDotMode::PredictedShot
						&& View->GetReticleStyle().bArmsOnlyWhenAiming && !View->GetReticleStyle().Material.IsNull());
					Key(EKeys::RightMouseButton, true);
					Next(EPhase::ScattergunAim, TEXT("scattergun aim on owner and authority"));
				}
				break;
			case EPhase::ScattergunAim:
				if (Now - PhaseStart < .35 || !CheckAimState(*Secondary, true)) { break; }
				Test.TestEqual(TEXT("Scattergun matches the carbine lens"), Camera->GetFOVAngle(), AimingFov, .01f);
				Test.TestEqual(TEXT("Scattergun aim distance"), Distance, 160., .1);
				Test.TestEqual(TEXT("Scattergun aim drop"), LocalView.Z, -20., .01);
				Test.TestEqual(TEXT("Scattergun aim shoulder"), LocalView.Y, RightOffset, .01);
				Next(EPhase::EmptyScattergun, TEXT("automatic reload after the last semi-auto shell"));
				break;
			case EPhase::EmptyScattergun:
			case EPhase::ScattergunRefilled:
			{
				FEquipmentResourceQuery Shells;
				if (!Secondary->QueryResourceInfo(Magazine, Shells)) { break; }
				if (Phase == EPhase::EmptyScattergun)
				{
					if (Shells.bIsReloading)
					{
						if (!Shells.bEntryConfirmed) { break; }
						CheckEmptyMagazine(SecondarySlot);
						Test.TestEqual(TEXT("Scattergun starts reloading at zero"), Shells.CurrentAmount, 0.f);
						Next(EPhase::ScattergunRefilled, TEXT("automatic shell inserts"));
					}
					else if (Shells.CurrentAmount > 0.f && ShellPresses < Shells.MaxCapacity && Now - PhaseStart >= .4)
					{
						++ShellPresses;
						Tap(EKeys::LeftMouseButton, EPhase::EmptyScattergun, TEXT("automatic reload after the last semi-auto shell"));
					}
					break;
				}
				if (Shells.bIsReloading || Shells.CurrentAmount != Shells.MaxCapacity) { break; }
				Test.TestEqual(TEXT("Scattergun reload leaves the carbine full"), Ammo.CurrentAmount, Full);
				Test.TestTrue(TEXT("Reload keeps aim active"), CheckAimState(*Secondary, true));
				Tap(EKeys::One, EPhase::ResumeAim, TEXT("held RMB aims the newly equipped carbine"));
				break;
			}
			case EPhase::ResumeAim:
				if (!Equipped(*Primary, *Secondary) || !CheckAimState(*Primary, true)) { break; }
				Next(EPhase::CheckResumedAim, TEXT("carbine aim blend after the swap"));
				break;
			case EPhase::CheckResumedAim:
				if (Now - PhaseStart < .35) { break; }
				Test.TestEqual(TEXT("Held aim restores the lens"), Camera->GetFOVAngle(), AimingFov, .01f);
				Test.TestEqual(TEXT("Held aim restores the camera distance"), Distance, 160., .1);
				Test.TestTrue(TEXT("Held aim restores the reticle"), Reticle && Reticle->GetReticleFeedback().bAiming);
				Tap(EKeys::Two, EPhase::ReleaseDuringSwap, TEXT("release RMB before the scattergun is ready"));
				break;
			case EPhase::ReleaseDuringSwap:
				if (Primary->IsReadyForUse()) { break; }
				Test.TestFalse(TEXT("The new weapon is still drawing"), Secondary->IsReadyForUse());
				Key(EKeys::RightMouseButton, false);
				Next(EPhase::CheckReleasedSwap, TEXT("scattergun ready after mid-swap release"));
				break;
			case EPhase::CheckReleasedSwap:
				if (!Equipped(*Secondary, *Primary) || Now - PhaseStart < .5) { break; }
				Test.TestTrue(TEXT("A released press cannot resume aim"), CheckAimState(*Secondary, false));
				Test.TestEqual(TEXT("Mid-swap release restores normal FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				Tap(EKeys::One, EPhase::Finish, TEXT("return to the carbine without aiming"));
				break;
			case EPhase::Finish:
				if (!Equipped(*Primary, *Secondary) || !CheckAimState(*Primary, false)) { break; }
				Key(EKeys::W, true);
				Next(EPhase::Run, TEXT("ordinary forward movement"));
				break;
			case EPhase::Run:
				CheckFollow(Distance);
				Test.TestEqual(TEXT("Normal movement keeps the ready FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				if (Character->GetVelocity().Size2D() < 475.) { break; }
				Key(EKeys::LeftShift, true);
				Next(EPhase::Sprint, TEXT("sprint speed and wide view"));
				break;
			case EPhase::Sprint:
				CheckFollow(Distance);
				if (Now - PhaseStart < .25 || !SprintMatches(*Character, true)) { break; }
				if (bNetwork)
				{
					const auto* Server{ FindServerCharacter(*Player) };
					const auto* ServerRig{ Server ? Server->FindComponentByClass<UGameplayCameraComponent>() : nullptr };
					Test.TestTrue(TEXT("Dedicated server skips camera evaluation"), ServerRig && !ServerRig->HasEvaluationContext());
				}
				Test.TestEqual(TEXT("Sprint uses the wider lens"), Camera->GetFOVAngle(), 78.f, .01f);
				Test.TestEqual(TEXT("Sprinting stays on the right shoulder"), LocalView.Y, RightOffset, .01);
				Key(EKeys::RightMouseButton, true);
				Next(EPhase::AimFromSprint, TEXT("aim interrupts sprint"));
				break;
			case EPhase::AimFromSprint:
				if (Now - PhaseStart < .35 || !SprintMatches(*Character, false)) { break; }
				Test.TestEqual(TEXT("Aiming overrides the sprint view"), Camera->GetFOVAngle(), AimingFov, .01f);
				Test.TestEqual(TEXT("Aiming overrides sprint speed"), Character->GetCharacterMovement()->MaxWalkSpeed, 230.f);
				Key(EKeys::RightMouseButton, false);
				Next(EPhase::ResumeSprint, TEXT("resume held sprint"));
				break;
			case EPhase::ResumeSprint:
				if (Now - PhaseStart < .45 || !SprintMatches(*Character, true)) { break; }
				CheckFollow(Distance);
				Test.TestEqual(TEXT("Held sprint restores the wide view after aim"), Camera->GetFOVAngle(), 78.f, .01f);
				Key(EKeys::LeftShift, false);
				Next(EPhase::ReleaseSprint, TEXT("release sprint while moving"));
				break;
			case EPhase::ReleaseSprint:
				CheckFollow(Distance);
				if (Now - PhaseStart < .22 || !SprintMatches(*Character, false)) { break; }
				Test.TestEqual(TEXT("Releasing Shift restores normal speed while moving"), Character->GetVelocity().Size2D(), 480., 1.);
				Test.TestEqual(TEXT("Releasing Shift restores the ready FOV while moving"), Camera->GetFOVAngle(), ReadyFov, .01f);
				Key(EKeys::W, false);
				Key(EKeys::LeftShift, true);
				Next(EPhase::Settle, TEXT("resting view"));
				break;
			case EPhase::Settle:
				CheckFollow(Distance);
				if (Now - PhaseStart < .25 || Character->GetVelocity().Size2D() > .1) { break; }
				Test.TestEqual(TEXT("Shift at rest keeps the ready FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				if (bNetwork)
				{
					Key(EKeys::LeftShift, false);
					// Use an explicit server impact so this check is independent of the two player starts.
					auto* Other{ FindPlayer(true, Player.Get()) };
					auto* Shooter{ FindServerCharacter(*Player) };
					auto* Target{ Other ? FindServerCharacter(*Other) : nullptr };
					auto* Projectiles{ Shooter ? Shooter->GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() : nullptr };
					if (!Target || !Projectiles || !Reticle) { break; }
					Test.TestEqual(TEXT("No previous marker"), Reticle->GetReticleFeedback().HitMarkerOpacity, 0.f);
					FProjectileImpactEvent Impact;
					Impact.Instigator = Shooter;
					Impact.Hit = FHitResult{ Target, Cast<UPrimitiveComponent>(Target->GetRootComponent()),
						Target->GetActorLocation(), FVector::UpVector };
					Projectiles->OnAnyProjectileImpactNative.Broadcast(Impact);
					Next(EPhase::NetworkHit, TEXT("server confirmation on the shooter's HUD"));
					break;
				}
				Key(EKeys::S, true);
				Next(EPhase::BackToWall, TEXT("rear wall camera collision"));
				break;
			case EPhase::NetworkHit:
			{
				if (!Reticle || Reticle->GetReticleFeedback().HitMarkerOpacity <= 0.f) { break; }
				Test.TestFalse(TEXT("Operator hit is normal"), Reticle->GetReticleFeedback().bCriticalHit);
				const auto* Other{ FindPlayer(true, Player.Get()) };
				auto* Pawn{ Other ? Other->GetCharacter() : nullptr };
				const auto* Inventory{ Pawn ? Pawn->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
				const auto* OtherHUD{ Pawn ? UEquipmentHUDSubsystem::GetForPawn(Pawn) : nullptr };
				auto* OtherView{ OtherHUD && Inventory ? OtherHUD->FindViewModel(Inventory->GetSlotInstance(PrimarySlot)) : nullptr };
				if (Test.TestNotNull(TEXT("Other player's HUD"), OtherView))
				{
					OtherView->RefreshReticle();
					Test.TestEqual(TEXT("Only the shooter sees a hit marker"), OtherView->GetReticleFeedback().HitMarkerOpacity, 0.f);
				}
				End();
				break;
			}
			case EPhase::BackToWall:
			{
				Test.TestEqual(TEXT("Backing up with Shift keeps the ready FOV"), Camera->GetFOVAngle(), ReadyFov, .01f);
				const FVector Offset{ Camera->GetCameraLocation() - Character->GetActorLocation() };
				if (Distance >= ReadyDistance || Offset.Size2D() > 90.) { break; }
				Key(EKeys::S, false);
				Key(EKeys::LeftShift, false);
				Test.TestEqual(TEXT("A wall behind the player preserves shoulder clearance"),
					FVector::DotProduct(Offset, Character->GetActorRightVector()), RightOffset, 1.);
				Key(EKeys::W, true);
				Next(EPhase::ClearWall, TEXT("camera extending after leaving the rear wall"));
				break;
			}
			case EPhase::ClearWall:
				if (Distance < ReadyDistance - .1) { break; }
				Key(EKeys::W, false);
				CheckFollow(Distance);
				Test.TestEqual(TEXT("Leaving the wall preserves the shoulder"), LocalView.Y, RightOffset, .01);
				End();
				break;
			case EPhase::End: break;
			}
			return false;
		}

	private:
		enum class EPhase
		{
			Ready, Idle, Aim, CheckAim, ShootPlate, ConfirmHit, Spread, Release, Fade, OuterRing, NormalHit, PlaceFriendly, Friendly, Captured,
			CheckLeft, CheckRight, ExitAimLeft, CheckReturn, ReAim, Move, CheckMovement, EmptyCarbine, ConfirmCarbine, CarbineRefilled, Fire, CheckSwapKey, Cycle, Reload,
			Secondary, Primary, ScattergunAim, EmptyScattergun, ScattergunRefilled, ResumeAim, CheckResumedAim,
			ReleaseDuringSwap, CheckReleasedSwap, Finish, Run, Sprint, AimFromSprint, ResumeSprint, ReleaseSprint, Settle,
			NetworkHit, BackToWall, ClearWall, End
		};
		FAutomationTestBase& Test;
		bool bNetwork;
		bool bReticle;
		EPhase Phase{};
		TWeakObjectPtr<APlayerController> Player;
		TWeakObjectPtr<UMaterialInstanceDynamic> ReticleMaterial;
		FDelegateHandle ViewTargetChanged;
		double Deadline{ FPlatformTime::Seconds() + 60 };
		FString WaitingFor{ TEXT("PIE, loadout and initial weapon mounts") };
		const FGameplayTag PrimarySlot{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Slot.Primary")) };
		const FGameplayTag SecondarySlot{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Slot.Secondary")) };
		const FGameplayTag Magazine{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Resource.Magazine")) };
		const FGameplayTag Hand{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.WieldingPoint.Hand")) };
		const FGameplayTag Back{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.HolsterPoint.Back")) };
		const FGameplayTag Sprinting{ FGameplayTag::RequestGameplayTag(TEXT("State.Range.Sprinting")) };
		const FKey Movement[4]{ EKeys::W, EKeys::S, EKeys::D, EKeys::A };
		FKey Tapped;
		uint32 Direction{};
		int32 ShellPresses{};
		bool bMoved{};
		bool bSawRecoil{};
		FVector Origin{};
		double PhaseStart{};
		float ReadyFov{};
		double ReadyPitch{};
		double ReadyYaw{};
		float AimingFov{};
		double AimingHeight{};
		double AimingPitch{};
		double ReadyDistance{};
		double RightOffset{};
		FVector AimPoint{};
		int32 Trigger{ INDEX_NONE };
		int32 InitialMode{};
		float Full{};
		bool bSawChamber{};
		bool bSawMagOut{};

		[[nodiscard]] bool CheckAimState(const UEquipmentInstance& Weapon, bool bActive) const
		{
			if (!AimMatches(*Player->GetCharacter(), Weapon, bActive)) { return false; }
			if (!bNetwork) { return true; }
			const auto* Server{ FindServerCharacter(*Player) };
			const auto* Inventory{ Server ? Server->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
			const auto* Source{ Inventory ? Inventory->GetSlotInstance(Weapon.GetSlotTag()) : nullptr };
			return Source && AimMatches(*Server, *Source, bActive);
		}

		[[nodiscard]] bool SprintMatches(const ACharacter& Character, bool bActive) const
		{
			const auto Matches{ [&](const ACharacter& Pawn)
			{
				const auto* Abilities{ Pawn.FindComponentByClass<UAbilitySystemComponent>() };
				return Abilities && Abilities->HasMatchingGameplayTag(Sprinting) == bActive
					&& (bActive ? (Pawn.GetCharacterMovement()->MaxWalkSpeed == 680.f && Pawn.GetVelocity().Size2D() > 650.)
						: Pawn.GetCharacterMovement()->MaxWalkSpeed <= 480.f);
			} };
			if (!Matches(Character)) { return false; }
			if (!bNetwork) { return true; }
			const auto* Server{ FindServerCharacter(*Player) };
			return Server && Matches(*Server);
		}

		void CheckCarbine(UEquipmentInstance& Carbine, int32 Rounds, int32 Chambered) const
		{
			FEquipmentChamberInfo Info;
			Test.TestTrue(TEXT("Carbine chamber is enabled"), UEquipmentGlobalSystem_Resource::QueryEquipmentChambers(&Carbine, Magazine, Info));
			Test.TestEqual(TEXT("Carbine magazine rounds"), Info.MagazineRounds, Rounds);
			Test.TestEqual(TEXT("Carbine chambered rounds"), Info.ChamberedRounds, Chambered);
		}

		void CheckEmptyMagazine(FGameplayTag Slot) const
		{
			const auto* Authority{ bNetwork ? FindServerCharacter(*Player) : Player->GetCharacter() };
			const auto* Inventory{ Authority ? Authority->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
			const auto* Weapon{ Inventory ? Inventory->GetSlotInstance(Slot) : nullptr };
			FEquipmentResourceQuery Info;
			Test.TestTrue(TEXT("Authority spent the last round before requesting reload"),
				Weapon && Weapon->QueryResourceInfo(Magazine, Info) && Info.CurrentAmount == 0.f);
		}

		void CheckFollow(double Distance) const
		{
			Test.TestEqual(TEXT("Forward movement keeps the camera at its ready distance"), Distance, ReadyDistance, .1);
		}

		void CheckHitChannel(const UEquipmentInstance& Weapon) const
		{
			const auto* Settings{ Weapon.FindEffectiveComponentInPartition<FEquipmentComponent_HUD>() };
			Test.TestTrue(TEXT("Weapon selects range hit notifications"), Settings
				&& Settings->HitConfirmMessage == FGameplayTag::RequestGameplayTag(TEXT("Message.Range.HitConfirmed")));
		}

		static void CaptureReticle(const TCHAR* Name)
		{
			if (FApp::CanEverRender() && FParse::Param(FCommandLine::Get(), TEXT("RangeReticleScreenshots")))
			{
				FScreenshotRequest::RequestScreenshot(Name, true, false);
			}
		}

		void CheckSightline(const APlayerCameraManager& Camera) const
		{
			if (!bNetwork)
			{
				Test.TestTrue(TEXT("Camera transition leaves the plate under the reticle"),
					FMath::PointDistToLine(AimPoint, Camera.GetCameraRotation().Vector(), Camera.GetCameraLocation()) < 1.);
			}
		}

		void Next(EPhase Step, const TCHAR* Description)
		{
			Phase = Step;
			PhaseStart = Player.IsValid() ? Player->GetWorld()->GetTimeSeconds() : 0.;
			WaitingFor = Description;
			Deadline = FPlatformTime::Seconds() + 12;
		}

		void Key(const FKey& Button, bool bDown) const
		{
			SendRangeKey(*Player, Button, bDown);
		}

		void Tap(const FKey& Button, EPhase Step, const TCHAR* Description)
		{
			Tapped = Button;
			Key(Button, true);
			Next(Step, Description);
		}

		void End()
		{
			if (bNetwork)
			{
				// A server-side handoff to the controller sends ClientSetViewTarget, even during teardown.
				ViewTargetChanged = FGameDelegates::Get().GetViewTargetChangedDelegate().AddLambda(
					[this](APlayerController* Controller, AActor*, AActor* NewTarget)
					{
						const auto* World{ Controller->GetWorld() };
						if (World && World->WorldType == EWorldType::PIE && World->bIsTearingDown
							&& World->GetNetMode() == NM_DedicatedServer && NewTarget == Controller)
						{
							Test.AddError(TEXT("Server reassigned the view to a controller during shutdown"));
						}
					});
			}
			GEditor->RequestEndPlayMap();
			Next(EPhase::End, TEXT("PIE shutdown"));
		}
	};

	// Drive the same input bindings as a player. Only reposition between bays and target lanes.
	class FRangeWallRun final : public IAutomationLatentCommand
	{
	public:
		FRangeWallRun(FAutomationTestBase& InTest, bool bInNetwork)
			: Test{ InTest }, bNetwork{ bInNetwork } {}

		virtual ~FRangeWallRun() override
		{
			if (auto* Subsystem{ Projectiles.Get() }) Subsystem->OnAnyProjectileImpactNative.Remove(Listener);
		}

		virtual bool Update() override
		{
			if (Phase == EStep::End && !GEditor->IsPlaySessionInProgress())
			{
				Test.TestEqual(TEXT("Closing the range restores the projectile registry"),
					UProjectileNetConfigRegistry::GetDefaultRegistry()->RegisteredConfigs.Num(), InitialConfigCount);
				return true;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test.AddError(FString::Printf(TEXT("Equipment wall timed out on %s waiting for %s"), Names[Bay], *Waiting));
				if (Phase == EStep::End) return true;
				End();
				return false;
			}
			if (Phase == EStep::End) return false;
			if (!Player.IsValid()) Player = FindPlayer(bNetwork);
			auto* Pawn{ Player.IsValid() ? Player->GetCharacter() : nullptr };
			if (!Pawn || !Pawn->InputComponent || (bNetwork && Player->AcknowledgedPawn != Pawn)) return false;
			if (Tapped.IsValid())
			{
				SendRangeKey(*Player, Tapped, false);
				Tapped = {};
				return false;
			}

			auto* Server{ bNetwork ? FindServerCharacter(*Player) : Pawn };
			auto* Inventory{ Pawn->FindComponentByClass<UEquipmentManagerComponent>() };
			auto* Authority{ Server ? Server->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
			if (!Inventory || !Authority) return false;
			auto* Held{ Inventory->GetSlotInstance(Slot) };
			auto* Other{ Inventory->GetSlotInstance(Slot == Primary ? Secondary : Primary) };
			auto* ServerHeld{ Authority->GetSlotInstance(Slot) };
			if (!Held || !Other || !ServerHeld || !Held->IsReadyForUse() || !ServerHeld->IsReadyForUse()
				|| !Held->GetDefinition() || Held->GetDefinition() != ServerHeld->GetDefinition()
				|| !Mounted(*Inventory, *Held, Hand) || !Mounted(*Inventory, *Other, Back)) return false;
			FEquipmentResourceQuery Ammo;
			if (!Held->QueryResourceInfo(Magazine, Ammo)) return false;
			const double Elapsed{ Pawn->GetWorld()->GetTimeSeconds() - Start };
			const FName Name{ Held->GetDefinition()->GetFName() };

			switch (Phase)
			{
			case EStep::Ready:
				Projectiles = Server->GetWorld()->GetSubsystem<UProjectileWorldSubsystem>();
				if (!Projectiles.IsValid()) break;
				Listener = Projectiles->OnAnyProjectileImpactNative.AddLambda([this, Server](const FProjectileImpactEvent& Hit)
				{
					// Keep the first plate. A continuous beam can reach the next plate as the first falls.
					if (!Hit.bAuthoritative || Hit.Instigator.Get() != Server || LastHit.IsSet() || Bay >= 5) return;
					const auto* Target{ Hit.Hit.GetActor() };
					if (!Target) return;
					for (auto* Part : TInlineComponentArray<USceneComponent*>{ Target })
					{
						if (Part->GetFName() == TEXT("Plate"))
						{
							if (Bay == 4 && Slot == Secondary && Part != Plate.Get()) continue;
							Plate = Part;
							LastHit = Hit.ImpactType;
						}
					}
				});
				Position(*Pawn, *Server, { -40., 35., 98. }, { -1., 180., 0. });
				Next(EStep::ViewWall, TEXT("a view of the whole wall"));
				break;

			case EStep::ViewWall:
				if (Elapsed < 1.5) break;
				Capture(TEXT("RangeWall"));
				Tap(EKeys::F);
				Next(EStep::TooFar, TEXT("out-of-reach F"));
				break;
			case EStep::TooFar:
				if (Elapsed < .2) break;
				Test.TestEqual(TEXT("Cannot take equipment from the firing line"), Name, FName{ Names[0] });
				VisitBay(*Pawn, *Server, 7);
				Next(EStep::Blocked, TEXT("the secondary-only scattergun with slot one active"));
				break;
			case EStep::Blocked:
				if (Elapsed < .3) break;
				BeforeSwap = Held;
				Tap(EKeys::F);
				Next(EStep::Unchanged, TEXT("a rejected selection"));
				break;
			case EStep::Unchanged:
				if (Elapsed < .3) break;
				Test.TestTrue(TEXT("An incompatible or already equipped weapon leaves the slot intact"), BeforeSwap.Get() == Held);
				if (Bay == 2) Test.TestTrue(TEXT("Selecting the same weapon does not refill it"), Ammo.CurrentAmount < Ammo.MaxCapacity);
				Next(EStep::Approach, TEXT("the primary slot"));
				break;
			case EStep::Approach:
				Stowed = Other;
				VisitBay(*Pawn, *Server, Bay);
				Next(EStep::Select, TEXT("the selected weapon bay"));
				break;
			case EStep::Select:
				if (Bay == 1 && Elapsed >= .34 && !bCapturedSelection)
				{
					bCapturedSelection = true;
					Capture(TEXT("RangeSelect"));
					break;
				}
				if (Elapsed < (Bay == 1 ? .6 : .22)) break;
				if (Bay == 1)
				{
					SendRangeKey(*Player, EKeys::RightMouseButton, true);
					Next(EStep::AimBeforeSwap, TEXT("aim before replacing the carbine at the wall"));
					break;
				}
				Tap(EKeys::F);
				Next(EStep::Swap, TEXT("F to equip and replicate both mounts"));
				break;
			case EStep::AimBeforeSwap:
				if (!AimMatches(*Pawn, *Held, true) || !AimMatches(*Server, *ServerHeld, true)) break;
				Tap(EKeys::F);
				Next(EStep::Swap, TEXT("replacing the weapon with RMB still held"));
				break;
			case EStep::Swap:
			{
				if (Name != FName{ Names[Bay] }) break;
				const auto* HUD{ UEquipmentHUDSubsystem::GetForPawn(Pawn) };
				if (!HUD || !HUD->FindViewModel(Held)) break;
				Test.TestTrue(TEXT("The other slot keeps the same instance"), Stowed.Get() == Other);
				Test.TestEqual(TEXT("New item is fully loaded"), Ammo.CurrentAmount, Ammo.MaxCapacity);
				if (Bay == 6 || Bay == 7)
				{
					Test.TestTrue(TEXT("The previous area survives replacing its launcher"), Area.IsValid() && Area->IsAreaActive());
				}
				if (bNetwork)
				{
					const auto* Observer{ FindPlayer(true, Player.Get()) };
					const auto* Peer{ Observer ? Observer->GetCharacter() : nullptr };
					auto* PeerInventory{ Peer ? Peer->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
					const auto* PeerWeapon{ PeerInventory ? PeerInventory->GetSlotInstance(Primary) : nullptr };
					Test.TestTrue(TEXT("F leaves the second player on their own carbine"),
						PeerWeapon && PeerWeapon->GetDefinition() && PeerWeapon->GetDefinition()->GetFName() == Names[0]);
				}
				if (Bay == 0) { End(); break; }
				if (Bay == 7)
				{
					Bay = 0;
					Slot = Primary;
					Tap(EKeys::One);
					Next(EStep::Approach, TEXT("return to primary"));
					break;
				}
				if (Bay != 1) SendRangeKey(*Player, EKeys::RightMouseButton, true);
				Next(EStep::CheckAim, TEXT("wall weapon aim on owner and authority"));
				break;
			}
			case EStep::CheckAim:
				if (Elapsed < .35 || !AimMatches(*Pawn, *Held, true) || !AimMatches(*Server, *ServerHeld, true)) break;
				Test.TestEqual(TEXT("Wall weapon uses the range aim view"), Player->PlayerCameraManager->GetFOVAngle(), 54.f, .01f);
				SendRangeKey(*Player, EKeys::RightMouseButton, false);
				Next(EStep::ReleaseAim, TEXT("release aim before moving to the lane"));
				break;
			case EStep::ReleaseAim:
			{
				if (Elapsed < .45 || !AimMatches(*Pawn, *Held, false) || !AimMatches(*Server, *ServerHeld, false)) break;
				const double Y{ Bay == 2 || Bay == 6 ? 820. : -745. };
				Position(*Pawn, *Server, { 0., Y, 98. }, { Bay >= 5 ? -5.9 : 0., 0., 0. });
				// Prime the repair drill using the flamethrower in the other slot.
				if (Bay == 4)
				{
					Slot = Primary;
					Tap(EKeys::One);
				}
				Next(EStep::Aim, TEXT("pointing down range"));
				break;
			}
			case EStep::Aim:
				if (Elapsed < .35) break;
				LastHit.Reset();
				SendRangeKey(*Player, EKeys::LeftMouseButton, true);
				Next(EStep::Fire, TEXT("firing the sample weapon"));
				break;
			case EStep::Fire:
			{
				const bool bPrime{ Bay == 4 && Slot == Primary };
				if (!bPrime && Elapsed >= .48 && CapturedBay != Bay && Bay < 5)
				{
					CapturedBay = Bay;
					Capture(Names[Bay]);
					break;
				}
				if (Elapsed < (bPrime ? .34 : .65) || Ammo.CurrentAmount >= Ammo.MaxCapacity) break;
				if (Bay < 5)
				{
					const auto Expected{ Bay == 1 ? EProjectileImpactType::BeamPulse
						: Bay == 2 ? EProjectileImpactType::WaterPulse : EProjectileImpactType::SprayPulse };
					if (!LastHit.IsSet() || LastHit.GetValue() != Expected || !Plate.IsValid()) break;
					Test.TestTrue(TEXT("Continuous fire consumes multiple pulses"), Ammo.CurrentAmount <= Ammo.MaxCapacity - 2.f);
					if (Bay == 2) RightPlate = Plate;
					if (bPrime)
					{
						if (FMath::Abs(Plate->GetRelativeRotation().Pitch) < 45.) break;
						SendRangeKey(*Player, EKeys::LeftMouseButton, false);
						Slot = Secondary;
						Tap(EKeys::Two);
						Next(EStep::Repair, TEXT("drawing the healing spray"));
						break;
					}
					if (Bay == 4) Test.TestTrue(TEXT("Healing raises a fallen plate early"), Plate->GetRelativeRotation().IsNearlyZero());
					else Test.TestTrue(FString::Printf(TEXT("%s knocks down a plate"), Names[Bay]),
						FMath::Abs(Plate->GetRelativeRotation().Pitch) > 30.);
				}
				else
				{
					bool bFound{};
					for (TActorIterator<AProjectileAreaEffect> It{ Pawn->GetWorld() }; It; ++It)
					{
						if (It->IsAreaActive() && It->Settings.Shape == (Bay == 5 ? EProjectileAreaShape::Cylinder : EProjectileAreaShape::Sphere))
						{
							Area = *It;
							bFound = true;
							break;
						}
					}
					if (!bFound) break;
					InitialRadius = Area->GetAreaExtent().X;
					Test.TestEqual(TEXT("One canister per press"), Ammo.CurrentAmount, Ammo.MaxCapacity - 1.f);
				}
				if (Bay >= 5) Capture(Names[Bay]);
				AtRelease = Ammo.CurrentAmount;
				SendRangeKey(*Player, EKeys::LeftMouseButton, false);
				Next(EStep::Released, TEXT("release and lingering effects"));
				break;
			}
			case EStep::Repair:
				Test.TestTrue(TEXT("Plate is down before healing"), Plate.IsValid() && FMath::Abs(Plate->GetRelativeRotation().Pitch) > 30.);
				LastHit.Reset();
				SendRangeKey(*Player, EKeys::LeftMouseButton, true);
				Next(EStep::Fire, TEXT("a restorative spray pulse"));
				break;
			case EStep::Released:
			{
				if (Elapsed < (Bay < 5 ? .3 : .8)) break;
				FEquipmentResourceQuery ServerAmmo;
				if (!ServerHeld->QueryResourceInfo(Magazine, ServerAmmo)) break;
				bool bEmitting{};
				for (TActorIterator<AProjectileBeam> It{ Server->GetWorld() }; It; ++It)
				{
					bEmitting |= It->IsEmitting();
				}
				if (bEmitting && Elapsed < 1.5) break;
				Test.TestFalse(FString::Printf(TEXT("%s release stops the active emitter"), Names[Bay]), bEmitting);
				Test.TestTrue(TEXT("Release stops charging for pulses"), ServerAmmo.CurrentAmount >= AtRelease - 1.f);
				if (Bay >= 5 && Test.TestTrue(TEXT("Area persists after release"), Area.IsValid() && Area->IsAreaActive()))
				{
					const double Radius{ Area->GetAreaExtent().X };
					Test.TestTrue(TEXT("Fire contracts and gas expands"), Bay == 5 ? Radius < InitialRadius : Radius > InitialRadius);
					const auto& Affected{ Bay == 5 ? Plate : RightPlate };
					Test.TestTrue(TEXT("An area pulse knocks down the nearby plate"), Affected.IsValid()
						&& FMath::Abs(Affected->GetRelativeRotation().Pitch) > 30.);
				}
				++Bay;
				if (Bay == 2)
				{
					VisitBay(*Pawn, *Server, 1);
					Next(EStep::Blocked, TEXT("the already equipped laser rifle"));
					break;
				}
				if (Bay == 4)
				{
					Slot = Secondary;
					Tap(EKeys::Two);
				}
				Next(EStep::Approach, TEXT("ready to try the next bay"));
				break;
			}
			case EStep::End: break;
			}
			return false;
		}

	private:
		enum class EStep : uint8
		{
			Ready, ViewWall, TooFar, Blocked, Unchanged, Approach, Select, AimBeforeSwap, Swap, CheckAim, ReleaseAim,
			Aim, Fire, Repair, Released, End
		};
		static constexpr const TCHAR* Names[]{ TEXT("ED_Carbine"), TEXT("ED_LaserRifle"), TEXT("ED_WaterGun"),
			TEXT("ED_Flamethrower"), TEXT("ED_HealingSpray"), TEXT("ED_FirePool"), TEXT("ED_PoisonGas"), TEXT("ED_Scattergun") };
		FAutomationTestBase& Test;
		bool bNetwork;
		const FGameplayTag Primary{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Slot.Primary")) };
		const FGameplayTag Secondary{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Slot.Secondary")) };
		const FGameplayTag Magazine{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Resource.Magazine")) };
		const FGameplayTag Hand{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.WieldingPoint.Hand")) };
		const FGameplayTag Back{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.HolsterPoint.Back")) };
		FGameplayTag Slot{ Primary };
		FKey Tapped;
		EStep Phase{};
		int32 Bay{ 1 };
		int32 CapturedBay{};
		const int32 InitialConfigCount{ UProjectileNetConfigRegistry::GetDefaultRegistry()->RegisteredConfigs.Num() };
		double InitialRadius{};
		bool bCapturedSelection{};
		float AtRelease{};
		double Start{};
		double Deadline{ FPlatformTime::Seconds() + 60. };
		FString Waiting{ TEXT("initial weapons and input") };
		TWeakObjectPtr<APlayerController> Player;
		TWeakObjectPtr<UEquipmentInstance> BeforeSwap;
		TWeakObjectPtr<UEquipmentInstance> Stowed;
		TWeakObjectPtr<UProjectileWorldSubsystem> Projectiles;
		TWeakObjectPtr<AProjectileAreaEffect> Area;
		TWeakObjectPtr<USceneComponent> Plate;
		TWeakObjectPtr<USceneComponent> RightPlate;
		TOptional<EProjectileImpactType> LastHit;
		FDelegateHandle Listener;

		void Tap(const FKey& Key)
		{
			SendRangeKey(*Player, Key, true);
			Tapped = Key;
		}

		void VisitBay(ACharacter& Pawn, ACharacter& Server, int32 Index) const
		{
			// Center the right shoulder camera on the display while standing 2.28 m from its face.
			Position(Pawn, Server, { -581., (3.5 - Index) * 134. + 35., 98. }, { -2., 180., 0. });
		}

		void Position(ACharacter& Pawn, ACharacter& Server, FVector Location, FRotator View) const
		{
			const FRotator Facing{ 0., View.Yaw, 0. };
			Test.TestTrue(TEXT("Place operator in the lane"), Server.TeleportTo(Location, Facing, false, true));
			if (&Pawn != &Server) Test.TestTrue(TEXT("Match client position"), Pawn.TeleportTo(Location, Facing, false, true));
			Player->SetControlRotation(View);
		}

		void Next(EStep Step, const TCHAR* Description)
		{
			Phase = Step;
			Start = Player.IsValid() ? Player->GetWorld()->GetTimeSeconds() : 0.;
			Deadline = FPlatformTime::Seconds() + 15.;
			Waiting = Description;
		}

		void Capture(const TCHAR* Name) const
		{
			FString Directory;
			if (!bNetwork && FApp::CanEverRender() && FParse::Value(FCommandLine::Get(), TEXT("RangeWallScreenshots="), Directory))
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Directory, FString{ Name } + TEXT(".png")), true, false,
					false, FIntRect{}, true);
			}
		}

		void End()
		{
			GEditor->RequestEndPlayMap();
			Next(EStep::End, TEXT("PIE shutdown"));
		}
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRangeControlsTest, "GameplaySample.Range.Controls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

void FRangeControlsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names.Add(TEXT("Standalone"));
	Names.Add(TEXT("DedicatedServer"));
	Names.Add(TEXT("Reticle"));
	Names.Add(TEXT("EquipmentWall"));
	Names.Add(TEXT("EquipmentWallDedicatedServer"));
	Commands = Names;
}

bool FRangeControlsTest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { return false; }
	const bool bNetwork{ Parameters.EndsWith(TEXT("DedicatedServer")) };
	auto* Settings{ NewObject<ULevelEditorPlaySettings>() };
	Settings->SetPlayNetMode(bNetwork ? PIE_Client : PIE_Standalone);
	Settings->SetRunUnderOneProcess(true);
	Settings->SetPlayNumberOfClients(bNetwork ? 2 : 1);
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.GlobalMapOverride = TEXT("/Game/_Game/Maps/L_TPSRange");
	GEditor->RequestPlaySession(Request);
	if (Parameters.StartsWith(TEXT("EquipmentWall")))
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<UE::GameplaySample::Tests::FRangeWallRun>(*this, bNetwork));
	}
	else
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<UE::GameplaySample::Tests::FRangeInputRun>(
			*this, bNetwork, Parameters == TEXT("Reticle")));
	}
	return true;
}
#endif
