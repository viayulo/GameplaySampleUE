#include "ViewModels/EquipmentHUDSource.h"

#include "ViewModels/EquipmentHUDViewModel.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "Components/EquipmentComponent_HUD.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Layout/Geometry.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerMode.h"
#include "Containers/Set.h"
#include "StructUtils/StructView.h"
#include "Templates/Casts.h"

void FEquipmentHUDSource::Bind(UEquipmentHUDViewModel& ViewModel, UEquipmentInstance& Source, const FGameplayTag Resource)
{
	View = &ViewModel;
	RootResourceId = Resource;
	auto* Root{ Source.GetRootInstance() };
	if (!Root) return;
	BoundRoot = Root;
	ModuleHandle = Root->OnActiveModuleChanged.AddSP(this, &FEquipmentHUDSource::RefreshActiveModule);
	TreeHandle = Root->OnAttachmentTreeChanged.AddSP(this, &FEquipmentHUDSource::RefreshActiveModule);
	auto* Item{ Root->GetEffectiveActiveModuleInstance() };
	if (!Item) return;
	BoundInstance = Item;
	ResourceIdTag = Resource;
	if (Item != Root)
	{
		const auto* HUD{ Item->FindEffectiveComponentInPartition<FEquipmentComponent_HUD>() };
		ResourceIdTag = HUD ? HUD->ResourceIdTag : FGameplayTag{};
	}
	InstanceEventHandle = Item->OnEquipmentEventNative.AddSP(this, &FEquipmentHUDSource::HandleEquipmentEvent);
	ShotHandle = Item->OnShotFiredNative.AddSP(this, &FEquipmentHUDSource::HandleShotFired);
	ReplicatedStateHandle = Item->OnReplicatedStateChanged.AddSP(this, &FEquipmentHUDSource::HandleReplicatedStateChanged);
	ResourceStateHandle = Item->OnResourceStateChanged.AddSP(this, &FEquipmentHUDSource::HandleResourceStateChanged);
	if (auto* Manager{ Item->GetOwningManager() })
	{
		BoundManager = Manager;
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) })
		{
			ReloadInputHandle = Reload->OnReloadInputChanged.AddSP(this, &FEquipmentHUDSource::RefreshResource);
		}
		ReserveChangedHandle = Manager->OnReserveChangedNative.AddSP(this, &FEquipmentHUDSource::HandleReserveChanged);
		TriggerModeChangedHandle = Manager->OnTriggerModeChangedNative.AddSP(this, &FEquipmentHUDSource::HandleTriggerModeChanged);
	}
}

void FEquipmentHUDSource::Unbind()
{
	SetHitChannel({});
	View.Reset();
	if (auto* Root{ BoundRoot.Get() })
	{
		Root->OnActiveModuleChanged.Remove(ModuleHandle);
		Root->OnAttachmentTreeChanged.Remove(TreeHandle);
	}
	BoundRoot.Reset();
	if (UEquipmentInstance* Inst = BoundInstance.Get())
	{
		Inst->OnShotFiredNative.Remove(ShotHandle);
		if (InstanceEventHandle.IsValid())
		{
			Inst->OnEquipmentEventNative.Remove(InstanceEventHandle);
		}
		if (ReplicatedStateHandle.IsValid())
		{
			Inst->OnReplicatedStateChanged.Remove(ReplicatedStateHandle);
		}
		if (ResourceStateHandle.IsValid())
		{
			Inst->OnResourceStateChanged.Remove(ResourceStateHandle);
		}
	}

	if (UEquipmentManagerComponent* Manager = BoundManager.Get())
	{
		Manager->OnReserveChangedNative.Remove(ReserveChangedHandle);
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) })
		{
			Reload->OnReloadInputChanged.Remove(ReloadInputHandle);
		}
		if (TriggerModeChangedHandle.IsValid())
		{
			Manager->OnTriggerModeChangedNative.Remove(TriggerModeChangedHandle);
		}
	}
	BoundInstance.Reset();
	BoundManager.Reset();
}

void FEquipmentHUDSource::RefreshActiveModule()
{
	auto* Root{ BoundRoot.Get() };
	auto* Model{ View.Get() };
	if (!Root || !Model) return;
	auto* Current{ Root->GetEffectiveActiveModuleInstance() };
	if (BoundInstance.Get() != Current)
	{
		Model->InitializeForEquipment(Root, RootResourceId);
		return;
	}
	if (Current && Current != Root)
	{
		const auto* HUD{ Current->FindEffectiveComponentInPartition<FEquipmentComponent_HUD>() };
		ResourceIdTag = HUD ? HUD->ResourceIdTag : FGameplayTag{};
	}
	Model->RefreshAllFields();
}

void FEquipmentHUDSource::HandleShotFired(UEquipmentInstance& Instance)
{
	if (&Instance != BoundInstance.Get()) return;
	if (const UWorld* World{ Instance.GetWorld() })
	{
		LastShotTime = World->GetTimeSeconds();
	}
}

void FEquipmentHUDSource::SetHitChannel(const FGameplayTag Channel)
{
	if (HitChannel == Channel) return;
	HitSubscription.Reset();
	LastHitTime = -1.;
	bLastHitCritical = false;
	HitChannel = Channel;
	if (!Channel.IsValid()) return;

	const auto* Item{ BoundInstance.Get() };
	const auto* Provider{ Cast<IEquipmentReticleProvider>(Item ? Item->GetOwnerPawn() : nullptr) };
	if (Provider)
	{
		HitSubscription = Provider->ListenForEquipmentHits(Channel,
			FOnEquipmentHitConfirmed::CreateSP(this, &FEquipmentHUDSource::HandleConfirmedHit));
	}
}

void FEquipmentHUDSource::HandleConfirmedHit(const bool bCritical)
{
	const auto* Item{ BoundInstance.Get() };
	if (const auto* World{ Item ? Item->GetWorld() : nullptr })
	{
		const double Now{ World->GetTimeSeconds() };
		// Simultaneous pellets can arrive in either order.
		bLastHitCritical = bCritical || (LastHitTime == Now && bLastHitCritical);
		LastHitTime = Now;
	}
}

float FEquipmentHUDSource::GetShotPulse(const float Duration) const
{
	return GetPulse(LastShotTime, Duration);
}

float FEquipmentHUDSource::GetPulse(const double Start, const float Duration) const
{
	const UEquipmentInstance* const Instance{ BoundInstance.Get() };
	const UWorld* const World{ Instance ? Instance->GetWorld() : nullptr };
	if (!World || Start < 0.0 || Duration <= 0.0f)
	{
		return 0.0f;
	}
	const double Age{ World->GetTimeSeconds() - Start };
	return Age < 0.0 ? 0.0f : FMath::Max(0.0f, 1.0f - static_cast<float>(Age / Duration));
}

FEquipmentHUDSource::FReticle FEquipmentHUDSource::ReadReticle(const FEquipmentReticleStyle& Style) const
{
	const UEquipmentInstance* const Instance{ BoundInstance.Get() };
	FEquipmentShotSolution Shot;
	const bool bValid{ Instance && Instance->QueryNextShot(Shot) };
	FReticle Data{ Shot.SpreadAngle, Shot.NormalizedSpread, Shot.ShotSequence, Shot.bIsMuzzleObstructed };
	const APawn* const Pawn{ Instance ? Instance->GetOwnerPawn() : nullptr };
	APlayerController* const Player{ Pawn ? Pawn->GetController<APlayerController>() : nullptr };
	if (Player && Player->GetLocalPlayer() && Player->GetViewTarget() == Pawn)
	{
		if (bValid)
		{
			FVector2D Point;
			const FVector2D Size{ UWidgetLayoutLibrary::GetPlayerScreenWidgetGeometry(Player).GetLocalSize() };
			if (Size.X > 0.0 && Size.Y > 0.0 &&
				UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Shot.EndPoint, Point, true))
			{
				Data.Offset = Point - Size * 0.5;
				Data.bProjected = true;
			}
		}
		if (Pawn->Implements<UEquipmentReticleProvider>())
		{
			Data.Feedback = IEquipmentReticleProvider::Execute_GetEquipmentReticleFeedback(Pawn, Shot, Style.DotMode);
			Data.Feedback.HitMarkerOpacity = FMath::Clamp(Data.Feedback.HitMarkerOpacity, 0.f, 1.f);
		}
		if (HitChannel.IsValid())
		{
			Data.Feedback.HitMarkerOpacity = GetPulse(LastHitTime, Style.HitMarkerDuration);
			Data.Feedback.bCriticalHit = bLastHitCritical && Data.Feedback.HitMarkerOpacity > 0.f;
		}
	}
	return Data;
}

FEquipmentHUDSource::FSlot FEquipmentHUDSource::ReadSlot() const
{
	UEquipmentInstance* Inst = BoundInstance.Get();
	UEquipmentManagerComponent* Manager = Inst ? Inst->GetOwningManager() : BoundManager.Get();

	const FGameplayTag NewSlotTag = BoundRoot.IsValid() ? BoundRoot->GetSlotTag() : FGameplayTag{};
	FGameplayTag NewWieldingPoint;
	EEquipmentSlotActivation NewActivationState = EEquipmentSlotActivation::Empty;
	FGameplayTagContainer NewOccupiedPoints;
	int32 NewEquippedCount = 0;

	if (Manager)
	{
		NewOccupiedPoints = Manager->GetOccupiedWieldingPoints();

		if (Inst && NewSlotTag.IsValid())
		{
			FEquipmentSlotStateSnapshot SelfSnap;
			if (Manager->GetEffectiveSlotState(NewSlotTag, SelfSnap) && SelfSnap.Instance.Get() == Inst->GetRootInstance())
			{
				NewWieldingPoint = SelfSnap.ActiveWieldingPoint;
				NewActivationState = SelfSnap.ActivationState;
			}
		}

		TSet<const UEquipmentInstance*> ActiveInstances;
		for (const FEquipmentSlotConfig& Config : Manager->GetSlotConfigs())
		{
			FEquipmentSlotStateSnapshot Snap;
			if (Manager->GetEffectiveSlotState(Config.SlotTag, Snap))
			{
				if (const UEquipmentInstance* ActiveInst = Snap.Instance.Get())
				{
					if (Snap.ActivationState == EEquipmentSlotActivation::Equipping
						|| Snap.ActivationState == EEquipmentSlotActivation::Equipped)
					{
						ActiveInstances.Add(ActiveInst);
					}
				}
			}
		}
		NewEquippedCount = ActiveInstances.Num();
	}
	return { NewSlotTag, NewWieldingPoint, NewActivationState, NewOccupiedPoints, NewEquippedCount };
}

bool FEquipmentHUDSource::NeedsContinuousRefresh(const float Progress) const
{
	const UEquipmentInstance* Inst = BoundInstance.Get();
	if (!Inst)
	{
		return false;
	}
	if (bResourceNeedsRefresh)
	{
		return true;
	}

	const int32 TriggerCompIdx = Inst->FindComponentIndexByType(FEquipmentComponent_TriggerMode::StaticStruct(), 0);
	if (TriggerCompIdx != INDEX_NONE)
	{
		if (const FComponentLocalState_TriggerMode* LocalState = Inst->GetLocalStateView(TriggerCompIdx).GetPtr<FComponentLocalState_TriggerMode>())
		{
			if (LocalState->Runtime.bTriggerHeld
				|| (Progress > KINDA_SMALL_NUMBER && Progress < (1.0f - KINDA_SMALL_NUMBER)))
			{
				return true;
			}
		}
	}

	return false;
}

FEquipmentHUDSource::FIdentity FEquipmentHUDSource::ReadIdentity()
{
	FIdentity Data;
	const auto* Item{ BoundInstance.Get() };
	if (!Item)
	{
		SetHitChannel({});
		return Data;
	}
	const auto* Def{ Item->GetDefinition() };
	if (const auto* Metadata{ Def ? Def->FindComponent<FEquipmentComponent_Metadata>() : nullptr })
	{
		Data.DisplayName = Metadata->DisplayName;
		Data.Description = Metadata->Description;
		Data.Manufacturer = Metadata->Manufacturer;
		Data.Icon = Metadata->Icon;
		Data.Tags = Metadata->MetadataTags;
	}
	const auto* HUD{ Item->FindEffectiveComponentInPartition<FEquipmentComponent_HUD>() };
	if (!HUD && BoundRoot.IsValid() && BoundRoot.Get() != Item)
	{
		HUD = BoundRoot->FindEffectiveComponentInPartition<FEquipmentComponent_HUD>();
	}
	if (HUD) Data.Style = HUD->ReticleStyle;
	SetHitChannel(HUD ? HUD->HitConfirmMessage : FGameplayTag{});
	return Data;
}

FEquipmentHUDSource::FTrigger FEquipmentHUDSource::ReadTrigger() const
{
	FTrigger Data;
	const auto* Item{ BoundInstance.Get() };
	const auto* Def{ Item ? Item->GetDefinition() : nullptr };
	if (!Def) return Data;
	const int32 Index{ Item->FindComponentIndexByType(FEquipmentComponent_TriggerMode::StaticStruct(), 0) };
	if (Index == INDEX_NONE) return Data;
	const auto* Config{ Def->GetComponentAt(Index).GetPtr<FEquipmentComponent_TriggerMode>() };
	if (!Config) return Data;
	const auto* Manager{ BoundManager.Get() };
	const auto* Rep{ Item->GetReplicatedStateView(Index).GetPtr<FComponentState_TriggerMode>() };
	Data.Index = Manager ? Manager->GetEffectiveTriggerModeIndex(Item, Index)
		: Rep && Rep->ActiveModeIndex != INDEX_NONE ? Rep->ActiveModeIndex : Config->DefaultModeIndex;
	const auto* Mode{ Config->GetModeAt(Data.Index) };
	if (!Mode) return Data;
	Data.Name = Mode->GetDisplayName();
	if (const auto* Local{ Item->GetLocalStateView(Index).GetPtr<FComponentLocalState_TriggerMode>() })
	{
		const auto* World{ Item->GetWorld() };
		const double Now{ Manager ? Manager->GetServerWorldTimeSeconds() : World ? World->GetTimeSeconds() : 0.0 };
		const auto& State{ Local->Runtime.ModeState };
		const FConstStructView ModeState{ State.IsValid() ? FConstStructView{ State.GetScriptStruct(), State.GetMemory() } : FConstStructView{} };
		Data.Progress = Mode->GetNormalizedProgress(Local->Runtime, ModeState, Now);
	}
	return Data;
}

bool FEquipmentHUDSource::ReadResource(FEquipmentResourceQuery& Out)
{
	const auto* Item{ BoundInstance.Get() };
	const bool bFound{ Item && Item->QueryResourceInfo(ResourceIdTag, Out) };
	if (!bFound) Out = {};
	ResolvedResourceIndex = Out.ResourceComponentIndex;
	ResolvedResourceIdTag = Out.ResourceIdTag;
	ReserveResourceTag = Out.ReserveResourceTag;
	bResourceNeedsRefresh = Out.bRequiresContinuousRefresh;
	return bFound;
}

bool FEquipmentHUDSource::ShouldShowPrompt() const
{
	return BoundInstance.IsValid() && BoundInstance->IsLocallyControlled();
}

void FEquipmentHUDSource::HandleEquipmentEvent(UEquipmentInstance& Instance, const FEquipmentEvent& Event)
{
	if (&Instance != BoundInstance.Get()) return;
	if (const auto* Reload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() })
	{
		if (Reload->bHistorical || Reload->ResourceComponentIndex != ResolvedResourceIndex ||
			Reload->ResourceIdTag != ResolvedResourceIdTag) return;
	}
	if (auto* Model{ View.Get() }) Model->RefreshDynamicFields();
}

void FEquipmentHUDSource::HandleReplicatedStateChanged(UEquipmentInstance& Instance, int32)
{
	if (&Instance == BoundInstance.Get() && View.IsValid()) View->RefreshAllFields();
}

void FEquipmentHUDSource::HandleResourceStateChanged(UEquipmentInstance& Instance, int32)
{
	if (&Instance == BoundInstance.Get()) RefreshResource();
}

void FEquipmentHUDSource::HandleReserveChanged(const FGameplayTag ChangedTag)
{
	if (!ChangedTag.IsValid() || ChangedTag == ReserveResourceTag) RefreshResource();
}

void FEquipmentHUDSource::HandleTriggerModeChanged(UEquipmentInstance& Instance, int32, int32)
{
	if (&Instance == BoundInstance.Get() && View.IsValid()) View->RefreshTriggerModeFields();
}

void FEquipmentHUDSource::RefreshResource()
{
	if (auto* Model{ View.Get() }) Model->RefreshResourceFields();
}
