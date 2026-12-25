#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystemComponent.h"
#include "CQTest.h"
#include "Components/BoxComponent.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "ProjectileNetManager.h"
#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Components/EquipmentComponent_HUD.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Sound.h"
#include "Components/PIENetworkComponent.h"
#include "Containers/ArrayView.h"
#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "EquipmentAttachmentTypes.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "CommonEquipmentProjectileWorldSubsystem.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentGlobalSystem_Projectile.h"
#include "MassEntityConfigAsset.h"
#include "EquipmentStatTypes.h"
#include "ProjectileGASTypes.h"
#include "ProjectileGASEffectTrait.h"
#include "Templates/Casts.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileBeam.h"
#include "ProjectileSpray.h"
#include "ProjectileWaterStream.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentReloadTracking.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentNetworkTestTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/PlayerController.h"
#include "GameplayAbilitySpec.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentHUDSubsystem.h"
#include "HUD/EquipmentHUDTypes.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "Sound/SoundWave.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Auto.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "ViewModels/EquipmentHUDViewModel.h"

namespace EquipmentNetworkTests
{
	struct FPeer : FBasePIENetworkComponentState
	{
		AEquipmentNetworkTestPawn* Pawn{ nullptr };
		TWeakObjectPtr<UEquipmentInstance> Original;

		struct FReloadLog
		{
			int32 IdleSyncs{};
			int32 Completed{};
			int32 Interrupted{};
			int64 Sequence{};
			bool bInvalid{};
			bool bWrongPool{};
			bool bWrongKey{};
		};
		TSharedPtr<FReloadLog> ReloadLog;

		void ObserveReload()
		{
			// PIE copies the initial peer state. Give each peer a separate event log.
			ReloadLog = MakeShared<FReloadLog>();
			Item()->OnEquipmentEventNative.AddLambda([Log = ReloadLog](UEquipmentInstance&, const FEquipmentEvent& Event)
			{
				const auto* Payload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
				if (Payload && Payload->EventType == EEquipmentReloadEventType::StateSync && !Payload->bIsReloading)
				{
					++Log->IdleSyncs;
				}
				if (!Payload || Payload->bPredicted || Payload->EventType == EEquipmentReloadEventType::StateSync)
				{
					return;
				}
				Log->bInvalid |= Payload->Sequence <= Log->Sequence || Payload->Run.StartSequence <= 0;
				Log->bWrongPool |= Payload->ResourceIdTag != Magazine;
				Log->bWrongKey |= Payload->Run.Request.ActivationId <= 0;
				Log->Sequence = Payload->Sequence;
				Log->Completed += Payload->EventType == EEquipmentReloadEventType::Completed;
				Log->Interrupted += Payload->EventType == EEquipmentReloadEventType::Interrupted;
			});
		}

		UEquipmentInstance* Item() const
		{
			return Pawn->Manager->GetSlotInstance(Slot);
		}

		UProjectileWorldSubsystem* Projectiles() const
		{
			return World->GetSubsystem<UProjectileWorldSubsystem>();
		}

		[[nodiscard]] AProjectileBeam* Beam() const
		{
			TActorIterator<AProjectileBeam> It{ World };
			return It ? *It : nullptr;
		}

		UCommonEquipmentProjectileWorldSubsystem* ProjectileService() const
		{
			return World->GetSubsystem<UCommonEquipmentProjectileWorldSubsystem>();
		}

		bool Occupied(EEquipmentSlotActivation Activation) const
		{
			const FEquipmentSlotEntry* Entry{ Pawn->Manager->GetSlotList().FindEntry(Slot) };
			return Entry && Entry->ActivationState == Activation && Entry->Instance && Entry->Instance->IsClientReady();
		}

		UEquipmentHUDViewModel* HUD() const
		{
			auto* Subsystem{ UEquipmentHUDSubsystem::GetForPawn(Pawn) };
			return Subsystem ? Subsystem->FindViewModel(Item()) : nullptr;
		}

		bool ReticleMatches(const UEquipmentHUDViewModel* Expected) const
		{
			const auto* Subsystem{ ULocalPlayer::GetSubsystem<UEquipmentHUDSubsystem>(World->GetFirstLocalPlayerFromController()) };
			if (!Subsystem)
			{
				return false;
			}
			TArray<FEquipmentHUDRegistration> Entries;
			Subsystem->GetLoadedRegistrationsForRole(EEquipmentHUDWidgetRole::Reticle, Entries);
			return Expected ? Entries.Num() == 1 && Entries[0].ViewModel == Expected && Entries[0].MatchesSource(Item())
				: Entries.IsEmpty();
		}

		const FGameplayAbilitySpec* Granted(UClass* Ability) const
		{
			const auto* Spec{ Pawn->Abilities->FindAbilitySpecFromClass(Ability) };
			const auto* Source{ Item() };
			return Spec && Source && UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*Pawn->Abilities, Spec->Handle) == Source ? Spec : nullptr;
		}

		bool ReadyAsOwner() const
		{
			if (!Pawn->Manager->IsPredictingOwnerClient()) { return false; }
			const auto* Model{ HUD() };
			return Model && ReticleMatches(Model)
				&& Pawn->GetPlayerState<AEquipmentNetworkTestPlayerState>()
				&& Granted(UEquipmentNetworkTestFire::StaticClass()) && Granted(UEquipmentNetworkTestReload::StaticClass());
		}

		const FComponentLocalState_Resource* Debits() const
		{
			const auto* Source{ Item() };
			return Source ? Source->FindStateForComponent<FEquipmentComponent_Resource, FComponentLocalState_Resource>() : nullptr;
		}

		bool Reconciled() const
		{
			return EquipmentNetworkTests::Reconciled(Item());
		}

		bool HasReconciledBalance(float Amount, int32 PaidShots, FEquipmentResourceOperation Receipt) const
		{
			return HasBalance(Amount, PaidShots, Receipt) && Reconciled();
		}

		bool ReloadActive() const
		{
			const auto* Spec{ Granted(UEquipmentNetworkTestReload::StaticClass()) };
			return Spec && Spec->IsActive();
		}

		bool HasBalance(float Amount, int32 PaidShots, FEquipmentResourceOperation Receipt = {}) const
		{
			return EquipmentNetworkTests::HasBalance(Item(), Amount, PaidShots, Receipt);
		}
	};

	// Hold only launch announcements and confirmations. Terminal hits use the real
	// reliable multicast so the test also covers receive-side RPC serialization.
	struct FTerminalFirstTransport final : IProjectileNetTransport
	{
		TWeakObjectPtr<UProjectileWorldSubsystem> ServerWorld;
		TArray<FProjectileNetLaunch> Launches;
		TArray<FProjectilePredictionAck> Acks;
		TArray<FProjectileNetTerminalEvent> Hits;

		void Restore()
		{
			if (ServerWorld.IsValid() && ServerWorld->GetNetTransportOverride() == this)
			{
				ServerWorld->SetNetTransportOverrideForTests(nullptr);
			}
		}

		virtual void SendServerLaunches(UProjectileNetComponent*, TConstArrayView<FProjectileNetLaunch>) override {}
		virtual void SendServerCommand(UProjectileNetComponent*, const FProjectileNetCommand&) override {}
		virtual void SendMulticastGuidanceChannels(AProjectileNetManager*, TConstArrayView<FProjectileNetGuidanceChannelUpdate>) override {}
		virtual void SendClientAcks(UProjectileNetComponent*, TConstArrayView<FProjectilePredictionAck> Batch) override
		{
			Acks.Append(Batch.GetData(), Batch.Num());
		}
		virtual void SendMulticastLaunches(AProjectileNetManager*, TConstArrayView<FProjectileNetLaunch> Batch) override
		{
			Launches.Append(Batch.GetData(), Batch.Num());
		}
		virtual void SendMulticastTerminalEvents(AProjectileNetManager* Manager, TConstArrayView<FProjectileNetTerminalEvent> Batch) override
		{
			TArray<FProjectileNetTerminalEvent> Events;
			Events.Append(Batch.GetData(), Batch.Num());
			Hits.Append(Events);
			Manager->Multicast_TerminalEvents(Events);
		}
	};

	NETWORK_TEST_CLASS(DedicatedServer, "GameplaySampleNet.Multiplayer")
	{
		FPIENetworkComponent<FPeer> Network{ TestRunner, TestCommandBuilder, bInitializing };
		FTerminalFirstTransport TerminalFirst;
		FDelegateHandle WorldInitHandle;
		FPacketSimulationSettings Packets;
		TArray<TWeakObjectPtr<APlayerController>> Controllers;
		TStrongObjectPtr<UEquipmentNetworkTestDefinition> Definition;
		FEquipmentResourceOperation Shot;
		int32 InitialPacketsLost{};
		int32 TriggerIndex{ INDEX_NONE };
		TStrongObjectPtr<UEquipmentNetworkTestDefinition> Underbarrel;
		FProjectileLaunchToken Token;
		uint32 NetworkBase{};
		uint16 ConfigIndex{ UProjectileNetConfigRegistry::InvalidConfigIndex };
		bool bRegistered{ false };

		BEFORE_EACH()
		{
			// CQTest duplicates one unsaved map for all peers. Its persistent level needs
			// a stable outer name for the generic driver's WorldSettings references.
			WorldInitHandle = FWorldDelegates::OnPreWorldInitialization.AddLambda(
				[](UWorld* World, const UWorld::InitializationValues)
				{
					if (World->WorldType == EWorldType::PIE)
					{
						World->bIsNameStableForNetworking = true;
					}
				});
			Packets.PktLag = 80;
			FNetworkComponentBuilder<FPeer>()
				.AsDedicatedServer()
				.WithClients(2)
				.WithGameInstanceClass(UGameInstance::StaticClass())
				.WithGameMode(AEquipmentNetworkTestGameMode::StaticClass())
				.WithPacketSimulationSettings(&Packets)
				.Build(Network);

			Network.SpawnAndReplicate<AEquipmentNetworkTestPawn, &FPeer::Pawn>()
				.ThenServer(TEXT("Possess the replicated pawn and equip a weapon"), [this](FPeer& Server)
				{
					ASSERT_THAT(IsTrue(Server.World->GetNetMode() == NM_DedicatedServer));
					for (UNetConnection* Connection : Server.ClientConnections)
					{
						ASSERT_THAT(IsNotNull(Connection->PlayerController.Get()));
						Controllers.Add(Connection->PlayerController.Get());
					}
					// The test pawn has no movement component. Clear the map spawn point on all peers.
					Server.Pawn->SetActorLocation(FVector(0., 0., 1000.));
					Controllers[0]->Possess(Server.Pawn);

					Definition.Reset(NewObject<UEquipmentNetworkTestDefinition>(GetTransientPackage()));
					Definition->Configure();
					TriggerIndex = Definition->FindComponentIndex<FEquipmentComponent_TriggerMode>();
					ASSERT_THAT(IsTrue(TriggerIndex != INDEX_NONE, TEXT("The fixture requires a trigger mode")));
					FDataValidationContext Validation;
					ASSERT_THAT(IsTrue(Definition->IsDataValid(Validation) == EDataValidationResult::Valid));
					bRegistered = Definition->RegisterForTest();
					ASSERT_THAT(IsTrue(bRegistered));
					ASSERT_THAT(IsTrue(UAssetManager::Get().GetPrimaryAssetObject(Definition->GetPrimaryAssetId()) == Definition.Get()));
					ASSERT_THAT(IsNotNull(Server.Pawn->Manager->AddEquipment({ Definition.Get(), Slot, true })));
					ASSERT_THAT(IsTrue(Server.HasBalance(2, 0)));
					ASSERT_THAT(IsNull(Server.HUD()));
				})
				.UntilClients(TEXT("Resolve the slot, definition, component states and owning GAS specs"), [](FPeer& Client)
				{
					return Client.Occupied(EEquipmentSlotActivation::Equipped) && Client.HasBalance(2, 0)
						&& (Client.ClientIndex != 0 || Client.ReadyAsOwner());
				})
				.ThenClients(TEXT("Check owner and simulated proxy isolation"), [this](FPeer& Client)
				{
					ASSERT_THAT(IsTrue(Client.World->GetNetMode() == NM_Client));
					ASSERT_THAT(IsTrue(Client.Item()->GetDefinition() == Definition.Get()));
					ASSERT_THAT(IsTrue(Client.Item()->GetOwningManager() == Client.Pawn->Manager));
					Client.Pawn->SetActorLocation(FVector(0., 0., 1000.));
					Client.Original = Client.Item();
					if (Client.ClientIndex == 0)
					{
						ASSERT_THAT(IsTrue(Client.Pawn->GetLocalRole() == ROLE_AutonomousProxy));
						ASSERT_THAT(IsNear(2.0f, Client.HUD()->GetCurrentResource(), 0.001f));
					}
					else
					{
						ASSERT_THAT(IsTrue(Client.Pawn->GetLocalRole() == ROLE_SimulatedProxy));
						ASSERT_THAT(IsNull(Client.Granted(UEquipmentNetworkTestFire::StaticClass())));
						ASSERT_THAT(IsNull(Client.HUD()));
						ASSERT_THAT(IsTrue(Client.ReticleMatches(nullptr)));
					}
				});
		}

		AFTER_EACH()
		{
			TerminalFirst.Restore();
			FWorldDelegates::OnPreWorldInitialization.Remove(WorldInitHandle);
			// Return the cameras while their net connections can still deliver view-target RPCs.
			for (const auto& Controller : Controllers)
			{
				if (Controller.IsValid())
				{
					Controller->UnPossess();
				}
			}
			if (bRegistered)
			{
				UAssetManager::Get().RemovePrimaryAssetType(Definition->GetPrimaryAssetId().PrimaryAssetType);
			}
			if (ConfigIndex != UProjectileNetConfigRegistry::InvalidConfigIndex)
			{
				UProjectileNetConfigRegistry::GetMutableDefaultRegistry()->ClearTransientConfigsForTests();
			}
			Definition.Reset();
		}

		AEquipmentNetworkTestPlayerState* PlayerState(int32 ControllerIndex) const
		{
			return Controllers[ControllerIndex]->GetPlayerState<AEquipmentNetworkTestPlayerState>();
		}

		void TransferToSecondController(FPeer& Server)
		{
			Controllers[0]->UnPossess();
			Controllers[1]->Possess(Server.Pawn);
		}

		void RecordLossBaseline()
		{
			Network.ThenServer([this](FPeer& Server)
			{
				InitialPacketsLost = Server.ClientConnections[0]->InTotalPacketsLost;
			});
		}

		TEST_METHOD(TriggerModeRecoversAfterPacketLoss)
		{
			RecordLossBaseline();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				Owner.World->GetNetDriver()->HandlePacketLossBurstCommand(300);
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->RequestSetTriggerMode(Owner.Item(), TriggerIndex, 1)));
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetEffectiveTriggerModeIndex(Owner.Item(), TriggerIndex) == 1));
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetLastAckedRequestId() == 0));
			})
			.UntilServer(TEXT("Detect a packet gap and receive the retried mode request"), [this](FPeer& Server)
			{
				return Server.ClientConnections[0]->InTotalPacketsLost > InitialPacketsLost
					&& Server.Pawn->Manager->GetLastAckedRequestId() == 1;
			})
			.UntilClients(TEXT("Both clients receive the authoritative mode and only the owner receives the acknowledgement"), [](FPeer& Client)
			{
				const auto* State{ Client.Item()->FindStateForComponent<FEquipmentComponent_TriggerMode, FComponentState_TriggerMode>() };
				return State && State->ActiveModeIndex == 1 && Client.Pawn->Manager->GetLastAckedRequestId() == (Client.ClientIndex == 0 ? 1 : 0);
			})
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RequestSetTriggerMode(Server.Item(), TriggerIndex, 0)));
			})
			.UntilClients(TEXT("The acknowledged prediction cannot hide a subsequent change"), [this](FPeer& Client)
			{
				return Client.Pawn->Manager->GetEffectiveTriggerModeIndex(Client.Item(), TriggerIndex) == 0;
			});
		}

		TEST_METHOD(NestedTriggerModeRequests)
		{
			const auto Modes{ MakeShared<TArray<int32>>() };
			Network.ThenServer([Modes](FPeer& Server)
			{
				Server.Pawn->Manager->OnTriggerModeChangedNative.AddLambda(
					[Modes](UEquipmentInstance&, int32, int32 Mode) { Modes->Add(Mode); });
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				auto* Manager{ Owner.Pawn->Manager.Get() };
				ASSERT_THAT(IsTrue(Manager->GetEffectiveTriggerModeIndex(Owner.Item(), TriggerIndex) == 0));
				bool bNested{};
				const auto Listener{ Manager->OnTriggerModeChangedNative.AddLambda(
					[Manager, &bNested](UEquipmentInstance& Item, int32 ComponentIndex, int32 Mode)
					{
						if (Mode == 1)
						{
							bNested = Manager->RequestSetTriggerMode(&Item, ComponentIndex, 0);
						}
					}) };
				const bool bFirst{ Manager->RequestSetTriggerMode(Owner.Item(), TriggerIndex, 1) };
				Manager->OnTriggerModeChangedNative.Remove(Listener);
				ASSERT_THAT(IsTrue(bFirst && bNested));
				ASSERT_THAT(IsTrue(Manager->GetEffectiveTriggerModeIndex(Owner.Item(), TriggerIndex) == 0));
			})
			.UntilClient(TEXT("Acknowledge the nested request"), 0, [](FPeer& Owner)
			{
				return Owner.Pawn->Manager->GetLastAckedRequestId() == 2;
			})
			.ThenServer(TEXT("Both mode switches arrived in order"), [this, Modes](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Modes->Num() == 2 && (*Modes)[0] == 1 && (*Modes)[1] == 0));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->GetEffectiveTriggerModeIndex(Server.Item(), TriggerIndex) == 0));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RequestSetTriggerMode(Server.Item(), TriggerIndex, 1)));
			})
			.UntilClients(TEXT("A later authority switch is visible with no stale prediction"), [this](FPeer& Client)
			{
				return Client.Pawn->Manager->GetEffectiveTriggerModeIndex(Client.Item(), TriggerIndex) == 1;
			});
		}

		TEST_METHOD(ReplacementRejectsInFlightCommands)
		{
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				Owner.Pawn->Manager->RequestRemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped);
				Owner.Pawn->Manager->RequestUnequipSlot(Slot);
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetPredictedOverlay().Contains(Slot)));
			})
			.ThenServer(TEXT("Replace the target before either reliable request arrives"), [this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.Occupied(EEquipmentSlotActivation::Equipped)));
				Server.Original = Server.Item();
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced)));
				ASSERT_THAT(IsNotNull(Server.Pawn->Manager->AddEquipment({ Definition.Get(), Slot, true })));
			})
			.UntilClient(TEXT("Receive rejection and owner-only acknowledgement"), 0, [](FPeer& Owner)
			{
				const auto& Rejection{ Owner.Pawn->Manager->GetLastRejection() };
				return Rejection.IsSet() && Rejection->RequestId != 0
					&& Rejection->RequestId == Owner.Pawn->Manager->GetLastAckedRequestId();
			})
			.ThenServer(TEXT("Both stale commands left the replacement equipped"), [this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.Occupied(EEquipmentSlotActivation::Equipped)));
				ASSERT_THAT(IsTrue(Server.Item() != Server.Original.Get()));
			})
			.UntilClients(TEXT("Resolve the replacement even when the definition and slot are unchanged"), [](FPeer& Client)
			{
				return Client.Occupied(EEquipmentSlotActivation::Equipped) && Client.Item() != Client.Original.Get()
					&& (Client.ClientIndex != 0 || Client.ReadyAsOwner());
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetLastRejection()->ReasonTag == EquipmentTags::RejectReason_InvalidInstance));
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetPredictedOverlay().IsEmpty()));
				Owner.Pawn->Manager->RequestUnequipSlot(Slot);
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetPredictedOverlay().Contains(Slot)));
			})
			.UntilClients(TEXT("Apply the next valid command and retire prediction"), [](FPeer& Client)
			{
				return Client.Occupied(EEquipmentSlotActivation::Slotted) && Client.Pawn->Manager->GetPredictedOverlay().IsEmpty()
					&& !Client.HUD() && Client.ReticleMatches(nullptr);
			})
			.ThenClient(1, [this](FPeer& Observer)
			{
				ASSERT_THAT(IsFalse(Observer.Pawn->Manager->GetLastRejection().IsSet()));
				ASSERT_THAT(IsTrue(Observer.Pawn->Manager->GetLastAckedRequestId() == 0));
			});
		}

		bool Activate(FPeer& Owner, const FGameplayAbilitySpec* Spec)
		{
			return Assert.IsNotNull(Spec, TEXT("Owner has the expected equipment grant"))
				&& Assert.IsTrue(Owner.Pawn->Abilities->TryActivateAbility(Spec->Handle), TEXT("Activate the granted ability on its owner"));
		}

		bool CapturePredictedShot(const FPeer& Owner)
		{
			const auto* State{ Owner.Debits() };
			if (!Assert.IsNotNull(State, TEXT("Owning client has local resource state"))
				|| !Assert.AreEqual(1, State->PendingPredictions.Num(), TEXT("Exactly one predicted equipment debit")))
			{
				return false;
			}
			Shot = State->PendingPredictions[0].Operation;
			return true;
		}

		void PredictShot(FPeer& Owner)
		{
			if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestFire::StaticClass()))) { return; }
			ASSERT_THAT(IsNotNull(Owner.HUD()));
			const auto* Trigger{ Owner.Item()->FindStateForComponent<FEquipmentComponent_TriggerMode, FComponentLocalState_TriggerMode>() };
			ASSERT_THAT(IsNotNull(Trigger));
			ASSERT_THAT(IsFalse(Trigger->Runtime.bTriggerHeld));
			ASSERT_THAT(IsTrue(Trigger->Runtime.NextTriggerTime > Trigger->Runtime.LastTriggerTime));
			if (!CapturePredictedShot(Owner)) { return; }
			ASSERT_THAT(IsTrue(Shot.IsAttempt()));
			FEquipmentShotSolution Preview;
			ASSERT_THAT(IsTrue(Owner.Item()->QueryNextShot(Preview)));
			ASSERT_THAT(AreEqual(1, Preview.ShotSequence));
			ASSERT_THAT(IsTrue(Owner.HasBalance(2, 0)));
			ASSERT_THAT(IsNear(1.0f, Owner.HUD()->GetCurrentResource(), 0.001f));
		}

		void CreateUnderbarrel(EEquipmentPartRole Role = EEquipmentPartRole::IndependentSubEquipment)
		{
			Underbarrel.Reset(NewObject<UEquipmentNetworkTestDefinition>());
			Underbarrel->PartRole = Role;
		}

		UEquipmentInstance* AttachUnderbarrel(FPeer& Server)
		{
			if (!Assert.IsTrue(Underbarrel->RegisterForTest(), TEXT("Register the underbarrel for client definition resolution")))
			{
				return nullptr;
			}
			FEquipmentAttachPartParams Attach;
			Attach.ParentInstance = Server.Item();
			Attach.AttachSlotTag = EquipmentTags::AttachSlot_Underbarrel;
			Attach.Definition = Underbarrel.Get();
			return Server.Pawn->Manager->AttachPartToEquipment(Attach);
		}

		TEST_METHOD(CustomSpatialStageFeedback)
		{
			// This editor module uses a native test stage registered by Common's runtime tests.
			const FGameplayTag Swing{ FGameplayTag::RequestGameplayTag(TEXT("Equipment.Stage.TestMeleeSwing"), false) };
			const FName Variant{ TEXT("Charged") };
			const FVector FirstOrigin{ 125., -40., 1010. };
			const FVector NextOrigin{ 145., -30., 1015. };
			struct FDelivery
			{
				FEquipmentLocalEvent Event;
				int32 ComponentIndex{};
			};
			struct FTrial
			{
				FEquipmentPresentationEventId FirstId;
				TArray<FDelivery> Received[2];
				FDelegateHandle Listeners[2];
				bool bAudioPlayback[2]{};
			};
			const auto Trial{ MakeShared<FTrial>() };
			Network.ThenServer(TEXT("Mount a spatial sound with a custom swing variant and a suppressed stage"),
				[this, Swing, Variant](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Swing.IsValid()));
				CreateUnderbarrel();
				auto& Audio{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>() };
				Audio.ComponentId = TEXT("Blade");
				auto& Entry{ Audio.Entries.Add(Swing) };
				Entry.Sound = NewObject<USoundWave>();
				Entry.bSpatial = true;
				Entry.Variants.Add(Variant, NewObject<USoundWave>());
				auto& Silent{ Audio.Entries.Add(EquipmentTags::Stage_DryTrigger.GetTag()) };
				Silent.Sound = NewObject<USoundWave>();
				Silent.bSpatial = true;

				auto* Preset{ NewObject<UEquipmentLocalSystemPreset>() };
				for (const FGameplayTag Stage : { Swing, EquipmentTags::Stage_DryTrigger.GetTag() })
				{
					auto& Step{ Preset->Steps.AddDefaulted_GetRef() };
					Step.StageTag = Stage;
					auto& Sound{ Step.System.InitializeAs<FEquipmentLocalSystem_Sound>() };
					Sound.SoundSelector.ComponentId = Audio.ComponentId;
					if (Stage == Swing) { Sound.VariantId = Variant; }
					else { Sound.bSuppress = true; }
				}
				Underbarrel->LocalSystemPreset = Preset;
				ASSERT_THAT(IsNotNull(AttachUnderbarrel(Server)));
			})
			.UntilClients(TEXT("Both peers have a fully attached stage source"), [this](FPeer& Client)
			{
				const auto* Part{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Part && Part->GetDefinition() == Underbarrel.Get() && Part->IsClientReady()
					&& Client.Item()->IsClientReady() && Client.Pawn->Manager->IsInstanceAttachedToLiveSlot(Part);
			})
			.ThenClients([Trial](FPeer& Client)
			{
				// Use the production RPC and integration, but never send an empty fixture wave to an audio device.
				Trial->bAudioPlayback[Client.ClientIndex] = Client.World->bAllowAudioPlayback;
				Client.World->bAllowAudioPlayback = false;
				auto* Part{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				Trial->Listeners[Client.ClientIndex] = Part->OnLocalSignal.AddLambda(
					[Trial, Index = Client.ClientIndex](const FEquipmentLocalEvent& Event, const FEquipmentLocalSignal& Signal)
					{
						if (Signal.SignalTag == EquipmentTags::Signal_Sound)
						{
							Trial->Received[Index].Add({ Event, Signal.Target.ComponentIndex });
						}
					});
			})
			.ThenServer(TEXT("Publish two stages, only one surviving the preset"), [this, Trial, Swing, FirstOrigin](FPeer& Server)
			{
				auto* Part{ Server.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				TArray<FEquipmentLocalEvent> Requests;
				const auto Handle{ Part->OnLocalSignal.AddLambda([&](const FEquipmentLocalEvent& Event, const FEquipmentLocalSignal& Signal)
				{
					if (!Event.bFromAuthority && Signal.SignalTag == EquipmentTags::Signal_Sound) { Requests.Add(Event); }
				}) };
				const bool bSuppressed{ Part->NotifyLocalStage(EquipmentTags::Stage_DryTrigger, {}, FirstOrigin, true) };
				const bool bEmitted{ Part->NotifyLocalStage(Swing, {}, FirstOrigin, true) };
				Part->OnLocalSignal.Remove(Handle);
				ASSERT_THAT(IsTrue(bSuppressed && bEmitted));
				ASSERT_THAT(AreEqual(1, Requests.Num()));
				ASSERT_THAT(IsTrue(Requests[0].StageTag == Swing));
				Trial->FirstId = Requests[0].EventId;
				ASSERT_THAT(IsTrue(Trial->FirstId.SourceSerial == Part->GetInstanceSerialId() && Trial->FirstId.EventSequence != 0));
				ASSERT_THAT(IsFalse(Trial->FirstId.CorrelatedOperation.IsAttempt()));
			})
			.UntilClients(TEXT("Confirmed swing reaches owner and simulated proxy"), [Trial](FPeer& Client)
			{
				return !Trial->Received[Client.ClientIndex].IsEmpty();
			})
			.ThenServer(TEXT("Replay the original RPC, then raise a distinct operation-free swing"),
				[this, Trial, Swing, Variant, FirstOrigin, NextOrigin](FPeer& Server)
			{
				auto* Part{ Server.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				Server.Pawn->Manager->MulticastStageFeedback(Part->GetRootInstance(), Part->GetInstanceSerialId(), 0, Swing,
					EquipmentTags::Signal_Sound, Variant, FirstOrigin, Trial->FirstId);
				ASSERT_THAT(IsTrue(Part->NotifyLocalStage(Swing, {}, NextOrigin, true)));
			})
			.UntilClients(TEXT("The second swing closes the replay window on both peers"), [Trial, NextOrigin](FPeer& Client)
			{
				const auto& Received{ Trial->Received[Client.ClientIndex] };
				return Received.ContainsByPredicate([NextOrigin](const FDelivery& Delivery) { return Delivery.Event.Origin == NextOrigin; });
			})
			.ThenClients([this, Trial, Swing, Variant, FirstOrigin, NextOrigin](FPeer& Client)
			{
				auto* Part{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				Part->OnLocalSignal.Remove(Trial->Listeners[Client.ClientIndex]);
				Client.World->bAllowAudioPlayback = Trial->bAudioPlayback[Client.ClientIndex];
				const auto& Received{ Trial->Received[Client.ClientIndex] };
				ASSERT_THAT(AreEqual(2, Received.Num(), TEXT("One delivery per swing, no replay and no suppressed cue")));
				for (const auto& Delivery : Received)
				{
					const auto& Event{ Delivery.Event };
					ASSERT_THAT(IsTrue(Delivery.ComponentIndex == 0 && Event.StageTag == Swing && Event.VariantId == Variant));
					ASSERT_THAT(IsTrue(Event.bFromAuthority && Event.bHasOrigin && !Event.EventId.CorrelatedOperation.IsAttempt()));
					ASSERT_THAT(IsTrue(Event.EventId.SourceSerial == Part->GetInstanceSerialId() && Event.EventId.EventSequence != 0));
				}
				ASSERT_THAT(IsTrue(Received[0].Event.Origin == FirstOrigin && Received[1].Event.Origin == NextOrigin));
				ASSERT_THAT(IsTrue(Received[0].Event.EventId.EventSequence == Trial->FirstId.EventSequence));
				ASSERT_THAT(IsTrue(Received[1].Event.EventId.EventSequence != Trial->FirstId.EventSequence));
				ASSERT_THAT(IsTrue(Client.HasBalance(2, 0) && Part->GetShotState().Sequence == 0));
			});
		}

		TEST_METHOD(SuppressorOverridesOnlyShotFeedback)
		{
			struct FFeedback
			{
				bool bAudio{};
				FDelegateHandle HostListener;
				FDelegateHandle TipListener;
				int32 Shots{};
				int32 Dry{};
				int32 Unexpected{};
			};
			const auto Results{ MakeShared<TArray<FFeedback>>() };
			Results->SetNum(2);
			Network.ThenServer([this](FPeer& Server)
			{
				CreateUnderbarrel();
				auto* Suppressor{ NewObject<UEquipmentNetworkTestDefinition>() };
				Suppressor->PartRole = EEquipmentPartRole::HostModifier;
				for (auto* Part : { Underbarrel.Get(), Suppressor })
				{
					auto& Sound{ Part->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>() };
					Sound.bOverridesHostComponent = Part == Suppressor;
					auto& Report{ Sound.Entries.Add(EquipmentTags::Stage_ShotFired.GetTag()) };
					Report.Sound = NewObject<USoundWave>();
					Report.bSpatial = true;
					if (Part != Suppressor)
					{
						auto& Dry{ Sound.Entries.Add(EquipmentTags::Stage_DryTrigger.GetTag()) };
						Dry.Sound = NewObject<USoundWave>();
						Dry.bSpatial = true;
					}
				}
				auto& Mount{ Underbarrel->AttachmentSlots.AddDefaulted_GetRef() };
				Mount.SlotTag = EquipmentTags::AttachSlot_Muzzle;
				Mount.DefaultPart = Suppressor;
				ASSERT_THAT(IsTrue(Suppressor->RegisterForTest()));
				ASSERT_THAT(IsNotNull(AttachUnderbarrel(Server)));
			})
			.UntilClients(TEXT("Both sound destinations committed"), [](FPeer& Client)
			{
				const auto* Host{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Host && Host->IsClientReady() && Host->FindAttachedPart(EquipmentTags::AttachSlot_Muzzle);
			})
			.ThenClients([Results](FPeer& Client)
			{
				auto* Host{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				auto* Tip{ Host->FindAttachedPart(EquipmentTags::AttachSlot_Muzzle) };
				auto& Result{ (*Results)[Client.ClientIndex] };
				Result.bAudio = Client.World->bAllowAudioPlayback;
				Client.World->bAllowAudioPlayback = false;
				const auto Observe{ [Results, Index = Client.ClientIndex, HostId = Host->GetInstanceSerialId(), TipId = Tip->GetInstanceSerialId()]
					(const FEquipmentLocalEvent& Event, const FEquipmentLocalSignal& Signal)
				{
					auto& Log{ (*Results)[Index] };
					if (Event.StageTag == EquipmentTags::Stage_ShotFired && Signal.Target.NodeSerialId == TipId
						&& Event.EventId.SourceSerial == HostId) { ++Log.Shots; }
					else if (Event.StageTag == EquipmentTags::Stage_DryTrigger && Signal.Target.NodeSerialId == HostId
						&& Event.EventId.SourceSerial == TipId) { ++Log.Dry; }
					else { ++Log.Unexpected; }
				} };
				Result.HostListener = Host->OnLocalSignal.AddLambda(Observe);
				Result.TipListener = Tip->OnLocalSignal.AddLambda(Observe);
			})
			.ThenServer([this](FPeer& Server)
			{
				auto* Host{ Server.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				auto* Tip{ Host->FindAttachedPart(EquipmentTags::AttachSlot_Muzzle) };
				ASSERT_THAT(IsTrue(Host->NotifyLocalStage(EquipmentTags::Stage_ShotFired)));
				ASSERT_THAT(IsTrue(Tip->NotifyLocalStage(EquipmentTags::Stage_DryTrigger)));
			})
			.UntilClients(TEXT("Suppressor report and host dry trigger"), [Results](FPeer& Client)
			{
				const auto& Log{ (*Results)[Client.ClientIndex] };
				return Log.Shots + Log.Dry + Log.Unexpected >= 2;
			})
			.ThenClients([this, Results](FPeer& Client)
			{
				const auto& Log{ (*Results)[Client.ClientIndex] };
				Client.World->bAllowAudioPlayback = Log.bAudio;
				auto* Host{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				Host->OnLocalSignal.Remove(Log.HostListener);
				Host->FindAttachedPart(EquipmentTags::AttachSlot_Muzzle)->OnLocalSignal.Remove(Log.TipListener);
				ASSERT_THAT(IsTrue(Log.Shots == 1 && Log.Dry == 1 && !Log.Unexpected));
			});
		}

		TEST_METHOD(ReplaceActiveChildDuringPacketLoss)
		{
			const auto LastSerial{ MakeShared<int32>(0) };
			Network.ThenServer([this](FPeer& Server)
			{
				CreateUnderbarrel();
				auto& Pool{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
				Pool.InitialAmount = Pool.MaxCapacity = 7.f;
				ASSERT_THAT(IsNotNull(AttachUnderbarrel(Server)));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RequestSetActiveModule(Server.Item(), EquipmentTags::AttachSlot_Underbarrel.GetTag())));
			})
			.UntilClients(TEXT("Both clients select the first module"), [](FPeer& Client)
			{
				return Client.Item()->IsClientReady() && Client.Item()->GetEffectiveActiveModuleInstance() != Client.Item();
			})
			.ThenServer([this, LastSerial](FPeer& Server)
			{
				auto* Manager{ Server.Pawn->Manager.Get() };
				Server.World->GetNetDriver()->HandlePacketLossBurstCommand(300);
				for (int32 I{}; I < 3; ++I)
				{
					auto* Next{ Manager->AttachPartToEquipment({ Server.Item(), EquipmentTags::AttachSlot_Underbarrel, Underbarrel.Get() }) };
					ASSERT_THAT(IsNotNull(Next));
					ASSERT_THAT(IsTrue(Next->CommitConsumeResource({})));
					Next->NotifyShotFired();
					*LastSerial = Next->GetInstanceSerialId();
				}
			})
			.UntilClients(TEXT("Coalesced mutations preserve the final paid child shot without selecting its path"), [LastSerial](FPeer& Client)
			{
				auto* Child{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				const auto* Ammo{ Child ? Child->FindStateForComponent<FEquipmentComponent_Resource, FComponentState_Resource>() : nullptr };
				return Client.Item()->IsClientReady() && Child && Child->IsClientReady() && Child->GetInstanceSerialId() == *LastSerial
					&& !Child->IsSupportedForNetworking() && Child->GetShotState().Sequence == 1 && Ammo && Ammo->ConsumeSequence == 1
					&& Client.Item()->GetEffectiveActiveModuleInstance() == Client.Item();
			});
		}

		TEST_METHOD(HotAttachPredictSwitchDetach)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				CreateUnderbarrel();
				Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AttachmentMesh>();
				auto& Ammo{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
				Ammo.MaxCapacity = Ammo.InitialAmount = 7.f;
				auto* Part{ AttachUnderbarrel(Server) };
				ASSERT_THAT(IsNotNull(Part));
				const auto* Visual{ Part->FindStateForComponent<FEquipmentComponent_AttachmentMesh, FComponentLocalState_AttachmentMesh>() };
				ASSERT_THAT(IsTrue(Visual && Visual->IsUninitialized()));
			})
			.UntilClients(TEXT("Child manifest and state settle on both peers"), [this](FPeer& Client)
			{
				const auto* Part{ Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Part && Part->GetDefinition() == Underbarrel.Get() && Part->IsClientReady()
					&& Client.Item()->IsClientReady() && Client.Pawn->Manager->IsInstanceAttachedToLiveSlot(Part);
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->RequestSetActiveModule(Owner.Item(), EquipmentTags::AttachSlot_Underbarrel.GetTag())));
				ASSERT_THAT(IsNear(7.f, Owner.HUD()->GetCurrentResource(), .001f));
			})
			.UntilClients(TEXT("Owner and observer converge on active child"), [](FPeer& Client)
			{
				return Client.Item()->GetEffectiveActiveModuleInstance() != Client.Item()
					&& (Client.ClientIndex || Client.Pawn->Manager->GetLastAckedRequestId() != 0);
			})
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->DetachPartFromEquipment(Server.Item(), EquipmentTags::AttachSlot_Underbarrel)));
			})
			.UntilClients(TEXT("Child removed and HUD rebound to rifle"), [](FPeer& Client)
			{
				return Client.Item()->IsClientReady() && !Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel)
					&& Client.Item()->GetEffectiveActiveModuleInstance() == Client.Item()
					&& (Client.ClientIndex || (Client.HUD() && Client.HUD()->GetCurrentResource() == 2.f));
			});
		}

		void PrepareProjectiles()
		{
			Network.ThenServer([this](FPeer& Server)
			{
				auto* Projectiles{ Server.Projectiles() };
				ASSERT_THAT(IsNotNull(Projectiles->GetOrSpawnNetManager()));
				const auto* Component{ Definition->FindComponent<FEquipmentComponent_Projectile>() };
				ConfigIndex = UProjectileNetConfigRegistry::GetMutableDefaultRegistry()->RegisterTransientConfigForTests(Component->Config);
				Token = { static_cast<uint32>(Server.Item()->GetInstanceSerialId()), 83, 1, 8 };
			})
			.UntilClients(TEXT("Projectile manager and owner RPC endpoint are ready"), [](FPeer& Client)
			{
				auto* Projectiles{ Client.Projectiles() };
				return Projectiles->GetNetManager() && Projectiles->GetLocalOwnerPlayerIndex()
					&& (Client.ClientIndex || Client.Granted(UEquipmentNetworkProjectileFire::StaticClass()));
			});
		}

		TEST_METHOD(PersistentArea)
		{
			const FVector Center{ 145.0, 80.0, 210.0 };
			Network.ThenServer([this, Center](FPeer& Server)
			{
				FProjectileAreaConfigSharedFragment Config;
				Config.Settings.Shape = EProjectileAreaShape::Sphere;
				Config.Settings.Duration = 1.5f;
				Config.Settings.Radius = 120.f;
				Config.Settings.EndScale = 2.f;
				FProjectileLaunchRequest Source;
				Source.Origin = Center;
				Source.Instigator = Server.Pawn;
				ASSERT_THAT(IsNotNull(AProjectileAreaEffect::Create(*Server.World, Source, Config)));
			})
			.UntilClients(TEXT("Both clients see the expanding gas at the server position"), [Center](FPeer& Client)
			{
				TActorIterator<AProjectileAreaEffect> Area{ Client.World };
				return Area && Area->IsAreaActive() && !Area->HasAuthority()
					&& Area->GetActorLocation().Equals(Center, 1.0) && Area->Settings.Shape == EProjectileAreaShape::Sphere
					&& Area->GetAreaExtent().X > 130.0 && Area->GetAreaExtent().X <= 240.0;
			})
			.ThenClient(0, [this](FPeer& Client)
			{
				ASSERT_THAT(IsNull(AProjectileAreaEffect::Create(*Client.World, {}, {})));
			})
			.UntilServer(TEXT("Gas expires on the server"), [](FPeer& Server)
			{
				return !TActorIterator<AProjectileAreaEffect>{ Server.World };
			})
			.UntilClients(TEXT("Gas retires on both clients"), [](FPeer& Client)
			{
				return !TActorIterator<AProjectileAreaEffect>{ Client.World };
			});
		}

		TEST_METHOD(ContinuousBeam)
		{
			ExerciseHeldFire(nullptr);
		}

		TEST_METHOD(ContinuousWaterStream)
		{
			ExerciseHeldFire(AProjectileWaterStream::StaticClass());
		}

		TEST_METHOD(ContinuousSpray)
		{
			ExerciseHeldFire(AProjectileSpray::StaticClass());
		}

		void ExerciseHeldFire(TSubclassOf<AProjectileBeam> Class)
		{
			struct FBeamRun
			{
				TWeakObjectPtr<UEquipmentProjectileTestAttributes> Stats;
				TWeakObjectPtr<UEquipmentProjectileTestAttributes> SideStats;
				TWeakObjectPtr<AProjectileBeam> FirstBeam;
			};
			auto Run{ MakeShared<FBeamRun>() };
			const bool bSpray{ Class.Get() == AProjectileSpray::StaticClass() };
			Network.ThenServer([this, Run, Class, bSpray](FPeer& Server)
			{
				if (Class)
				{
					const auto* Spec{ Server.Granted(UEquipmentNetworkBeamFire::StaticClass()) };
					ASSERT_THAT(IsNotNull(Spec));
					auto* Ability{ Cast<UEquipmentNetworkBeamFire>(Spec->GetPrimaryInstance()) };
					ASSERT_THAT(IsNotNull(Ability));
					Ability->UseBeam(Class);
				}
				auto& Trigger{ Definition->Components[TriggerIndex].GetMutable<FEquipmentComponent_TriggerMode>() };
				Trigger.SupportedModes[0].InitializeAs<FTriggerMode_Auto>().RPM = 60.f;
				auto& Projectile{ Definition->Components[Definition->FindComponentIndex<FEquipmentComponent_Projectile>()]
					.GetMutable<FEquipmentComponent_Projectile>() };
				Projectile.PelletCount = 1;
				Projectile.ObstructionPolicy = EEquipmentProjectileObstructionPolicy::PullBack;
				FEquipmentShotSolution Aim;
				ASSERT_THAT(IsTrue(Server.Item()->QueryNextShot(Aim)));
				const auto SpawnTarget = [&Server](const FVector& Location)
				{
					auto* Target{ Server.World->SpawnActor<AEquipmentNetworkTestPawn>() };
					auto* Stats{ NewObject<UEquipmentProjectileTestAttributes>(Target) };
					Target->Abilities->AddSpawnedAttribute(Stats);
					auto* Box{ NewObject<UBoxComponent>(Target) };
					Box->InitBoxExtent(FVector{ 50.0 });
					Box->SetWorldLocation(Location);
					Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
					Box->SetCollisionResponseToAllChannels(ECR_Block);
					Box->RegisterComponent();
					return Stats;
				};
				Run->Stats = SpawnTarget(Aim.Origin + Aim.Direction * 400.0);
				if (bSpray)
				{
					FVector Side, Up;
					Aim.Direction.FindBestAxisVectors(Side, Up);
					Run->SideStats = SpawnTarget(Aim.Origin + Aim.Direction * 450.0 + Side * 125.0);
				}
			})
			.ThenClient(0, [this, Class](FPeer& Owner)
			{
				const auto* Spec{ Owner.Granted(UEquipmentNetworkBeamFire::StaticClass()) };
				ASSERT_THAT(IsNotNull(Spec));
				if (Class)
				{
					auto* Ability{ Cast<UEquipmentNetworkBeamFire>(Spec->GetPrimaryInstance()) };
					ASSERT_THAT(IsNotNull(Ability));
					Ability->UseBeam(Class);
				}
				if (!Activate(Owner, Spec)) return;
				if (!CapturePredictedShot(Owner)) return;
				ASSERT_THAT(IsNull(Owner.Beam()));
			})
			.UntilServer(TEXT("First payment starts a single beam"), [Run](FPeer& Server)
			{
				Run->FirstBeam = Server.Beam();
				return Run->FirstBeam.IsValid() && Server.HasBalance(1.5f, 1);
			})
			.UntilClients(TEXT("Both peers see the clipped beam through the second payment"), [Class, bSpray](FPeer& Client)
			{
				auto* Beam{ Client.Beam() };
				if (!Beam) return false;
				if (bSpray)
				{
					const auto* Spray{ Cast<AProjectileSpray>(Beam) };
					if (!Spray) return false;
					const auto Cone{ Spray->GetSprayCone() };
					const auto Tips{ Spray->GetSprayTips() };
					if (Tips.Num() != 19 || Cone.HalfAngleDeg != 20.f || Cone.Range <= 450.f
						|| FVector::Dist(Tips[0], Cone.Origin) >= 450.0 || FVector::Dist(Tips.Last(), Cone.Origin) <= 450.0) return false;
				}
				else if (Class)
				{
					const auto* Water{ Cast<AProjectileWaterStream>(Beam) };
					if (!Water) return false;
					const auto Path{ Water->GetWaterPath() };
					if (Path.Points.Num() < 3 || !Path.bHasSplash || Path.Pressure != 1.f) return false;
				}
				const auto Segment{ Beam->GetBeamSegment() };
				return Segment.bBlockingHit && FVector::Dist(Segment.Start, Segment.End) < 450.0 && Client.HasBalance(1, 2);
			})
			.ThenServer([this, Run](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Run->FirstBeam.IsValid() && Run->FirstBeam.Get() == Server.Beam()));
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				const auto* Spec{ Owner.Granted(UEquipmentNetworkBeamFire::StaticClass()) };
				ASSERT_THAT(IsNotNull(Spec));
				ASSERT_THAT(IsTrue(Spec->IsActive()));
				const auto Key{ Spec->GetPrimaryInstance()->GetCurrentActivationInfo().GetActivationPredictionKey() };
				Owner.Pawn->Abilities->InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Spec->Handle, Key);
			})
			.UntilServer(TEXT("Release retires the authoritative beam"), [](FPeer& Server) { return !Server.Beam(); })
			.ThenServer([this, Run, bSpray](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.HasBalance(1, 2, Shot)));
				ASSERT_THAT(IsTrue(Run->Stats.IsValid()));
				ASSERT_THAT(IsNear(20.f, Run->Stats->Damage.GetCurrentValue(), 0.001f));
				if (bSpray)
				{
					ASSERT_THAT(IsTrue(Run->SideStats.IsValid()));
					ASSERT_THAT(IsNear(20.f, Run->SideStats->Damage.GetCurrentValue(), 0.001f));
				}
				ASSERT_THAT(IsTrue(Server.Projectiles()->GetActiveContextCount() == 0));
			})
			.UntilClients(TEXT("Both peers remove the beam"), [](FPeer& Client) { return !Client.Beam(); });
		}

		TEST_METHOD(ProjectilePreflight)
		{
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkProjectileFire::StaticClass()))) { return; }
				ASSERT_THAT(IsTrue(Owner.Debits()->PendingPredictions.IsEmpty()));
				ASSERT_THAT(IsTrue(Owner.HasBalance(2, 0)));
				ASSERT_THAT(IsTrue(Owner.Projectiles()->GetActiveContextCount() == 0));
			})
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.HasBalance(2, 0)));
			});
		}

		TEST_METHOD(ChildProjectileFallbackSource)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				CreateUnderbarrel();
				auto* Child{ AttachUnderbarrel(Server) };
				ASSERT_THAT(IsNotNull(Child));
				// Hit the replicated pawn so both clients can inspect its active effect.
				auto* Box{ NewObject<UBoxComponent>(Server.Pawn) };
				Box->SetIsReplicated(true);
				Box->InitBoxExtent(FVector(5., 50., 50.));
				Box->SetWorldLocation(Server.Pawn->GetActorLocation());
				Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Box->SetCollisionResponseToAllChannels(ECR_Ignore);
				Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
				Box->RegisterComponent();
				auto* Config{ NewObject<UMassEntityConfigAsset>() };
				auto* Core{ NewObject<UProjectileCoreTrait>(Config) };
				Core->CoreConfig.TraceChannel = ECC_Camera;
				Config->GetMutableConfig().AddTrait(*Core);
				auto* Effects{ NewObject<UProjectileGASEffectTrait>(Config) };
				Effects->EffectConfig.ImpactEffectClass = UEquipmentNetworkSourceEffect::StaticClass();
				Config->GetMutableConfig().AddTrait(*Effects);
				FProjectileLaunchRequest Request;
				Request.Config = Config;
				Request.Origin = Box->GetComponentLocation() - FVector{ 100., 0., 0. };
				Request.Direction = FVector::ForwardVector;
				Request.SourceObject = Child;
				Request.NetworkSourceObject = Child->GetRootInstance();
				ASSERT_THAT(IsTrue(Server.Projectiles()->LaunchProjectile(Request).IsValid()));
			})
			.UntilClients(TEXT("The replicated fallback effect resolves the root on owner and observer"), [](FPeer& Client)
			{
				auto* ASC{ Client.Pawn->Abilities.Get() };
				for (const auto Handle : ASC->GetActiveEffects(FGameplayEffectQuery{}))
				{
					const auto* Effect{ ASC->GetActiveGameplayEffect(Handle) };
					if (Effect && Effect->Spec.Def == GetDefault<UEquipmentNetworkSourceEffect>())
					{
						return Effect->Spec.GetContext().GetSourceObject() == Client.Item()
							&& Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel);
					}
				}
				return false;
			});
		}

		TEST_METHOD(ChildGrantRetiresBeforeCleanup)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				auto* ASC{ Server.Pawn->Abilities.Get() };
				const auto Unmapped{ ASC->GiveAbility(FGameplayAbilitySpec{ UEquipmentNetworkCleanupAbility::StaticClass(), 1, INDEX_NONE, Server.Item() }) };
				ASSERT_THAT(IsTrue(Unmapped.IsValid() && !ASC->TryActivateAbility(Unmapped)));
				ASC->ClearAbility(Unmapped);
				CreateUnderbarrel();
				auto& Set{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Set.Abilities.Add({ UEquipmentNetworkCleanupAbility::StaticClass(), 1, {}, EEquipmentAbilityActivationPolicy::OnInputPressed, false });
				ASSERT_THAT(IsNotNull(AttachUnderbarrel(Server)));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RequestSetActiveModule(Server.Item(), EquipmentTags::AttachSlot_Underbarrel.GetTag())));
			})
			.UntilClient(TEXT("Owner receives the exact grant and selected child"), 0, [](FPeer& Owner)
			{
				auto* ASC{ Owner.Pawn->Abilities.Get() };
				const auto* Spec{ ASC->FindAbilitySpecFromClass(UEquipmentNetworkCleanupAbility::StaticClass()) };
				auto* Child{ Owner.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Spec && Child && Child == Owner.Item()->GetEffectiveActiveModuleInstance()
					&& UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Spec->Handle) == Child;
			})
			.ThenServer([this](FPeer& Server)
			{
				auto* ASC{ Server.Pawn->Abilities.Get() };
				auto* Child{ Server.Item()->GetEffectiveActiveModuleInstance() };
				auto* Spec{ ASC->FindAbilitySpecFromClass(UEquipmentNetworkCleanupAbility::StaticClass()) };
				ASSERT_THAT(IsNotNull(Spec));
				const auto Handle{ Spec->Handle };
				ASSERT_THAT(IsTrue(ASC->TryActivateAbility(Handle)));
				auto* Run{ Cast<UEquipmentNetworkCleanupAbility>(Spec->GetPrimaryInstance()) };
				ASSERT_THAT(IsNotNull(Run));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->DetachPartFromEquipment(Server.Item(), EquipmentTags::AttachSlot_Underbarrel)));
				ASSERT_THAT(IsTrue(!UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*ASC, Handle)
					&& Run->IsActive() && Run->GetEquipmentInstance() == Child));
				Run->Finish();
				ASSERT_THAT(IsTrue(!ASC->FindAbilitySpecFromHandle(Handle)));
			})
			.UntilClient(TEXT("Owner drops retired grant"), 0, [](FPeer& Owner)
			{
				return !Owner.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel)
					&& !Owner.Pawn->Abilities->FindAbilitySpecFromClass(UEquipmentNetworkCleanupAbility::StaticClass());
			});
		}

		TEST_METHOD(ProjectileGASShot)
		{
			PrepareProjectiles();
			Network.ThenServer([this](FPeer& Server)
			{
				CreateUnderbarrel(EEquipmentPartRole::HostModifier);
				auto& Mods{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_StatModifiers>().Modifiers };
				for (const auto Tag : { EquipmentTags::Stat_Projectile_Speed.GetTag(), EquipmentTags::Stat_Projectile_Damage.GetTag() })
				{
					auto& Mod{ Mods.AddDefaulted_GetRef() };
					Mod.StatTag = Tag;
					Mod.Operation = EEquipmentStatModOp::Multiply;
					Mod.Value = 1.5f;
				}
				ASSERT_THAT(IsNotNull(AttachUnderbarrel(Server)));
			})
			.UntilClients(TEXT("Modifier is live"), [](FPeer& Client)
			{
				return Client.Item()->IsClientReady() && Client.Item()->EvaluateStat(EquipmentTags::Stat_Projectile_Speed, 2.f) == 3.f;
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				FEquipmentTriggerParams Preview;
				Preview.Instance = Owner.Item();
				Preview.ShotOperation = { 55, 1, 1 };
				ASSERT_THAT(IsTrue(Owner.Item()->QueryNextShot(Preview.Shot)));
				ASSERT_THAT(IsTrue(Preview.Shot.SpreadAngle == 0.0f));
				ASSERT_THAT(IsFalse(Preview.Shot.Hit.bStartPenetrating));
				ASSERT_THAT(IsTrue(Preview.Shot.bValid));
				const auto* Component{ Owner.Item()->FindEffectiveComponentInPartition<FEquipmentComponent_Projectile>() };
				ASSERT_THAT(IsNotNull(Component));
				ASSERT_THAT(IsNotNull(UEquipmentGlobalSystem_Projectile::GetValidatedCore(*Component)));
				ASSERT_THAT(IsTrue(Owner.Projectiles()->CanLaunchPredictedProjectile(Component->Config, Owner.Pawn)));
				ASSERT_THAT(IsTrue(GetDefault<UEquipmentNetworkProjectileFire>()->CanExecuteResolvedShot(Preview)));
				Preview.Shot.bIsMuzzleObstructed = true;
				ASSERT_THAT(IsFalse(GetDefault<UEquipmentNetworkProjectileFire>()->CanExecuteResolvedShot(Preview)));
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkProjectileFire::StaticClass()))) { return; }
				if (!CapturePredictedShot(Owner)) { return; }
				Token.ActivationId = Shot.ActivationId;
				ASSERT_THAT(IsTrue(Owner.Projectiles()->GetActiveContextCount() == 8));
			})
			.UntilServer(TEXT("Match the autonomous shot to exactly one authoritative debit"), [this](FPeer& Server)
			{
				const auto* Record{ Server.ProjectileService()->FindRecord(Server.Pawn, Token) };
				if (!Record || Record->State != EAuthorizedShotState::ConsumedByClientRpc) return false;
				NetworkBase = Record->ConsumedFirstNetworkId;
				return Server.HasBalance(1, 1, Shot) && Server.Projectiles()->GetActiveContextCount() == 8;
			})
			.ThenServer([this](FPeer& Server)
			{
				const auto* Record{ Server.ProjectileService()->FindRecord(Server.Pawn, Token) };
				ASSERT_THAT(IsNotNull(Record));
				ASSERT_THAT(IsNear(4500.f, Record->Request.SpeedOverride, .01f));
				const auto* Payload{ Record->Request.CustomPayload.GetPtr<FProjectileGASPayload>() };
				ASSERT_THAT(IsNotNull(Payload));
				auto* Target{ Server.World->SpawnActor<AEquipmentNetworkTestPawn>() };
				auto* Stats{ NewObject<UEquipmentProjectileTestAttributes>(Target) };
				Target->Abilities->AddSpawnedAttribute(Stats);
				for (const auto& Spec : { Payload->ImpactEffectSpec, Payload->DetonationEffectSpec })
				{
					ASSERT_THAT(IsTrue(Spec.IsValid()));
					ASSERT_THAT(IsTrue(Spec.Data->GetContext().GetSourceObject() == Server.Item()));
					Target->Abilities->ApplyGameplayEffectSpecToSelf(*Spec.Data);
				}
				ASSERT_THAT(IsNear(30.f, Stats->Damage.GetCurrentValue(), .001f));
				Target->Destroy();
			})
			.UntilClients(TEXT("Confirm all predictions and expand all observer pellets"), [this](FPeer& Client)
			{
				auto* World{ Client.Projectiles() };
				return World->FindEntityByNetworkId(NetworkBase + 7).IsSet() && World->GetActiveContextCount() == 8
					&& Client.HasReconciledBalance(1, 1, Shot);
			});
		}

		void Credit(FPeer& Server)
		{
			const auto* Component{ Definition->FindComponent<FEquipmentComponent_Projectile>() };
			FProjectileLaunchRequest Request;
			Request.Config = Component->Config;
			Request.Instigator = Server.Pawn;
			Request.Token = Token;
			Request.Direction = FVector::ForwardVector;
			Request.Origin = FVector(0., 0., 200.);
			Request.SpreadSeed = 52;
			FEquipmentShotSolution Solution;
			Solution.SafeAnchor = Request.Origin;
			Solution.EffectiveSweepRadiusCm = 2.f;
			Solution.EffectiveTraceChannel = ECC_Camera;
			auto* Service{ Server.ProjectileService() };
			ASSERT_THAT(IsTrue(Service->RegisterShot(Request, Solution, *Component)));
			Service->AttemptsResolved(*Server.Item(), { static_cast<int32>(Token.ActivationId), 0, 1 });
		}

		TEST_METHOD(ProjectileDualBurstTerminalBeforeAck)
		{
			PrepareProjectiles();
			Network.ThenServer([this](FPeer& Server)
			{
				auto* Projectiles{ Server.Projectiles() };
				TerminalFirst.ServerWorld = Projectiles;
				Projectiles->SetNetTransportOverrideForTests(&TerminalFirst);
				auto* Wall{ Server.World->SpawnActor<AActor>() };
				auto* Box{ NewObject<UBoxComponent>(Wall) };
				Wall->SetRootComponent(Box);
				Box->InitBoxExtent(FVector(1., 100., 100.));
				Box->SetWorldLocation(FVector(40., 0., 1000.));
				Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Box->SetCollisionResponseToAllChannels(ECR_Ignore);
				Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
				Box->RegisterComponent();

				auto* Service{ Server.ProjectileService() };
				auto Component{ *Definition->FindComponent<FEquipmentComponent_Projectile>() };
				Component.PelletCount = 64;
				Component.MaxPoseOriginToleranceCm = 100.f;
				FEquipmentShotSolution ShotSolution;
				ShotSolution.SafeAnchor = FVector(0., 0., 1000.);
				ShotSolution.EffectiveSweepRadiusCm = 2.f;
				ShotSolution.EffectiveTraceChannel = ECC_Camera;
				FProjectileLaunchRequest Request;
				Request.Instigator = Server.Pawn;
				Request.Config = Component.Config;
				Request.Origin = ShotSolution.SafeAnchor;
				Request.Direction = FVector::ForwardVector;
				for (uint16 I{}; I < 6; ++I)
				{
					Request.Token = { Token.IssuerId + I / 3, Token.ActivationId, static_cast<uint16>(1 + I % 3), 64 };
					Request.SpreadSeed = 51 + I;
					ASSERT_THAT(IsTrue(Service->RegisterShot(Request, ShotSolution, Component)));
				}
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				auto* Projectiles{ Owner.Projectiles() };
				FProjectileLaunchRequest Request;
				Request.Instigator = Owner.Pawn;
				Request.Config = Definition->FindComponent<FEquipmentComponent_Projectile>()->Config;
				// In tolerance, but on the far side of a server-only wall.
				Request.Origin = FVector(75., 0., 1000.);
				Request.Direction = FVector::ForwardVector;
				for (uint16 I{}; I < 6; ++I)
				{
					Request.Token = { Token.IssuerId + I / 3, Token.ActivationId, static_cast<uint16>(1 + I % 3), 64 };
					Request.SpreadSeed = 51 + I;
					ASSERT_THAT(IsTrue(Projectiles->LaunchProjectileBatchTransactional(Request, 64, 2.f).IsValid()));
				}
				ASSERT_THAT(IsTrue(Projectiles->GetActiveContextCount() == 384));
			})
			.UntilServer(TEXT("All six authorized blocks hit the server wall"), [this](FPeer&)
			{
				return TerminalFirst.Hits.Num() >= 384 && TerminalFirst.Acks.Num() >= 6;
			})
			.ThenServer([this](FPeer&)
			{
				ASSERT_THAT(IsTrue(TerminalFirst.Launches.Num() == 6 && TerminalFirst.Acks.Num() == 6));
				ASSERT_THAT(IsTrue(TerminalFirst.Hits.Num() == 384));
				for (const auto& Ack : TerminalFirst.Acks)
				{
					ASSERT_THAT(IsTrue(Ack.bAccepted && Ack.PelletCount == 64 && Ack.ServerOrigin.X < 40.));
				}
				for (const auto& Hit : TerminalFirst.Hits)
				{
					ASSERT_THAT(IsTrue(Hit.OwnerPredictionId && Hit.EventType == EProjectileImpactType::TerminalHit
						&& Hit.Location.X > 30. && Hit.Location.X <= 41.));
				}
			})
			.UntilClients(TEXT("Shooter resolves every prediction and observer buffers all impacts"), [](FPeer& Client)
			{
				auto* Projectiles{ Client.Projectiles() };
				return Client.ClientIndex ? Projectiles->GetEarlyTerminalCount() == 384
					: Projectiles->GetTerminatedPredictionCount() == 384 && !Projectiles->GetActiveContextCount()
						&& Projectiles->GetPendingPredictionBlockCount() == 6 && !Projectiles->GetEarlyTerminalCount();
			})
			.ThenServer([this](FPeer&)
			{
				TerminalFirst.Restore();
				TerminalFirst.ServerWorld->GetNetManager()->Multicast_Launches(TerminalFirst.Launches);
				Controllers[0]->FindComponentByClass<UProjectileNetComponent>()->Client_ConfirmLaunches(TerminalFirst.Acks);
			})
			.UntilClients(TEXT("Late packets drain both peers without resurrecting any projectile"), [](FPeer& Client)
			{
				auto* Projectiles{ Client.Projectiles() };
				return !Projectiles->GetActiveContextCount() && !Projectiles->GetEarlyTerminalCount()
					&& !Projectiles->GetPendingPredictionBlockCount() && !Projectiles->GetTerminatedPredictionCount();
			});
		}

		TEST_METHOD(ProjectileClosedActivationFallback)
		{
			PrepareProjectiles();
			Network.ThenServer([this](FPeer& Server) { Credit(Server); })
			.UntilServer(TEXT("Spawn a missing client launch once after the deadline"), [this](FPeer& Server)
			{
				const auto* Record{ Server.ProjectileService()->FindRecord(Server.Pawn, Token) };
				if (!Record || Record->State != EAuthorizedShotState::SpawnedByServerFallback) return false;
				NetworkBase = Record->ConsumedFirstNetworkId;
				return Server.World->GetTimeSeconds() >= Record->CreatedServerTime + .4;
			})
			.ThenServer([this](FPeer& Server)
			{
				FProjectileNetLaunch Late;
				Late.ConfigIndex = ConfigIndex;
				Late.PredictionId = 202;
				Late.Token = Token;
				auto* Net{ Controllers[0]->FindComponentByClass<UProjectileNetComponent>() };
				Net->HandleServerLaunchProjectiles(MakeArrayView(&Late, 1));
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(202).IsValid()));
				ASSERT_THAT(IsTrue(Server.Projectiles()->GetActiveContextCount() == 8));
			})
			.UntilClients(TEXT("Fallback reaches shooter and observer"), [this](FPeer& Client)
			{
				auto* World{ Client.Projectiles() };
				return World->FindEntityByNetworkId(NetworkBase + 7).IsSet() && World->GetActiveContextCount() == 8;
			});
		}

		TEST_METHOD(ProjectileAuthorizationAndRetry)
		{
			PrepareProjectiles();
			Network.ThenServer([this](FPeer& Server)
			{
				auto* Net{ Controllers[0]->FindComponentByClass<UProjectileNetComponent>() };
				auto* World{ Server.Projectiles() };
				auto* Service{ Server.ProjectileService() };
				ASSERT_THAT(IsNotNull(Net));
				FProjectileNetLaunch Launch;
				Launch.ConfigIndex = ConfigIndex;
				Launch.PredictionId = 42;
				Launch.Token = Token;
				auto Send{ [&]() { Net->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1)); } };
				Send();
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(42).IsValid()));
				Credit(Server);
				ASSERT_THAT(IsTrue(Net->GetOwnedProjectile(49).IsValid()));
				Send();
				Launch.PredictionId = 50;
				Send();
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(50).IsValid()));
				ASSERT_THAT(IsTrue(World->GetActiveContextCount() == 8));
				++Token.ActivationId;
				Credit(Server);
				Launch.Token = Token;
				Launch.Token.PelletCount = 1;
				Send();
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(50).IsValid()));
				Launch.Token = Token;
				auto* Other{ NewObject<UMassEntityConfigAsset>(GetTransientPackage()) };
				auto* Trait{ NewObject<UProjectileCoreTrait>(Other) };
				Trait->NetConfig.bRequireExternalAuthorization = true;
				Trait->NetConfig.MaxPelletsPerShot = 8;
				Other->GetMutableConfig().AddTrait(*Trait);
				Launch.ConfigIndex = UProjectileNetConfigRegistry::GetMutableDefaultRegistry()->RegisterTransientConfigForTests(Other);
				Send();
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(50).IsValid()));
				Launch.ConfigIndex = ConfigIndex;
				Launch.PredictionId = 40;
				Send();
				ASSERT_THAT(IsFalse(Net->GetOwnedProjectile(40).IsValid()));
				Launch.PredictionId = 70;
				World->FailBatchAtPellet = 3;
				Send();
				World->FailBatchAtPellet = INDEX_NONE;
				ASSERT_THAT(IsTrue(World->GetActiveContextCount() == 8));
				ASSERT_THAT(IsTrue(Service->FindRecord(Server.Pawn, Token)->State == EAuthorizedShotState::PendingClientLaunch));
				Launch.PredictionId = 80;
				Send();
				ASSERT_THAT(IsTrue(Net->GetOwnedProjectile(87).IsValid()));
				ASSERT_THAT(IsTrue(World->GetActiveContextCount() == 16));
				++Launch.Token.ActivationId;
				Launch.PredictionId = 90;
				Send();
				Service->AttemptsResolved(*Server.Item(), { static_cast<int32>(Launch.Token.ActivationId), 1, 1 });
				FProjectileAuthoritativeLaunchParams Auth;
				FString Reason;
				ASSERT_THAT(IsTrue(Service->AuthorizeServerLaunch(*Net, Server.Pawn, Launch, Auth, Reason) == EProjectileServerAuthDecision::Reject));
			});
		}

		void ExpectPaidShotReceipt(const TCHAR* Description)
		{
			Network.UntilClients(Description, [this](FPeer& Client)
			{
				return Client.HasReconciledBalance(1, 1, Shot);
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				const auto* Model{ Owner.HUD() };
				ASSERT_THAT(IsNotNull(Model));
				ASSERT_THAT(IsNear(1.0f, Model->GetCurrentResource(), 0.001f));
				ASSERT_THAT(IsFalse(Model->NeedsContinuousRefresh()));
			});
		}

		TEST_METHOD(PaidShotRecoversAfterPacketLoss)
		{
			RecordLossBaseline();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				Owner.World->GetNetDriver()->HandlePacketLossBurstCommand(300);
				PredictShot(Owner);
				int32 Id{ 1 };
				ASSERT_THAT(IsFalse(Owner.Item()->CommitConsumeResourcePredicted(EquipmentTags::Action_Reload, Id)));
				ASSERT_THAT(IsTrue(Id == 0 && Owner.Debits()->PendingPredictions.Num() == 1));
			})
			.UntilServer(TEXT("Observe a packet gap and exactly one authoritative payment"), [this](FPeer& Server)
			{
				return Server.ClientConnections[0]->InTotalPacketsLost > InitialPacketsLost && Server.HasBalance(1, 1, Shot);
			});
			ExpectPaidShotReceipt(TEXT("Both peers reconcile the same shot without a duplicate debit"));
		}

		TEST_METHOD(RejectedThenAcceptedShot)
		{
			Network.ThenServer([](FPeer& Server) { Server.Pawn->bRefuseFire = true; })
			.ThenClient(0, [this](FPeer& Owner) { PredictShot(Owner); })
			.UntilServer(TEXT("GAS received the refused activation"), [](FPeer& Server)
			{
				return Server.Pawn->RefusedActivations > 0;
			})
			.UntilClient(TEXT("Reject the key and roll back the HUD before another shot"), 0, [](FPeer& Owner)
			{
				return Owner.Reconciled() && Owner.HUD() && Owner.HUD()->GetCurrentResource() == 2.0f;
			})
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.HasBalance(2, 0)));
				Server.Pawn->bRefuseFire = false;
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				FEquipmentShotSolution Preview;
				ASSERT_THAT(IsTrue(Owner.Item()->QueryNextShot(Preview)));
				ASSERT_THAT(AreEqual(0, Preview.ShotSequence));
				const FEquipmentResourceOperation Refused{ Shot };
				PredictShot(Owner);
				ASSERT_THAT(IsFalse(Refused.SameActivation(Shot)));
			})
			.UntilServer(TEXT("Match the paid debit to the owner's activation and attempt"), [this](FPeer& Server)
			{
				return Server.HasBalance(1, 1, Shot);
			});
			ExpectPaidShotReceipt(TEXT("Replicate one paid shot and its receipt to both peers"));
		}

		UEquipmentInstance* AttachReloadSource(FPeer& Server)
		{
			CreateUnderbarrel();
			Underbarrel->Components.Add(Definition->Components[Definition->FindComponentIndex<FEquipmentComponent_Resource>()]);
			Underbarrel->UseInteractionReload();
			auto* Input{ NewObject<UEquipmentNetworkTestDefinition>() };
			Input->PartRole = EEquipmentPartRole::HostModifier;
			Input->Components.Add(Definition->Components[Definition->FindComponentIndex<FEquipmentComponent_ReloadInput>()]);
			auto& Mount{ Underbarrel->AttachmentSlots.AddDefaulted_GetRef() };
			Mount.SlotTag = EquipmentTags::AttachSlot_Magazine;
			Mount.DefaultPart = Input;
			if (!Input->RegisterForTest()) { return nullptr; }
			auto* Host{ AttachUnderbarrel(Server) };
			if (!Host || !Server.Pawn->Manager->RequestSetActiveModule(Server.Item(), EquipmentTags::AttachSlot_Underbarrel.GetTag()))
			{
				return nullptr;
			}
			return Host->FindAttachedPart(Mount.SlotTag);
		}

		TEST_METHOD(NestedLogicalReload)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				auto* Source{ AttachReloadSource(Server) };
				auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Server.Pawn->Manager.Get()) };
				ASSERT_THAT(IsTrue(Source && Reload && Reload->StartNativeReload(Source, Magazine)));
			})
			.UntilClient(TEXT("Owner can submit an entry for the nested magazine"), 0, [](FPeer& Owner)
			{
				FEquipmentResourceQuery Info;
				const auto* Child{ Owner.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Child && Child->IsClientReady() && Child->QueryResourceInfo(Magazine, Info) && Info.bCanSubmitReloadInteraction;
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				auto* Child{ Owner.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				auto* Source{ Child->FindAttachedPart(EquipmentTags::AttachSlot_Magazine) };
				FEquipmentResourceQuery Info;
				auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Owner.Pawn->Manager.Get()) };
				ASSERT_THAT(IsTrue(Child->QueryResourceInfo(Magazine, Info) && Info.ReloadEntry.HostSerial == Child->GetInstanceSerialId()));
				ASSERT_THAT(IsTrue(Reload->RequestReloadInteraction(Source, Magazine, Info.ReloadEntry, Info.InteractionTag)));
			})
			.UntilClients(TEXT("Only the underbarrel receives the shell"), [](FPeer& Client)
			{
				return Client.HasBalance(2, 0) && EquipmentNetworkTests::HasBalance(Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel), 3, 0);
			});
		}

		TEST_METHOD(PhysicalReloadWithoutRenderer)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				auto* Source{ AttachReloadSource(Server) };
				ASSERT_THAT(IsNotNull(Source));
				auto* Item{ Source->GetExecutionHostInstance() };
				auto* Manager{ Server.Pawn->Manager.Get() };
				Manager->SetWorldTimeOverrideForTest(10);
				auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
				ASSERT_THAT(IsTrue(Reload != nullptr));
				Reload->SetReloadControl(EEquipmentReloadControl::PhysicalOnly);
				auto* Tracking{ NewObject<UEquipmentReloadTracking>(Server.Pawn) };
				Tracking->OffHandPoint = EquipmentTags::RejectReason_InvalidPoint;
				Tracking->DominantPoint = Manager->FindRootSlotEntryForInstance(Item)->ActiveWieldingPoint;
				auto& Port{ Tracking->Anchors.AddDefaulted_GetRef() };
				Port.Action = EquipmentTags::Interaction_Reload_InsertShell;
				Port.ObjectType = Magazine;
				Tracking->Connect(Manager);
				Tracking->SetTracked(true);
				ASSERT_THAT(IsTrue(Reload->StartNativeReload(Source, Magazine)));
				FEquipmentResourceQuery Info;
				ASSERT_THAT(IsTrue(Item->QueryResourceInfo(Magazine, Info)));
				ASSERT_THAT(IsFalse(Reload->RequestReloadInteraction(Source, Magazine, Info.ReloadEntry, Port.Action)));
				const FTransform Weapon{ Server.Pawn->GetActorTransform() };
				auto* Shell{ NewObject<USceneComponent>(Server.Pawn) };
				auto Grip = [&](FGameplayTag Hand, FGameplayTag Type)
				{
					return Tracking->Grip(*Source, Info.ReloadEntry, Port.Action, Hand, Type, Shell, Weapon);
				};
				ASSERT_THAT(IsTrue(Grip(Tracking->DominantPoint, Magazine) == 0));
				ASSERT_THAT(IsTrue(Grip(Tracking->OffHandPoint, Slot) == 0));
				int64 Id{ Grip(Tracking->OffHandPoint, Magazine) };
				ASSERT_THAT(IsTrue(Id > 0 && Grip(Tracking->OffHandPoint, Magazine) == 0));
				auto Move = [&](double Time, double X)
				{
					Manager->SetWorldTimeOverrideForTest(Time);
					FEquipmentReloadPose Pose;
					Pose.Token = Id;
					Pose.Hand = Tracking->OffHandPoint;
					Pose.ServerTime = Time;
					Pose.Orientation = Weapon.GetRotation();
					Pose.Position = Weapon.TransformPosition(FVector{ X, 0, 0 });
					Tracking->SubmitPose(Pose);
				};
				Move(10.0, -3);
				Move(10.05, 7);
				Move(10.10, 7);
				ASSERT_THAT(IsTrue(Server.HasBalance(2, 0) && EquipmentNetworkTests::HasBalance(Item, 3, 0)));
				ASSERT_THAT(IsTrue(Item->QueryResourceInfo(Magazine, Info)));
				ASSERT_THAT(IsTrue(Grip(Tracking->OffHandPoint, Magazine) == 0));
				Shell = NewObject<USceneComponent>(Server.Pawn);
				Id = Grip(Tracking->OffHandPoint, Magazine);
				ASSERT_THAT(IsTrue(Id > 0));
				Move(10.15, -4);
				Move(10.2, 7);
				ASSERT_THAT(IsTrue(Item->QueryResourceInfo(Magazine, Info) && Info.bInteractionSatisfied));
				Tracking->Drop(Id);
				ASSERT_THAT(IsTrue(Item->QueryResourceInfo(Magazine, Info) && !Info.bInteractionSatisfied && Info.GateRevision == 2));
				ASSERT_THAT(IsTrue(Server.HasBalance(2, 0) && EquipmentNetworkTests::HasBalance(Item, 3, 0)));
				Tracking->SetTracked(false);
				ASSERT_THAT(IsTrue(Item->QueryResourceInfo(Magazine, Info) && !Info.bIsReloading));
				ASSERT_THAT(IsNear(4.0f, PlayerState(0)->Reserve, 0.001f));
				Manager->SetWorldTimeOverrideForTest({});
			})
			.UntilClients(TEXT("One tracked shell and no provisional debit"), [](FPeer& Client) { return Client.HasBalance(2, 0)
				&& EquipmentNetworkTests::HasBalance(Client.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel), 3, 0); });
		}

		TEST_METHOD(InteractionReloadAndLatch)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				Definition->UseInteractionReload();
				Server.ObserveReload();
			})
			.ThenClients([](FPeer& Client) { Client.ObserveReload(); })
			.ThenClient(0, [this](FPeer& Owner)
			{
				Activate(Owner, Owner.Granted(UEquipmentNetworkTestReload::StaticClass()));
			});
			for (int32 I{}; I < 2; ++I)
			{
				Network.UntilClient(TEXT("Wait for a confirmed, actionable entry"), 0, [I](FPeer& Owner)
				{
					FEquipmentResourceQuery Info;
					return Owner.Item()->QueryResourceInfo(Magazine, Info) && Info.bCanSubmitReloadInteraction && Owner.HasBalance(2 + I, 0);
				})
				.ThenClient(0, [this](FPeer& Owner)
				{
					FEquipmentResourceQuery Info;
					ASSERT_THAT(IsTrue(Owner.Item()->QueryResourceInfo(Magazine, Info)));
					auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Owner.Pawn->Manager.Get()) };
					ASSERT_THAT(IsTrue(Reload != nullptr));
					ASSERT_THAT(IsTrue(Reload->RequestReloadInteraction(Owner.Item(), Magazine, Info.ReloadEntry, Info.InteractionTag)));
					ASSERT_THAT(IsFalse(Reload->RequestReloadInteraction(Owner.Item(), Magazine, Info.ReloadEntry, Info.InteractionTag)));
				});
			}
			Network.UntilClients(TEXT("Same-entry AND acknowledgement without a debit"), [](FPeer& Client)
			{
				FEquipmentResourceQuery Info;
				return Client.Item()->QueryResourceInfo(Magazine, Info) && Info.GateRevision == 1 && Info.bInteractionSatisfied
					&& !Info.bReloadInteractionPending && !Info.bCanSubmitReloadInteraction && Client.HasBalance(3, 0);
			})
			.UntilServer(TEXT("Only the deadline pays the second shell"), [](FPeer& Server) { return Server.HasBalance(4, 0); });
			ExpectReloadEnded(4, EEquipmentReloadEventType::Completed);
		}

		void StartReloadAndInsertOneShell()
		{
			Network.ThenServer([](FPeer& Server) { Server.ObserveReload(); })
			.ThenClients([](FPeer& Client) { Client.ObserveReload(); })
			.ThenClient(0, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestReload::StaticClass()))) { return; }
				ASSERT_THAT(IsTrue(Owner.HUD()->IsReloading()));
				ASSERT_THAT(IsNear(2.0f, Owner.HUD()->GetCurrentResource(), 0.001f));
			})
			.UntilServer(TEXT("Receive predicted reload activation"), [](FPeer& Server) { return Server.ReloadActive(); })
			.UntilClients(TEXT("Receive the first shell while the ability stays active"), [](FPeer& Client)
			{
				return Client.HasBalance(3, 0);
			})
			.ThenClient(0, [this](FPeer& Owner)
			{
				ASSERT_THAT(IsTrue(Owner.ReloadActive()));
				ASSERT_THAT(IsTrue(Owner.HUD()->IsReloading()));
				ASSERT_THAT(IsNear(3.0f, Owner.HUD()->GetCurrentResource(), 0.001f));
			});
		}

		void CheckReloadEvents(const FPeer& Client, EEquipmentReloadEventType Expected)
		{
			const auto& Log{ *Client.ReloadLog };
			ASSERT_THAT(IsFalse(Log.bInvalid, TEXT("Reload sequence and start sequence must be valid")));
			ASSERT_THAT(IsFalse(Log.bWrongPool, TEXT("Reload events must identify the magazine")));
			ASSERT_THAT(IsFalse(Log.bWrongKey, TEXT("Reload events must identify an activation")));
			ASSERT_THAT(AreEqual(Expected == EEquipmentReloadEventType::Completed ? 1 : 0, Log.Completed));
			ASSERT_THAT(AreEqual(Expected == EEquipmentReloadEventType::Interrupted ? 1 : 0, Log.Interrupted));
		}

		void ExpectReloadEnded(float Amount, EEquipmentReloadEventType Expected)
		{
			Network.UntilClients(TEXT("Receive final balance and GAS end or cancellation"), [Amount](FPeer& Client)
			{
				return Client.HasBalance(Amount, 0) && Client.ReloadLog->Completed + Client.ReloadLog->Interrupted > 0
					&& (Client.ClientIndex != 0 ||
					(Client.ReadyAsOwner() && !Client.ReloadActive() && !Client.HUD()->IsReloading()));
			})
			.ThenClients([this, Expected](FPeer& Client) { CheckReloadEvents(Client, Expected); })
			.ThenClient(0, [this, Amount](FPeer& Owner)
			{
				ASSERT_THAT(IsNear(Amount, Owner.HUD()->GetCurrentResource(), 0.001f));
			});
		}

		TEST_METHOD(ReplacementDuringPredictedStowAndReload)
		{
			StartReloadAndInsertOneShell();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				Owner.Pawn->Manager->RequestUnequipSlot(Slot);
				ASSERT_THAT(IsTrue(Owner.Pawn->Manager->GetPredictedOverlay().Contains(Slot)));
				ASSERT_THAT(IsFalse(Owner.ReloadActive()));
				ASSERT_THAT(AreEqual(1, Owner.Pawn->Abilities->CancelRequests));
			})
			.ThenServer(TEXT("Remove the reloading item while the predicted stow is in flight"), [this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.ReloadActive()));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced)));
				ASSERT_THAT(IsNotNull(Server.Pawn->Manager->AddEquipment({ Definition.Get(), Slot, true })));
				ASSERT_THAT(IsTrue(Server.HasBalance(2, 0)));
				ASSERT_THAT(IsNear(4.0f, PlayerState(0)->Reserve, 0.001f));
			})
			.UntilClients(TEXT("Retire the old stow, grants and reload HUD without touching the replacement"), [](FPeer& Client)
			{
				if (!Client.Occupied(EEquipmentSlotActivation::Equipped) || Client.Item() == Client.Original.Get()
					|| !Client.HasBalance(2, 0) || Client.ReloadActive())
				{
					return false;
				}
				const auto& Rejection{ Client.Pawn->Manager->GetLastRejection() };
				return Client.ClientIndex == 0
					? Client.ReadyAsOwner() && !Client.HUD()->IsReloading() && Client.Pawn->Manager->GetPredictedOverlay().IsEmpty()
						&& Rejection.IsSet() && Rejection->ReasonTag == EquipmentTags::RejectReason_InvalidInstance
						&& Rejection->RequestId == Client.Pawn->Manager->GetLastAckedRequestId()
					: !Rejection.IsSet() && !Client.HUD();
			})
			.ThenClient(0, [this](FPeer& Owner) { PredictShot(Owner); })
			.UntilClients(TEXT("Replacement accepts a fresh activation"), [this](FPeer& Client)
			{
				return Client.HasReconciledBalance(1, 1, Shot);
			});
		}

		TEST_METHOD(CoalescedRifleRecovery)
		{
			Network.ThenServer(TEXT("Interrupt after both magazine operations in one update"), [this](FPeer& Server)
			{
				// The transient definition is shared by these PIE worlds. No asset is modified.
				auto& Pool{ Definition->Components[Definition->FindComponentIndex<FEquipmentComponent_Resource>()].GetMutable<FEquipmentComponent_Resource>() };
				Pool.ReloadInterruptPolicy = EEquipmentReloadInterruptPolicy::ResetAllStages;
				Pool.bPersistReloadProgress = false;
				Pool.ReloadStages.Reset();
				auto& Out{ Pool.ReloadStages.AddDefaulted_GetRef() };
				Out.StageTag = Slot;
				Out.Duration = 0;
				Out.bBlocksTriggerAfterCompletion = true;
				auto& In{ Pool.ReloadStages.AddDefaulted_GetRef() };
				In.StageTag = Magazine;
				In.Duration = 0;
				In.CommitMode = EEquipmentReloadStageCommitMode::FullMagazine;
				In.bBlocksTriggerAfterCompletion = true;
				auto& Chamber{ Pool.ReloadStages.AddDefaulted_GetRef() };
				Chamber.StageTag = EquipmentTags::ReloadStage_Default;
				Chamber.Condition = EEquipmentReloadStageCondition::OnlyWhenEmpty;
				Chamber.Duration = 0;

				auto* Item{ Server.Item() };
				auto* Provider{ PlayerState(0) };
				Provider->Reserve = 4;
				ASSERT_THAT(IsTrue(Item->CommitConsumeResource(Magazine, 2)));
				FEquipmentReloadStepResult Step;
				for (int32 I{}; I < 2; ++I)
				{
					ASSERT_THAT(IsTrue(Item->BeginReload(Magazine, Item->AllocateReloadRequest(0), Step)));
					ASSERT_THAT(AreEqual(I, Step.StageIndex));
					ASSERT_THAT(IsTrue(Item->ProcessReloadSignal(Step.Key, {}, Step)));
					ASSERT_THAT(IsTrue(Item->InterruptReload(Magazine, Step.Handle)));
					ASSERT_THAT(IsFalse(Item->CanConsumeResource(Magazine, 0)));
				}
				ASSERT_THAT(IsNear(0.0f, Provider->Reserve, 0.001f));
			})
			.UntilClients(TEXT("Full and mechanically locked on both clients"), [](FPeer& Client)
			{
				FEquipmentResourceQuery Info;
				return Client.Item()->QueryResourceInfo(Magazine, Info) && Info.CurrentAmount == 4 && Info.bCanReload
					&& !Info.bIsReloading && Info.MandatoryReloadStageTag == EquipmentTags::ReloadStage_Default
					&& Client.Item()->IsTriggerBlockedByReload(Magazine);
			})
			.ThenServer([this](FPeer& Server)
			{
				auto* Item{ Server.Item() };
				FEquipmentReloadStepResult Step;
				ASSERT_THAT(IsTrue(Item->BeginReload(Magazine, Item->AllocateReloadRequest(0), Step)));
				ASSERT_THAT(AreEqual(2, Step.StageIndex));
				ASSERT_THAT(IsTrue(Item->ProcessReloadSignal(Step.Key, {}, Step)));
				ASSERT_THAT(IsTrue(Step.Status == EEquipmentReloadStatus::Completed));
				ASSERT_THAT(IsNear(0.0f, Step.AmountTransferred, 0.001f));
				ASSERT_THAT(IsNear(0.0f, PlayerState(0)->Reserve, 0.001f));
			})
			.UntilClients(TEXT("Chamber clears the lock without spending reserve"), [](FPeer& Client)
			{
				return !Client.Item()->IsTriggerBlockedByReload(Magazine) && Client.Item()->CanConsumeResource(Magazine)
					&& (Client.ClientIndex != 0 || (Client.HUD() && !Client.HUD()->IsReloading()));
			});
		}

		TEST_METHOD(ReloadHistoryOverflowEndsIdle)
		{
			Network.ThenClients([](FPeer& Client) { Client.ObserveReload(); })
			.ThenServer([this](FPeer& Server)
			{
				auto* Item{ Server.Item() };
				for (int32 I{}; I < 8; ++I)
				{
					FEquipmentReloadStepResult Step;
					ASSERT_THAT(IsTrue(Item->BeginReload(Magazine, Item->AllocateReloadRequest(0), Step)));
					ASSERT_THAT(IsTrue(Item->InterruptReload(Magazine, Step.Handle)));
				}
			})
			.UntilClients(TEXT("Overflow converges to one idle sync without historical effects"), [](FPeer& Client)
			{
				return Client.ReloadLog->IdleSyncs > 0;
			})
			.ThenClients([this](FPeer& Client)
			{
				ASSERT_THAT(AreEqual(1, Client.ReloadLog->IdleSyncs));
				ASSERT_THAT(AreEqual(0, Client.ReloadLog->Completed + Client.ReloadLog->Interrupted));
				ASSERT_THAT(IsTrue(Client.HasBalance(2, 0)));
				ASSERT_THAT(IsTrue(Client.ClientIndex != 0 || !Client.HUD()->IsReloading()));
			});
		}

		TEST_METHOD(SingleUnitReload)
		{
			StartReloadAndInsertOneShell();
			ExpectReloadEnded(4, EEquipmentReloadEventType::Completed);
		}

		TEST_METHOD(OwnerTagMismatchKeepsReload)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				auto& Trigger{ Definition->Components[TriggerIndex].GetMutable<FEquipmentComponent_TriggerMode>() };
				auto& Mode{ Trigger.SupportedModes[0].InitializeAs<FEquipmentNetworkTaggedTrigger>() };
				Mode.RequiredOwnerTag = EquipmentTags::Stat_ChargeRate;
				ASSERT_THAT(IsFalse(Server.Pawn->Abilities->HasMatchingGameplayTag(Mode.RequiredOwnerTag)));
			});
			StartReloadAndInsertOneShell();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				// Reproduce stale owner visibility without granting anything to authority.
				Owner.Pawn->Abilities->AddLooseGameplayTag(EquipmentTags::Stat_ChargeRate);
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestFire::StaticClass()))) { return; }
				if (!CapturePredictedShot(Owner)) { return; }
				ASSERT_THAT(IsTrue(Shot.IsAttempt() && Owner.Debits()->bReloadPlaybackSuppressed));
				ASSERT_THAT(IsNear(2.f, Owner.HUD()->GetCurrentResource(), 0.001f));
			})
			.UntilServer(TEXT("The server closes the activation with no shot or reload interruption"), [this](FPeer& Server)
			{
				return Server.HasBalance(3, 0, Shot) && Server.ReloadActive();
			})
			.UntilClient(TEXT("The closure rolls back the predicted debit and playback suppression"), 0, [this](FPeer& Owner)
			{
				return Owner.HasReconciledBalance(3, 0, Shot) && !Owner.Debits()->bReloadPlaybackSuppressed
					&& Owner.ReloadActive() && Owner.HUD()->GetCurrentResource() == 3.f;
			})
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsNear(4.f, Server.Pawn->GetPlayerState<AEquipmentNetworkTestPlayerState>()->Reserve, 0.001f));
				ASSERT_THAT(AreEqual(0, Server.ReloadLog->Interrupted));
			});
			ExpectReloadEnded(4, EEquipmentReloadEventType::Completed);
		}

		TEST_METHOD(RootHostedOwnerTagsFollowPossession)
		{
			const FGameplayTag Permit{ EquipmentTags::Stat_ChargeRate };
			const auto Grant = [](FPeer& Peer)
			{
				const auto* Spec{ Peer.Pawn->Abilities->FindAbilitySpecFromClass(UEquipmentNetworkRootFire::StaticClass()) };
				const auto* Part{ Peer.Item()->FindAttachedPart(EquipmentTags::AttachSlot_Underbarrel) };
				return Spec && Part && Part->IsClientReady() && Spec->SourceObject.Get() == Peer.Item() && UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*Peer.Pawn->Abilities, Spec->Handle) == Part ? Spec : nullptr;
			};
			Network.ThenServer([this, Permit](FPeer& Server)
			{
				CreateUnderbarrel();
				// Definition tags persist through possession and must never supply the missing owner tag.
				Underbarrel->PartTags.AddTag(Permit);
				auto& Trigger{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
				auto& Mode{ Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FEquipmentNetworkTaggedTrigger>() };
				Mode.RequiredOwnerTag = Permit;
				Mode.ExpectedRate = 2.f;
				auto& Stats{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_StatModifiers>() };
				auto& Rate{ Stats.Modifiers.AddDefaulted_GetRef() };
				Rate.StatTag = EquipmentTags::Stat_TriggerRate;
				Rate.Scope = EEquipmentStatTargetScope::RootEquipment;
				Rate.Operation = EEquipmentStatModOp::Override;
				Rate.Value = 2.f;
				auto& Abilities{ Underbarrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
				Abilities.ModuleInputFilter = EEquipmentModuleInputFilter::AlwaysEligible;
				Abilities.Abilities.Add({ UEquipmentNetworkRootFire::StaticClass(), 1, EquipmentTags::Action_CycleTriggerMode });
				auto* Part{ AttachUnderbarrel(Server) };
				ASSERT_THAT(IsNotNull(Part));
				ASSERT_THAT(IsTrue(Part->EvaluateStat(EquipmentTags::Stat_TriggerRate, 1.f) == 1.f));
				ASSERT_THAT(IsTrue(Server.Item()->EvaluateStat(EquipmentTags::Stat_TriggerRate, 1.f) == 2.f));
				Server.Pawn->Abilities->AddLooseGameplayTag(Permit, 1, EGameplayTagReplicationState::TagAndCountToAll);
			})
			.UntilClient(TEXT("The first owner receives the module grant and ASC tag"), 0, [Grant, Permit](FPeer& Owner)
			{
				return Grant(Owner) && Owner.Pawn->Abilities->HasMatchingGameplayTag(Permit);
			})
			.ThenClient(0, [this, Grant](FPeer& Owner)
			{
				if (Activate(Owner, Grant(Owner))) { CapturePredictedShot(Owner); }
			})
			.UntilClients(TEXT("Both peers receive the paid root shot"), [this](FPeer& Client)
			{
				return Client.HasReconciledBalance(1, 1, Shot);
			})
			.ThenServer([this, Permit](FPeer& Server)
			{
				// Gameplay removes the outgoing wielder's grant. The weapon stays attached.
				Server.Pawn->Abilities->RemoveLooseGameplayTag(Permit, 1, EGameplayTagReplicationState::TagAndCountToAll);
				TransferToSecondController(Server);
			})
			.UntilClient(TEXT("The new owner has the same trigger with no permission"), 1, [Grant, Permit](FPeer& Owner)
			{
				return Owner.ReadyAsOwner() && Grant(Owner) && !Owner.Pawn->Abilities->HasMatchingGameplayTag(Permit);
			});
			const auto Closed{ MakeShared<bool>(false) };
			Network.ThenServer([Closed](FPeer& Server)
			{
				Server.Item()->OnShotAttemptsResolved.AddLambda([Closed](UEquipmentInstance&, FEquipmentResourceOperation Operation)
				{
					if (Operation.Attempt == 0) { *Closed = true; }
				});
			})
			.ThenClient(1, [this, Grant](FPeer& Owner)
			{
				if (!Activate(Owner, Grant(Owner))) { return; }
				ASSERT_THAT(IsTrue(Owner.Reconciled() && Owner.HasBalance(1, 1)));
			})
			.UntilServer(TEXT("The same tag condition blocks the new owner on authority"), [Closed](FPeer& Server)
			{
				return *Closed && Server.HasBalance(1, 1);
			})
			.ThenServer([Permit](FPeer& Server)
			{
				Server.Pawn->Abilities->AddLooseGameplayTag(Permit, 1, EGameplayTagReplicationState::TagAndCountToAll);
			})
			.UntilClient(TEXT("Granting the tag alone leaves ammo untouched"), 1, [Permit](FPeer& Owner)
			{
				return Owner.Pawn->Abilities->HasMatchingGameplayTag(Permit) && Owner.HasBalance(1, 1);
			})
			.ThenClient(1, [this, Grant](FPeer& Owner)
			{
				if (Activate(Owner, Grant(Owner))) { CapturePredictedShot(Owner); }
			})
			.UntilClients(TEXT("The new press pays exactly one round on the same rifle"), [this](FPeer& Client)
			{
				return Client.Item() == Client.Original.Get() && Client.HasReconciledBalance(0, 2, Shot);
			});
		}

		TEST_METHOD(RejectedFireKeepsReload)
		{
			StartReloadAndInsertOneShell();
			Network.ThenServer([](FPeer& Server) { Server.Pawn->bRefuseFire = true; })
			.ThenClient(0, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestFire::StaticClass()))) { return; }
				ASSERT_THAT(IsTrue(Owner.Debits()->bReloadPlaybackSuppressed));
				ASSERT_THAT(IsTrue(Owner.ReloadActive()));
			})
			.UntilServer(TEXT("Reject the shot only"), [](FPeer& Server)
			{
				return Server.Pawn->RefusedActivations > 0 && Server.ReloadActive();
			})
			.UntilClient(TEXT("Restore reload presentation after shot denial"), 0, [](FPeer& Owner)
			{
				return Owner.Reconciled() && Owner.Debits() && !Owner.Debits()->bReloadPlaybackSuppressed;
			});
			ExpectReloadEnded(4, EEquipmentReloadEventType::Completed);
		}

		TEST_METHOD(SafetyKeepsReload)
		{
			Network.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->RequestSetTriggerMode(Server.Item(), TriggerIndex, 1)));
			})
			.UntilClients(TEXT("Safety enabled"), [this](FPeer& Client)
			{
				return Client.Pawn->Manager->GetEffectiveTriggerModeIndex(Client.Item(), TriggerIndex) == 1;
			});
			StartReloadAndInsertOneShell();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestFire::StaticClass()))) { return; }
				ASSERT_THAT(IsTrue(Owner.ReloadActive()));
				ASSERT_THAT(IsFalse(Owner.Debits()->HasPendingPredictions()));
			});
			ExpectReloadEnded(4, EEquipmentReloadEventType::Completed);
		}

		TEST_METHOD(PaidFireInterruptsInsertLoop)
		{
			StartReloadAndInsertOneShell();
			Network.ThenClient(0, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestFire::StaticClass()))) { return; }
				ASSERT_THAT(IsNear(2.0f, Owner.HUD()->GetCurrentResource(), 0.001f));
				ASSERT_THAT(IsTrue(Owner.ReloadActive()));
			})
			.UntilServer(TEXT("Shot preflight cancelled the reload and paid once"), [](FPeer& Server)
			{
				return Server.HasBalance(2, 1) && !Server.ReloadActive();
			})
			.UntilClients(TEXT("Reconcile shot and interruption"), [](FPeer& Client)
			{
				return Client.HasBalance(2, 1) && Client.ReloadLog->Interrupted > 0 && !Client.ReloadActive();
			})
			.ThenClients([this](FPeer& Client) { CheckReloadEvents(Client, EEquipmentReloadEventType::Interrupted); });
		}

		TEST_METHOD(ServerCancelsPartialReload)
		{
			StartReloadAndInsertOneShell();
			Network.ThenServer([this](FPeer& Server)
			{
				const auto* Spec{ Server.Granted(UEquipmentNetworkTestReload::StaticClass()) };
				ASSERT_THAT(IsNotNull(Spec));
				Server.Pawn->Abilities->CancelAbilityHandle(Spec->Handle);
				ASSERT_THAT(IsFalse(Server.ReloadActive()));
				ASSERT_THAT(IsTrue(Server.HasBalance(3, 0)));
			});
			ExpectReloadEnded(3, EEquipmentReloadEventType::Interrupted);
		}

		TEST_METHOD(ReserveProviderChangeAbortsReload)
		{
			StartReloadAndInsertOneShell();
			Network.ThenServer(TEXT("Change the reserve without changing controller or ASC"), [this](FPeer& Server)
			{
				auto* First{ PlayerState(0) };
				auto* Second{ PlayerState(1) };
				ASSERT_THAT(IsNotNull(First));
				ASSERT_THAT(IsNotNull(Second));
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->ResolveResourceProvider() == First));
				Server.Pawn->Manager->SetResourceProvider(Second);
				ASSERT_THAT(IsFalse(Server.ReloadActive()));
			})
			.ThenServer(TEXT("The provider notification cancels without a deadline"), [this](FPeer& Server)
			{
				auto* First{ PlayerState(0) };
				auto* Second{ PlayerState(1) };
				ASSERT_THAT(IsFalse(Server.ReloadActive()));
				ASSERT_THAT(IsTrue(Server.HasBalance(3, 0)));
				ASSERT_THAT(IsNear(4.0f, First->Reserve, 0.001f));
				ASSERT_THAT(IsNear(5.0f, Second->Reserve, 0.001f));
			});
			ExpectReloadEnded(3, EEquipmentReloadEventType::Interrupted);
		}

		TEST_METHOD(PossessionCancelsPartialReload)
		{
			StartReloadAndInsertOneShell();
			Network.ThenServer(TEXT("Transfer the same pawn during an insert"), [this](FPeer& Server)
			{
				auto* First{ PlayerState(0) };
				auto* Second{ PlayerState(1) };
				ASSERT_THAT(IsNotNull(First));
				ASSERT_THAT(IsNotNull(Second));
				ASSERT_THAT(IsNear(4.0f, First->Reserve, 0.001f));
				TransferToSecondController(Server);
				ASSERT_THAT(IsTrue(Server.Pawn->Manager->ResolveResourceProvider() == Second));
				ASSERT_THAT(IsFalse(Server.ReloadActive()));
				ASSERT_THAT(IsTrue(Server.HasBalance(3, 0)));
				ASSERT_THAT(IsNear(4.0f, First->Reserve, 0.001f));
				ASSERT_THAT(IsNear(5.0f, Second->Reserve, 0.001f));
			})
			.UntilClients(TEXT("Old reload and HUD retired before new input"), [](FPeer& Client)
			{
				return Client.HasBalance(3, 0) && !Client.ReloadActive() && (Client.ClientIndex == 1
					? Client.ReadyAsOwner() && !Client.HUD()->IsReloading()
					: !Client.HUD() && !Client.Pawn->Manager->IsPredictingOwnerClient());
			})
			.ThenClient(0, [this](FPeer& FormerOwner)
			{
				ASSERT_THAT(AreEqual(0, FormerOwner.Pawn->Abilities->CancelRequests));
			})
			.ThenClient(1, [this](FPeer& Owner)
			{
				if (!Activate(Owner, Owner.Granted(UEquipmentNetworkTestReload::StaticClass()))) { return; }
				ASSERT_THAT(IsTrue(Owner.HUD()->IsReloading()));
			})
			.UntilServer(TEXT("Receive the new owner's reload"), [](FPeer& Server) { return Server.ReloadActive(); })
			.UntilServer(TEXT("The remaining shell finishes"), [](FPeer& Server) { return !Server.ReloadActive() && Server.HasBalance(4, 0); })
			.ThenServer([this](FPeer& Server)
			{
				ASSERT_THAT(IsNear(4.0f, PlayerState(0)->Reserve, 0.001f));
				ASSERT_THAT(IsNear(4.0f, PlayerState(1)->Reserve, 0.001f));
			})
			.UntilClients(TEXT("Only the new reload filled the magazine"), [](FPeer& Client)
			{
				return Client.HasBalance(4, 0) && !Client.ReloadActive()
					&& (Client.ClientIndex != 1 || (Client.HUD() && !Client.HUD()->IsReloading()));
			});
		}

		TEST_METHOD(PossessionMovesControlAndHUD)
		{
			Network.ThenServer(TEXT("Transfer possession while the item stays equipped"), [this](FPeer& Server)
			{
				TransferToSecondController(Server);
				ASSERT_THAT(IsNull(Server.HUD()));
			})
			.UntilClients(TEXT("Move the HUD and prediction rights to the new autonomous proxy"), [](FPeer& Client)
			{
				return Client.ClientIndex == 1 ? Client.ReadyAsOwner()
					: Client.Pawn->GetLocalRole() == ROLE_SimulatedProxy && !Client.HUD() && Client.ReticleMatches(nullptr)
						&& !Client.Pawn->Manager->IsPredictingOwnerClient();
			})
			.ThenClient(0, [this](FPeer& OldOwner)
			{
				OldOwner.Pawn->Manager->RequestUnequipSlot(Slot);
				ASSERT_THAT(IsTrue(OldOwner.Pawn->Manager->GetPredictedOverlay().IsEmpty()));
			})
			.ThenClient(1, [this](FPeer& NewOwner) { PredictShot(NewOwner); })
			.UntilClients(TEXT("Both clients receive the new owner's authoritative shot"), [this](FPeer& Client)
			{
				return Client.HasBalance(1, 1, Shot) && Client.Item() == Client.Original.Get();
			})
			.ThenClient(0, [this](FPeer& OldOwner) { ASSERT_THAT(IsNull(OldOwner.HUD())); })
			.ThenClient(1, [this](FPeer& NewOwner)
			{
				ASSERT_THAT(IsNear(1.0f, NewOwner.HUD()->GetCurrentResource(), 0.001f));
				ASSERT_THAT(IsTrue(NewOwner.Reconciled()));
			});
		}
	};
}

#endif
