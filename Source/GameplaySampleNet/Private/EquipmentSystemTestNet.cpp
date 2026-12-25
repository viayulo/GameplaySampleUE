#include "Modules/ModuleManager.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AbilitySystemComponent.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Containers/Ticker.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EquipmentInstance.h"
#include "EquipmentAbilityGrantRegistry.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/PlayerController.h"
#include "GameplayAbilitySpec.h"
#include "HAL/PlatformMisc.h"
#include "Logging/LogMacros.h"
#include "Logging/StructuredLog.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Templates/Casts.h"
#include "Tests/EquipmentNetworkTestTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogEquipmentNetSmoke, Log, All);

// Opt-in for Tools/RunEquipmentNetworkSmoke.ps1. Each process has its own asset manager.
class FGameplaySampleNetModule final : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("EquipmentNetSmoke")))
		{
			Ticker = FTSTicker::GetCoreTicker().AddTicker(TEXT("EquipmentNetSmoke"), 0.0f,
				[this](float) { return Tick(); });
		}
	}

	virtual void ShutdownModule() override
	{
		FTSTicker::RemoveTicker(Ticker);
		Definition.Reset();
	}

private:
	FTSTicker::FDelegateHandle Ticker;
	TStrongObjectPtr<UEquipmentNetworkTestDefinition> Definition;
	FEquipmentResourceOperation Shot;
	bool bReady{};
	bool bSpawned{};
	bool bRequestedStow{};
	bool bReloadStarted{};
	int32 Receipts{};
	bool bSawLatch{};
	int64 SubmittedEntry{};
	bool bServerConfirmed{};
	static constexpr int32 ShotsPerWindow{ 16 };
	static constexpr int32 WarmupShots{ 3 * ShotsPerWindow };
	double NextSample{};
	int32 PaidShots{};
	int32 StartBytes{};
	int32 StartPackets{};
	int32 HistoryKey{ INDEX_NONE };
	int32 Window{};
	bool bMeasured{};

	// Compare equal paid-fire windows on the live connection. Exclude setup and history
	// delivery from the windows. Packet totals also include ordinary connection traffic.
	bool MeasureFire(UEquipmentInstance& Item, UNetConnection& Connection, double Now)
	{
		using namespace EquipmentNetworkTests;
		const int32 Index{ Definition->FindComponentIndex<FEquipmentComponent_Resource>() };
		const auto* History{ Item.FindReloadHistory(Index) };
		if ((HistoryKey == INDEX_NONE && History) || (HistoryKey != INDEX_NONE && (!History || History->ReplicationKey != HistoryKey)))
		{
			return Fail(TEXT("Ammo-only change dirtied reload history"));
		}
		if (NextSample == 0)
		{
			NextSample = Now + 1;
		}
		if (Now < NextSample)
		{
			return true;
		}
		if (PaidShots == (Window + 1) * ShotsPerWindow)
		{
			UE_LOGFMT(LogEquipmentNetSmoke, Display,
				"EquipmentNetSmoke window records={Records} shots={Shots} bytes={Bytes} packets={Packets} historyDirties=0 snapshotMemoryBytes={Memory}",
				History ? History->RecentTransitions.Num() : 0, ShotsPerWindow, Connection.OutTotalBytes - StartBytes,
				Connection.OutTotalPackets - StartPackets, static_cast<int32>(sizeof(FEquipmentReloadState)));
			if (PaidShots == WarmupShots)
			{
				// Signal the end of sampling after the last packet. Otherwise the client
				// can finish its own shot and stow before the server observes completion.
				bMeasured = true;
				return Item.ResetReloadProgress(Magazine) || Fail(TEXT("Could not publish sampling barrier"));
			}
			// Isolate the cost of non-default terminal fields from growing the history.
			++Window;
			const int32 Runs{ Window == 1 ? 1 : 5 };
			for (int32 I{}; I < Runs; ++I)
			{
				FEquipmentReloadStepResult Step;
				if (!Item.BeginReload(Magazine, Item.AllocateReloadRequest(0), Step) || !Item.InterruptReload(Magazine, Step.Handle))
				{
					return Fail(TEXT("Could not populate reload history"));
				}
			}
			History = Item.FindReloadHistory(Index);
			if (!History || History->RecentTransitions.Num() != (Window == 1 ? 3 : FEquipmentReloadHistory::Limit))
			{
				return Fail(TEXT("Incomplete server history"));
			}
			HistoryKey = History->ReplicationKey;
			NextSample = Now + 1;
			return true;
		}
		if (PaidShots % ShotsPerWindow == 0)
		{
			StartBytes = Connection.OutTotalBytes;
			StartPackets = Connection.OutTotalPackets;
		}
		if (!Item.CommitConsumeResource(Magazine))
		{
			return Fail(TEXT("Paid transport shot refused"));
		}
		Item.NotifyShotFired();
		++PaidShots;
		NextSample = Now + 0.1;
		return true;
	}

	static bool Fail(const TCHAR* Reason)
	{
		UE_LOGFMT(LogEquipmentNetSmoke, Error, "EquipmentNetSmoke failed. {Reason}", Reason);
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return false;
	}

	bool Tick()
	{
		// Generic replication can deliver the first item during client travel, before BeginPlay.
		if (!Definition.IsValid())
		{
			if (!UAssetManager::IsInitialized())
			{
				return true;
			}
			Definition.Reset(NewObject<UEquipmentNetworkTestDefinition>(GetTransientPackage(), TEXT("EquipmentProcessWeapon")));
			Definition->Configure();
			Definition->UseInteractionReload();
			auto& Pool{ Definition->Components[Definition->FindComponentIndex<FEquipmentComponent_Resource>()].GetMutable<FEquipmentComponent_Resource>() };
			Pool.InitialAmount = WarmupShots + 2;
			Pool.MaxCapacity = WarmupShots + 4;
			Pool.bInfiniteReserve = true;
			if (!Definition->RegisterForTest())
			{
				return Fail(TEXT("Could not register the local weapon definition"));
			}
		}
		UWorld* World{ GEngine ? GEngine->GetCurrentPlayWorld() : nullptr };
		if (!World || World->WorldType != EWorldType::Game || !World->HasBegunPlay() || !World->GetNetDriver())
		{
			return true;
		}
		const bool bServer{ World->GetNetMode() == NM_DedicatedServer };
		if (!bServer && World->GetNetMode() != NM_Client)
		{
			return true;
		}
		if (!bReady)
		{
			bReady = true;
			UE_LOGFMT(LogEquipmentNetSmoke, Display, "EquipmentNetSmoke {Role} READY {Model}",
				bServer ? TEXT("SERVER") : TEXT("CLIENT"), World->GetNetDriver()->IsUsingIrisReplication() ? TEXT("Iris") : TEXT("Generic"));
		}
		return TickPeer(*World, bServer);
	}

	bool TickPeer(UWorld& World, bool bServer)
	{
		using namespace EquipmentNetworkTests;
		APlayerController* Controller{ World.GetFirstPlayerController() };
		if (bServer && bServerConfirmed && !Controller)
		{
			// Keep serving the final replication update until the client acknowledges it by exiting.
			UE_LOGFMT(LogEquipmentNetSmoke, Display, "EquipmentNetSmoke SERVER PASS");
			FPlatformMisc::RequestExitWithStatus(false, 0);
			return false;
		}
		if (!Controller || (bServer && !Controller->HasClientLoadedCurrentWorld()))
		{
			return true;
		}
		if (bServer && !bSpawned)
		{
			auto* WeaponPawn{ World.SpawnActor<AEquipmentNetworkTestPawn>() };
			if (!WeaponPawn)
			{
				return Fail(TEXT("Spawn failed"));
			}
			Controller->Possess(WeaponPawn);
			if (!WeaponPawn->Manager->AddEquipment({ Definition.Get(), Slot, true }))
			{
				return Fail(TEXT("Equip failed"));
			}
			bSpawned = true;
		}

		auto* Pawn{ Cast<AEquipmentNetworkTestPawn>(Controller->GetPawn()) };
		if (!Pawn)
		{
			return true;
		}
		auto* Manager{ Pawn->Manager.Get() };
		auto* Item{ Manager->GetSlotInstance(Slot) };
		const auto* Entry{ Manager->GetSlotList().FindEntry(Slot) };
		if (!Item || !Entry || !Item->IsClientReady())
		{
			return true;
		}
		const bool bStowed{ Entry->ActivationState == EEquipmentSlotActivation::Slotted && Manager->GetLastAckedRequestId() == 1 };
		if (bServer)
		{
			if (!bMeasured)
			{
				auto* Connection{ Controller->GetNetConnection() };
				return !Connection || MeasureFire(*Item, *Connection, World.GetTimeSeconds());
			}
			bServerConfirmed = bStowed && HasBalance(Item, 3, WarmupShots + 1);
			return true;
		}

		return TickOwner(*Pawn, Item, bStowed);
	}

	bool TickOwner(AEquipmentNetworkTestPawn& Pawn, UEquipmentInstance* Item, bool bStowed)
	{
		using namespace EquipmentNetworkTests;
		auto* Manager{ Pawn.Manager.Get() };
		auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
		if (!Reload) { return Fail(TEXT("Missing reload coordinator")); }
		if (!Shot.IsAttempt())
		{
			const auto* Spec{ Pawn.Abilities->FindAbilitySpecFromClass(UEquipmentNetworkTestFire::StaticClass()) };
			const auto* History{ Item->FindReloadHistory(Definition->FindComponentIndex<FEquipmentComponent_Resource>()) };
			if (!Manager->IsPredictingOwnerClient() || !Spec || UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(*Pawn.Abilities, Spec->Handle) != Item || !HasBalance(Item, 2, WarmupShots)
				|| !History || History->RecentTransitions.Num() != FEquipmentReloadHistory::Limit
				|| History->RecentTransitions.Last(1).EventType != EEquipmentReloadEventType::Interrupted
				|| History->RecentTransitions.Last().EventType != EEquipmentReloadEventType::Reset
				|| History->RecentTransitions.Last().Sequence != 19)
			{
				return true;
			}
			if (!Pawn.Abilities->TryActivateAbility(Spec->Handle))
			{
				return Fail(TEXT("Owner could not fire"));
			}
			const auto* Ammo{ Item->FindStateForComponent<FEquipmentComponent_Resource, FComponentLocalState_Resource>() };
			if (!Ammo || Ammo->PendingPredictions.Num() != 1 || !Ammo->PendingPredictions[0].Operation.IsAttempt())
			{
				return Fail(TEXT("Expected one predicted debit"));
			}
			Shot = Ammo->PendingPredictions[0].Operation;
		}
		else if (!bReloadStarted && HasBalance(Item, 1, WarmupShots + 1, Shot) && Reconciled(Item))
		{
			const auto* Spec{ Pawn.Abilities->FindAbilitySpecFromClass(UEquipmentNetworkTestReload::StaticClass()) };
			if (!Spec || !Pawn.Abilities->TryActivateAbility(Spec->Handle)) { return Fail(TEXT("Could not start reload")); }
			bReloadStarted = true;
			Reload->OnReloadReceipt.AddLambda([this](const FEquipmentReloadReceipt& Receipt)
			{
				UE_LOGFMT(LogEquipmentNetSmoke, Display, "EquipmentNetSmoke interaction receipt {Attempt} result {Result} revision {Gate}",
					Receipt.Attempt, static_cast<int32>(Receipt.Result), Receipt.GateRevision);
				if (Receipt.Result == (Receipts ? EEquipmentReloadReceiptResult::AcceptedWaiting : EEquipmentReloadReceiptResult::Advanced))
				{
					++Receipts;
				}
				else { Fail(TEXT("Unexpected interaction receipt")); }
			});
		}
		else if (bReloadStarted && !bRequestedStow)
		{
			FEquipmentResourceQuery Info;
			if (!Item->QueryResourceInfo(Magazine, Info)) { return Fail(TEXT("Missing pool")); }
			bSawLatch |= Info.bInteractionSatisfied && Info.GateRevision == 1 && Info.CurrentAmount == 2;
			if (Info.bCanSubmitReloadInteraction && Info.ReloadEntry.EntrySequence != SubmittedEntry)
			{
				SubmittedEntry = Info.ReloadEntry.EntrySequence;
				if (!Reload->RequestReloadInteraction(Item, Magazine, Info.ReloadEntry, Info.InteractionTag))
				{
					return Fail(TEXT("Submission failed"));
				}
			}
			if (Receipts != 2 || !bSawLatch || Info.bIsReloading || !HasBalance(Item, 3, WarmupShots + 1)) { return true; }
			Manager->RequestUnequipSlot(Slot);
			if (!Manager->GetPredictedOverlay().Contains(Slot))
			{
				return Fail(TEXT("Stow prediction missing"));
			}
			bRequestedStow = true;
		}
		else if (bRequestedStow && bStowed && Manager->GetPredictedOverlay().IsEmpty() && HasBalance(Item, 3, WarmupShots + 1))
		{
			UE_LOGFMT(LogEquipmentNetSmoke, Display, "EquipmentNetSmoke CLIENT PASS");
			FPlatformMisc::RequestExitWithStatus(false, 0);
			return false;
		}
		return true;
	}
};

IMPLEMENT_MODULE(FGameplaySampleNetModule, GameplaySampleNet)

#else
IMPLEMENT_MODULE(FDefaultModuleImpl, GameplaySampleNet)
#endif
