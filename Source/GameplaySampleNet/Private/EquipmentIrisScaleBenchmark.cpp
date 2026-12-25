#include "EquipmentIrisScaleBenchmark.h"

#include "AssetRegistry/AssetBundleData.h"
#include "Components/EquipmentComponent_Cosmetics.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Components/SceneComponent.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Engine/AssetManager.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/Player.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStatTypes.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "HAL/LowLevelMemTracker.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Iris/Core/IrisMemoryTracker.h"
#include "Iris/ReplicationSystem/NetObjectGroupHandle.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "Iris/ReplicationSystem/ObjectReplicationBridge.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "Logging/LogMacros.h"
#include "Logging/StructuredLog.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NativeGameplayTags.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/NetAnalyticsTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentIrisScaleBenchmark)

DEFINE_LOG_CATEGORY_STATIC(LogEquipmentIrisScale, Log, All);

namespace EquipmentIrisScale
{
	constexpr int32 DelayMs{ 80 };
	constexpr int32 IdleFrames{ 180 };
	constexpr int32 FramesPerBurst{ 30 };
	constexpr int32 Bursts{ 9 };
	constexpr int32 ShotsPerBurst{ 5 };
	constexpr float Capacity{ 100.0f };

	FGameplayTag Slot(int32 Index)
	{
		// Editor modules cannot declare native gameplay tags. Use existing runtime keys.
		return Index == 0 ? EquipmentTags::RemoveReason_ReturnedToInventory : EquipmentTags::RemoveReason_Dropped;
	}

	bool Fail(const TCHAR* Message)
	{
		UE_LOGFMT(LogEquipmentIrisScale, Error, "EquipmentIrisScale failed. {Reason}", Message);
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return false;
	}

	int64 StateBytes()
	{
#if ENABLE_LOW_LEVEL_MEM_TRACKER
		// UE 5.9 tags root and subobject registration plus dirty-state quantization with IrisState.
		// These are the last published frame's live allocations, including shared cold descriptors.
		if (FLowLevelMemTracker::IsEnabled())
		{
			return FLowLevelMemTracker::Get().GetTagAmountForTracker(
				ELLMTracker::Default, LLM_TAG_NAME(IrisState), ELLMTagSet::None);
		}
#endif
		return 0;
	}

	bool ConfigureTransport(UNetDriver* Driver)
	{
#if DO_ENABLE_NET_TEST
		if (Driver && Driver->IsUsingIrisReplication() && Driver->GetReplicationSystem()
			&& Driver->GetReplicationSystem()->GetReplicationBridge() && IS_PUSH_MODEL_ENABLED())
		{
			FPacketSimulationSettings Settings{};
			Settings.PktLag = DelayMs;
			Driver->SetPacketSimulationSettings(Settings);
			// Check each peer's live outgoing connection, including the single-observer assumption.
			const UNetConnection* Peer{ Driver->ServerConnection.Get() };
			if (!Peer && Driver->ClientConnections.Num() == 1)
			{
				Peer = Driver->ClientConnections[0].Get();
			}
			return Peer && Peer->PacketSimulationSettings.PktLag == DelayMs;
		}
#endif
		return false;
	}

	FDelegateHandle AwaitObserver;

	void OnWorldTick(UWorld* World, ELevelTick, float)
	{
		if (World->WorldType != EWorldType::Game || !World->HasBegunPlay() || World->GetNetMode() != NM_DedicatedServer)
		{
			return;
		}
		APlayerController* Controller{ World->GetFirstPlayerController() };
		if (!Controller || !Controller->HasClientLoadedCurrentWorld())
		{
			return;
		}
		FWorldDelegates::OnWorldPostActorTick.Remove(AwaitObserver);
		FActorSpawnParameters Spawn;
		Spawn.Owner = Controller;
		if (!World->SpawnActor<AEquipmentIrisScaleProbe>(Spawn))
		{
			Fail(TEXT("Could not create the observer probe"));
		}
	}

	FAutoConsoleCommand Start{
		TEXT("Equipment.IrisScale"), TEXT("Arm the dedicated-server equipment benchmark."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			int32 Count{};
			if (AwaitObserver.IsValid() || !FParse::Value(FCommandLine::Get(), TEXT("EquipmentIrisScalePawns="), Count)
				|| (Count != 32 && Count != 64))
			{
				return;
			}
			AwaitObserver = FWorldDelegates::OnWorldPostActorTick.AddStatic(&OnWorldTick);
			UE_LOGFMT(LogEquipmentIrisScale, Display, "EquipmentIrisScale SERVER ARMED pawns={Count}", Count);
		})
	};

	bool RegisterScaleDefinition(UEquipmentIrisScaleDefinition& Definition)
	{
		const FSoftObjectPath Path{ &Definition };
		FAssetBundleData Bundle;
		Bundle.AddBundleAsset(TEXT("Equipment"), Path.GetAssetPath());
		return UAssetManager::Get().AddDynamicAsset(Definition.GetPrimaryAssetId(), Path, Bundle);
	}

	void AddMagazine(UEquipmentDefinition& Definition)
	{
		auto& Ammo{ Definition.Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
		Ammo.InitialAmount = Ammo.MaxCapacity = Capacity;
		Ammo.RefillMode = EEquipmentResourceRefillMode::None;
	}

	bool HasShots(const UEquipmentInstance& Item, int32 Expected)
	{
		const auto* Ammo{ Item.FindStateForComponent<FEquipmentComponent_Resource, FComponentState_Resource>() };
		return Ammo && Ammo->bInitialized && Ammo->AnchorAmount == Capacity - static_cast<float>(Expected)
			&& Ammo->ConsumeSequence == Expected && Item.GetShotState().Sequence == Expected;
	}
}

FPrimaryAssetId UEquipmentIrisScaleDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId{ TEXT("EquipmentIrisScale"), GetFName() };
}

void UEquipmentIrisScaleManager::BeginPlay()
{
	SlotConfigs = { { EquipmentIrisScale::Slot(0), {} }, { EquipmentIrisScale::Slot(1), {} } };
	Super::BeginPlay();
}

AEquipmentIrisScalePawn::AEquipmentIrisScalePawn()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	bReplicateUsingRegisteredSubObjectList = true;
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	int32 Bare{};
	FParse::Value(FCommandLine::Get(), TEXT("EquipmentIrisScaleBare="), Bare);
	if (!Bare)
	{
		Equipment = CreateDefaultSubobject<UEquipmentIrisScaleManager>(TEXT("Equipment"));
	}
}

AEquipmentIrisScaleProbe::AEquipmentIrisScaleProbe()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	bReplicateUsingRegisteredSubObjectList = true;
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

bool AEquipmentIrisScaleProbe::CreateDefinitions()
{
	using namespace EquipmentIrisScale;
	if (!UAssetManager::IsInitialized())
	{
		return false;
	}
	Weapon = NewObject<UEquipmentIrisScaleDefinition>(GetTransientPackage(), TEXT("ScaleWeapon"));
	Weapon->AllowedSlotTags.AddTag(Slot(0));
	Weapon->AllowedSlotTags.AddTag(Slot(1));
	Weapon->WieldingRule.PreferredWieldingPoint = EquipmentTags::RemoveReason_OwnerDestroyed;
	AddMagazine(*Weapon);
	Weapon->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();

	// Keep both magazines local to their own execution host. This workload has no reload coordinator.
	// Each root owns six modifiers (one stateful) plus a separate execution host.
	const FGameplayTag Slots[]{
		EquipmentTags::AttachSlot_Optic, EquipmentTags::AttachSlot_Barrel, EquipmentTags::AttachSlot_Stock,
		EquipmentTags::AttachSlot_Muzzle, EquipmentTags::AttachSlot_Magazine, EquipmentTags::AttachSlot_ReceiverMod,
		EquipmentTags::AttachSlot_Underbarrel
	};
	for (const FGameplayTag Tag : Slots)
	{
		auto* Part{ NewObject<UEquipmentIrisScaleDefinition>(GetTransientPackage(),
			FName{ *FString::Printf(TEXT("ScalePart%d"), Parts.Num()) }) };
		Parts.Add(Part);
		Part->PartRole = EEquipmentPartRole::HostModifier;
		if (Tag == EquipmentTags::AttachSlot_Underbarrel)
		{
			Part->PartRole = EEquipmentPartRole::IndependentSubEquipment;
			AddMagazine(*Part);
		}
		else if (Tag == EquipmentTags::AttachSlot_ReceiverMod)
		{
			Part->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Cosmetics>();
		}
		else
		{
			auto& Stats{ Part->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_StatModifiers>() };
			auto& Mod{ Stats.Modifiers.AddDefaulted_GetRef() };
			Mod.StatTag = EquipmentTags::Stat_Spread_Base;
			Mod.Operation = EEquipmentStatModOp::Multiply;
			Mod.Value = 0.98f;
			if (Tag == EquipmentTags::AttachSlot_Muzzle)
			{
				auto& Muzzle{ Part->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Muzzle>() };
				Muzzle.AuthoredRelativeTransform.SetTranslation(FVector{ 55., 0., 0. });
			}
		}
		if (!RegisterScaleDefinition(*Part))
		{
			return false;
		}
		auto& Config{ Weapon->AttachmentSlots.AddDefaulted_GetRef() };
		Config.SlotTag = Tag;
		Config.DefaultPart = Part;
	}
	return RegisterScaleDefinition(*Weapon);
}

void AEquipmentIrisScaleProbe::BeginPlay()
{
	using namespace EquipmentIrisScale;
	Super::BeginPlay();
	FParse::Value(FCommandLine::Get(), TEXT("EquipmentIrisScalePawns="), Count);
	int32 Bare{};
	FParse::Value(FCommandLine::Get(), TEXT("EquipmentIrisScaleBare="), Bare);
	bBare = Bare != 0;
	if ((Count != 32 && Count != 64) || !ConfigureTransport(GetWorld()->GetNetDriver()) || (!bBare && !CreateDefinitions()))
	{
		Fail(TEXT("Expected 32/64 pawns, Iris, PushModel, 80 ms packet simulation and registered definitions"));
		return;
	}
	PhaseStart = FPlatformTime::Seconds();
	if (HasAuthority())
	{
		GetWorld()->OnPreTickFlush().AddUObject(this, &ThisClass::BeforeFlush);
		GetWorld()->OnPostTickFlush().AddUObject(this, &ThisClass::AfterFlush);
	}
	UE_LOGFMT(LogEquipmentIrisScale, Display, "EquipmentIrisScale {Role} READY pawns={Count} lagMs={Lag}",
		HasAuthority() ? TEXT("SERVER") : TEXT("CLIENT"), Count, DelayMs);
}

bool AEquipmentIrisScaleProbe::Populate()
{
	using namespace EquipmentIrisScale;
	auto& System{ *GetWorld()->GetNetDriver()->GetReplicationSystem() };
	auto& Bridge{ *System.GetReplicationBridge() };
	const auto Group{ System.CreateGroup(TEXT("EquipmentIrisScaleHidden")) };
	if (!Group.IsValid() || !System.AddExclusionFilterGroup(Group))
	{
		return Fail(TEXT("Could not create the Iris exclusion group"));
	}
	for (int32 Index{}; Index < Count; ++Index)
	{
		auto* Pawn{ GetWorld()->SpawnActor<AEquipmentIrisScalePawn>() };
		if (!Pawn || !Bridge.GetReplicatedRefHandle(Pawn).IsValid())
		{
			return Fail(TEXT("Spawned pawn has no Iris handle"));
		}
		System.AddToGroup(Group, Bridge.GetReplicatedRefHandle(Pawn));
		Pawns.Add(Pawn);
		for (int32 WeaponIndex{}; !bBare && WeaponIndex < 2; ++WeaponIndex)
		{
			if (!Pawn->Equipment->AddEquipment({ Weapon.Get(), Slot(WeaponIndex), WeaponIndex == 0 }))
			{
				return Fail(TEXT("Could not equip both weapons"));
			}
		}
	}
	return true;
}

bool AEquipmentIrisScaleProbe::Reveal()
{
	using namespace EquipmentIrisScale;
	auto& System{ *GetWorld()->GetNetDriver()->GetReplicationSystem() };
	auto& Bridge{ *System.GetReplicationBridge() };
	const auto Group{ System.FindGroup(TEXT("EquipmentIrisScaleHidden")) };
	for (int32 Index{}; Index < Count; ++Index)
	{
		auto& Pawn{ *Pawns[Index] };
		const auto Handle{ Bridge.GetReplicatedRefHandle(&Pawn) };
		if (!System.IsInGroup(Group, Handle) || (!bBare && !Bridge.GetReplicatedRefHandle(Pawn.Equipment.Get()).IsValid()))
		{
			return Fail(TEXT("Server pawn is outside the Iris group or has no manager handle"));
		}
		if (!Matches(Pawn, false))
		{
			return Fail(TEXT("Initial equipment tree or balance is incorrect on the server"));
		}
		int32 Nodes{};
		int32 Handles{};
		for (int32 WeaponIndex{}; !bBare && WeaponIndex < 2; ++WeaponIndex)
		{
			Pawn.Equipment->GetSlotInstance(Slot(WeaponIndex))->ForEachTreeNodeCanonical([&](UEquipmentInstance& Item, int32)
			{
				Nodes += Item.IsClientReady() ? 1 : 0;
				Handles += Bridge.GetReplicatedRefHandle(&Item).IsValid() ? 1 : 0;
			});
		}
		if (!bBare && (Nodes != 16 || Handles != 2))
		{
			return Fail(TEXT("Expected 16 ready nodes and two registered equipment subobjects per pawn"));
		}
		if (Index < Count / 2)
		{
			System.RemoveFromGroup(Group, Handle);
		}
	}
	return true;
}

bool AEquipmentIrisScaleProbe::Matches(AEquipmentIrisScalePawn& Pawn, bool bFinal) const
{
	using namespace EquipmentIrisScale;
	if (bBare) { return !Pawn.Equipment; }
	for (int32 Index{}; Index < 2; ++Index)
	{
		const auto* Root{ Pawn.Equipment->GetSlotInstance(Slot(Index)) };
		const int32 Expected{ bFinal ? (Bursts + 1 - Index) / 2 * ShotsPerBurst : 0 };
		if (!Root || !Root->IsClientReady() || Root->GetDefinition() != Weapon.Get()
			|| Root->IsReadyForUse() != (Index == (bFinal ? Bursts % 2 : 0)) || !HasShots(*Root, Expected))
		{
			return false;
		}
		const auto* Spread{ Root->FindStateForComponent<FEquipmentComponent_Spread, FComponentState_Spread>() };
		if (!Spread || (bFinal && (Spread->BurstCount <= 0 || Spread->LastShotTime < 0.0)))
		{
			return false;
		}
		for (const auto& Config : Weapon->AttachmentSlots)
		{
			const auto* Part{ Root->FindAttachedPart(Config.SlotTag) };
			if (!Part || !Part->IsClientReady() || Part->GetDefinition() != Config.DefaultPart.Get()
				|| Part->GetParentInstance() != Root || Part->GetInstanceSerialId() <= 0)
			{
				return false;
			}
			if (Config.SlotTag == EquipmentTags::AttachSlot_ReceiverMod
				&& !Part->FindStateForComponent<FEquipmentComponent_Cosmetics, FComponentState_Cosmetics>())
			{
				return false;
			}
			if (Config.SlotTag == EquipmentTags::AttachSlot_Underbarrel && !HasShots(*Part, 0))
			{
				return false;
			}
			if (Config.SlotTag == EquipmentTags::AttachSlot_Muzzle)
			{
				const auto Candidates{ Root->GetPartitionCandidates(FEquipmentComponent_Muzzle::StaticStruct()) };
				if (Candidates.Num() != 1 || Candidates[0].Source.Get() != Part) { return false; }
				if (!bFinal)
				{
					Pawn.OriginalMuzzle[Index] = Part->GetInstanceSerialId();
				}
				else if (!Pawn.OriginalMuzzle[Index] || Part->GetInstanceSerialId() == Pawn.OriginalMuzzle[Index])
				{
					return false;
				}
			}
		}
	}
	return true;
}

bool AEquipmentIrisScaleProbe::Exercise(int32 Frame)
{
	using namespace EquipmentIrisScale;
	if (bBare) { return true; }
	const int32 Step{ Frame % FramesPerBurst };
	const int32 Index{ (Frame / FramesPerBurst) % 2 };
	const bool bFiring{ Step < ShotsPerBurst * 3 && Step % 3 == 0 };
	if (!bFiring && Step != 15 && Step != 20 && Step != 25) { return true; }
	const FGameplayTag Muzzle{ EquipmentTags::AttachSlot_Muzzle };
	for (int32 I{}; I < Count / 2; ++I)
	{
		auto& Manager{ *Pawns[I]->Equipment };
		auto* Item{ Manager.GetSlotInstance(Slot(Index)) };
		if (bFiring)
		{
			if (!Item || !Item->IsReadyForUse() || !Item->CommitConsumeResource({}, 1.0f))
			{
				return Fail(TEXT("Equipped weapon refused a paid shot"));
			}
			Item->NotifyShotFired();
		}
		else if (Step == 15 && !Manager.DetachPartFromEquipment(Item, Muzzle))
		{
			return Fail(TEXT("Could not detach the modifier"));
		}
		else if (Step == 20 && !Manager.AttachPartToEquipment({ Item, Muzzle, Weapon->FindAttachmentSlot(Muzzle)->DefaultPart.Get() }))
		{
			return Fail(TEXT("Could not attach a fresh modifier"));
		}
		else if (Step == 25)
		{
			Manager.RequestSwapToSlot(Slot(1 - Index));
		}
	}
	return true;
}

void AEquipmentIrisScaleProbe::ClientInspect_Implementation(EEquipmentIrisScalePhase Requested)
{
	Phase = Requested;
	PhaseStart = LastProgress = FPlatformTime::Seconds();
}

void AEquipmentIrisScaleProbe::Inspect()
{
	using namespace EquipmentIrisScale;
	if (Phase != EPhase::Hidden && Phase != EPhase::Entry && Phase != EPhase::Verify)
	{
		return;
	}
	const int32 Expected{ Phase == EPhase::Hidden ? 0 : Count / 2 };
	int32 Observed{};
	int32 Ready{};
	for (TActorIterator<AEquipmentIrisScalePawn> It{ GetWorld() }; It; ++It)
	{
		++Observed;
		if (Observed > Expected || It->GetLocalRole() != ROLE_SimulatedProxy)
		{
			Fail(TEXT("Iris exclusion leaked a pawn or the observer became an owner"));
			return;
		}
		Ready += Matches(**It, Phase == EPhase::Verify) ? 1 : 0;
	}
	const double Now{ FPlatformTime::Seconds() };
	if (Ready == Expected || Now - LastProgress > 5.0)
	{
		UE_LOGFMT(LogEquipmentIrisScale, Display, "EquipmentIrisScale observer phase={Phase} ready={Ready} seen={Seen} expected={Count}",
			static_cast<int32>(Phase), Ready, Observed, Expected);
		LastProgress = Now;
	}
	if (Ready == Expected)
	{
		ServerAcknowledge(Phase);
		Phase = EPhase::Warmup;
	}
	else if (Now - PhaseStart > 60.0)
	{
		Fail(TEXT("Observer never received the complete expected trees and state"));
	}
}

void AEquipmentIrisScaleProbe::ServerAcknowledge_Implementation(EEquipmentIrisScalePhase Observed)
{
	if (Observed != Phase || bAcknowledged)
	{
		EquipmentIrisScale::Fail(TEXT("Unexpected observer acknowledgement"));
		return;
	}
	bAcknowledged = true;
}

void AEquipmentIrisScaleProbe::ClientFinish_Implementation()
{
	UE_LOGFMT(LogEquipmentIrisScale, Display, "EquipmentIrisScale CLIENT PASS");
	FPlatformMisc::RequestExitWithStatus(false, 0);
}

void AEquipmentIrisScaleProbe::Measure(EPhase Next, UNetConnection& Connection)
{
	Phase = Next;
	bAcknowledged = false;
	FlushNs.Reset();
	InitialBytes = Connection.OutTotalBytes;
	InitialPackets = Connection.OutTotalPackets;
	InitialTracked = Connection.GetSaturationAnalytics().GetNumberOfTrackedFrames();
	InitialSaturated = Connection.GetSaturationAnalytics().GetNumberOfSaturatedFrames();
	PhaseStart = FPlatformTime::Seconds();
}

void AEquipmentIrisScaleProbe::BeforeFlush(float)
{
	// UWorld brackets the net drivers' TickFlush calls. Gameplay mutations and client checks
	// occur outside this interval. Inclusive wall time covers more than Iris serialization.
	if (Phase == EPhase::Entry || Phase == EPhase::Idle || Phase == EPhase::Active)
	{
		FlushStart = FPlatformTime::Seconds();
	}
}

void AEquipmentIrisScaleProbe::AfterFlush()
{
	if (FlushStart > 0.0)
	{
		FlushNs.Add(FMath::RoundToInt64((FPlatformTime::Seconds() - FlushStart) * 1.0e9));
		FlushStart = 0.0;
	}
}

bool AEquipmentIrisScaleProbe::Report(const TCHAR* Window, const UNetConnection& Connection)
{
	using namespace EquipmentIrisScale;
	const double Elapsed{ FPlatformTime::Seconds() - PhaseStart };
	const int32 Bytes{ Connection.OutTotalBytes - InitialBytes };
	const auto& Analytics{ Connection.GetSaturationAnalytics() };
	const uint32 Tracked{ Analytics.GetNumberOfTrackedFrames() };
	const uint32 Saturated{ Analytics.GetNumberOfSaturatedFrames() };
	if (FlushNs.IsEmpty() || Tracked <= InitialTracked || Saturated < InitialSaturated
		|| Bytes < 0 || (Phase == EPhase::Entry && !Bytes))
	{
		return Fail(TEXT("Incomplete flush, saturation or connection counters"));
	}
	int64 Sum{};
	for (const int64 Ns : FlushNs)
	{
		Sum += Ns;
	}
	FlushNs.Sort();
	const int32 Samples{ FlushNs.Num() };
	const int32 P95Index{ (Samples * 95 + 99) / 100 - 1 };
	const int64 Delta{ StateBytes() - BaselineBytes };
	if (Sum <= 0 || Delta <= 0)
	{
		return Fail(TEXT("Invalid LLM IrisState delta or flush time"));
	}
	UE_LOGFMT(LogEquipmentIrisScale, Display,
		"EquipmentIrisScale METRIC window={Window} pawns={Pawns} relevant={Relevant} rate={Rate} frames={Frames} elapsedMs={Elapsed} bytes={Bytes} packets={Packets} tracked={Tracked} saturated={Saturated} meanNs={Mean} p95Ns={P95} peakNs={Peak} stateBytes={State}",
		Window, Count, Count / 2, Connection.CurrentNetSpeed, Samples, FMath::RoundToInt64(Elapsed * 1000.0),
		Bytes, Connection.OutTotalPackets - InitialPackets, Tracked - InitialTracked, Saturated - InitialSaturated,
		Sum / Samples, FlushNs[P95Index], FlushNs.Last(), Delta);
	return true;
}

void AEquipmentIrisScaleProbe::Advance(UNetConnection& Connection)
{
	using namespace EquipmentIrisScale;
	const double Now{ FPlatformTime::Seconds() };
	const double Elapsed{ Now - PhaseStart };
	if (Elapsed > 75.0)
	{
		Fail(TEXT("Server timed out waiting for observer acknowledgement or net flush samples"));
		return;
	}
	if (BaselineBytes)
	{
		PeakDeltaBytes = FMath::Max(PeakDeltaBytes, StateBytes() - BaselineBytes);
	}
	switch (Phase)
	{
	case EPhase::Warmup:
		if (Elapsed >= 1.0)
		{
			BaselineBytes = StateBytes();
			if (BaselineBytes <= 0)
			{
				Fail(TEXT("LLM IrisState unavailable. Use Win64 Development Editor and -LLM"));
				return;
			}
			if (Populate())
			{
				Phase = EPhase::Populating;
				PhaseStart = Now;
			}
		}
		break;
	case EPhase::Populating:
		if (Elapsed >= 1.0)
		{
			Phase = EPhase::Hidden;
			ClientInspect(Phase);
		}
		break;
	case EPhase::Hidden:
		if (bAcknowledged && Reveal())
		{
			Measure(EPhase::Entry, Connection);
			ClientInspect(Phase);
		}
		break;
	case EPhase::Entry:
		if (bAcknowledged && Report(TEXT("Entry"), Connection))
		{
			Phase = EPhase::Settling;
			PhaseStart = Now;
		}
		break;
	case EPhase::Settling:
		if (Elapsed >= 1.0)
		{
			Measure(EPhase::Idle, Connection);
		}
		break;
	case EPhase::Idle:
		for (const auto& Pawn : Pawns)
		{
			if (Pawn->Equipment && Pawn->Equipment->IsComponentTickEnabled())
			{
				Fail(TEXT("An idle equipment manager is ticking"));
				return;
			}
		}
		if (FlushNs.Num() == IdleFrames && Report(TEXT("Idle"), Connection))
		{
			Measure(EPhase::Active, Connection);
			Exercise(0);
		}
		break;
	case EPhase::Active:
		if (FlushNs.Num() < FramesPerBurst * Bursts)
		{
			Exercise(FlushNs.Num());
		}
		else if (Report(TEXT("Active"), Connection))
		{
			// Check the authority first so a failed swap or stale state cannot masquerade
			// as a slow observer. Keep this validation outside the measured flush window.
			for (int32 Index{}; Index < Count; ++Index)
			{
				if (!Matches(*Pawns[Index], Index < Count / 2))
				{
					Fail(TEXT("Unexpected final authority slots, modifiers, shot state or balances"));
					return;
				}
			}
			Phase = EPhase::Verify;
			PhaseStart = Now;
			ClientInspect(Phase);
		}
		break;
	case EPhase::Verify:
		if (bAcknowledged)
		{
			const int32 Swaps{ bBare ? 0 : Count / 2 * Bursts };
			UE_LOGFMT(LogEquipmentIrisScale, Display,
				"EquipmentIrisScale MEMORY baselineBytes={Baseline} peakDeltaBytes={Peak} shots={Shots} swaps={Swaps} replacements={Parts}",
				BaselineBytes, PeakDeltaBytes, Swaps * ShotsPerBurst, Swaps, Swaps);
			Phase = EPhase::Closing;
			PhaseStart = Now;
			ClientFinish();
		}
		break;
	case EPhase::Closing:
		break;
	}
}

void AEquipmentIrisScaleProbe::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority())
	{
		Inspect();
	}
	else if (Phase == EPhase::Closing)
	{
		if (FPlatformTime::Seconds() - PhaseStart > 1.0)
		{
			UE_LOGFMT(LogEquipmentIrisScale, Display, "EquipmentIrisScale SERVER PASS");
			FPlatformMisc::RequestExitWithStatus(false, 0);
		}
	}
	else if (auto* Connection{ GetNetConnection() })
	{
		Advance(*Connection);
	}
	else
	{
		EquipmentIrisScale::Fail(TEXT("Observer connection disappeared"));
	}
}
