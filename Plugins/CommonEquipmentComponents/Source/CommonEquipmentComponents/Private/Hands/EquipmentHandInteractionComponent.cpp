#include "Hands/EquipmentHandInteractionComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GlobalSystems/EquipmentGlobalSystem_EquipmentActor.h"
#include "Math/UnrealMathUtility.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentHandInteractionComponent)

namespace UE::CommonEquipment::Hands
{
	using EHand = EEquipmentHand;
	using EUse = EEquipmentHandUse;
	using ERole = EEquipmentHandRole;

	[[nodiscard]] static uint8 Mask(EEquipmentHands Hands)
	{
		return static_cast<uint8>(Hands);
	}

	[[nodiscard]] static EHand ResolveControl(EEquipmentControlHandPolicy Policy, EHand Preferred)
	{
		if (Policy == EEquipmentControlHandPolicy::AlwaysLeft) { return EHand::Left; }
		if (Policy == EEquipmentControlHandPolicy::AlwaysRight) { return EHand::Right; }
		return Preferred;
	}

	[[nodiscard]] static ERole Role(EUse Use, bool bControl)
	{
		if (bControl) { return Use == EUse::TwoHanded || Use == EUse::ControlOnly ? ERole::Control : ERole::Free; }
		return Use == EUse::TwoHanded || Use == EUse::SupportOnly ? ERole::Support : ERole::Free;
	}

	[[nodiscard]] static uint8 Occupied(EUse Use, EHand Control)
	{
		return (Role(Use, Control == EHand::Left) == ERole::Free ? 0 : Mask(EEquipmentHands::Left))
			| (Role(Use, Control == EHand::Right) == ERole::Free ? 0 : Mask(EEquipmentHands::Right));
	}

	[[nodiscard]] static const FEquipmentComponent_HandInteraction* Config(const UEquipmentInstance& Item)
	{
		const auto* Definition{ Item.GetDefinition() };
		return Definition ? Definition->FindComponent<FEquipmentComponent_HandInteraction>() : nullptr;
	}

	[[nodiscard]] static const FEquipmentHoldingMode* Mode(const UEquipmentInstance& Item, const FEquipmentHandBinding* Binding)
	{
		const auto* Settings{ Binding ? Config(Item) : nullptr };
		return Settings && Settings->HoldingModes.IsValidIndex(Binding->ModeIndex) ? &Settings->HoldingModes[Binding->ModeIndex] : nullptr;
	}
}

UEquipmentHandInteractionComponent::UEquipmentHandInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UEquipmentHandInteractionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, Plan, Params);
}

void UEquipmentHandInteractionComponent::BeginPlay()
{
	Super::BeginPlay();
	bShuttingDown = false;
	if (auto* Pawn{ Cast<APawn>(GetOwner()) }; Pawn && Pawn->HasAuthority())
	{
		Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::ControllerChanged);
	}
}

void UEquipmentHandInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bShuttingDown = true;
	if (auto* Pawn{ Cast<APawn>(GetOwner()) })
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::ControllerChanged);
	}
	if (auto* World{ GetWorld() }) { World->GetTimerManager().ClearTimer(TransitionTimer); }
	Reservations.Reset();
	Plan = {};
	auto Previous{ MoveTemp(Participants) };
	for (auto& Participant : Previous)
	{
		if (auto* Item{ Participant.Item.Get() })
		{
			Item->OnCheckTrigger.RemoveAll(this);
			UEquipmentGlobalSystem_EquipmentActor::RefreshWieldedAttachment(*Item);
		}
		StopPresentation(Participant);
	}
	Super::EndPlay(EndPlayReason);
}

void UEquipmentHandInteractionComponent::ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (CanChange() && OldController != NewController)
	{
		Reservations.Reset();
		Rebuild();
	}
}

UEquipmentHandInteractionComponent* UEquipmentHandInteractionComponent::Find(const UEquipmentInstance& Item)
{
	auto* Owner{ Item.GetOwnerActor() };
	auto* Hands{ Owner ? Owner->FindComponentByClass<UEquipmentHandInteractionComponent>() : nullptr };
	return IsValid(Hands) && !Hands->bShuttingDown ? Hands : nullptr;
}

void UEquipmentHandInteractionComponent::SetParticipating(UEquipmentInstance& Item, bool bActive)
{
	if (bShuttingDown) { return; }
	const int32 Index{ Participants.IndexOfByPredicate([&Item](const auto& Entry) { return Entry.Item.Get() == &Item; }) };
	if (bActive == (Index != INDEX_NONE)) { return; }
	if (bActive)
	{
		Participants.AddDefaulted_GetRef().Item = &Item;
		Item.OnCheckTrigger.AddUObject(this, &ThisClass::CheckTrigger);
	}
	else
	{
		auto Previous{ Participants[Index] };
		Participants.RemoveAt(Index);
		Item.OnCheckTrigger.RemoveAll(this);
		StopPresentation(Previous);
	}
	if (CanChange()) { Rebuild(); }
	else { RefreshPresentation(); }
}

bool UEquipmentHandInteractionComponent::CanChange() const
{
	return !bShuttingDown && GetOwner() && GetOwner()->HasAuthority();
}

bool UEquipmentHandInteractionComponent::HasActiveReload() const
{
	for (const auto& Participant : Participants)
	{
		const auto* Item{ Participant.Item.Get() };
		if (!Item) { continue; }
		bool bReloading{};
		Item->ForEachTreeNodeCanonical([&bReloading](UEquipmentInstance& Node, int32)
		{
			const auto* Definition{ Node.GetDefinition() };
			for (int32 Index{}; Definition && !bReloading && Index < Definition->GetNumComponents(); ++Index)
			{
				const auto* State{ Node.GetReplicatedStateView(Index).GetPtr<FComponentState_Resource>() };
				bReloading = State && State->Reload.bIsReloading;
			}
		});
		if (bReloading) { return true; }
	}
	return false;
}

const FEquipmentHandBinding* UEquipmentHandInteractionComponent::Binding(const UEquipmentInstance& Item) const
{
	// A predicted stow can arrive before the replicated plan drops this serial.
	if (!Participants.ContainsByPredicate([&Item](const auto& Entry) { return Entry.Item.Get() == &Item; })) { return nullptr; }
	return Plan.Bindings.FindByPredicate([Serial = Item.GetInstanceSerialId()](const auto& Entry) { return Entry.Serial == Serial; });
}

const FEquipmentHoldingPose* UEquipmentHandInteractionComponent::FindHoldingPose(const UEquipmentInstance& Item)
{
	const auto* Hands{ Find(Item) };
	const auto* Choice{ Hands ? Hands->Binding(Item) : nullptr };
	const auto* Mode{ UE::CommonEquipment::Hands::Mode(Item, Choice) };
	return Mode ? &Mode->Pose(Choice->Control) : nullptr;
}

bool UEquipmentHandInteractionComponent::GetHoldingState(const UEquipmentInstance* Item, FEquipmentHoldingState& OutState)
{
	using namespace UE::CommonEquipment::Hands;
	OutState = {};
	const auto* Root{ IsValid(Item) ? Item->GetRootInstance() : nullptr };
	const auto* Hands{ Root ? Find(*Root) : nullptr };
	const auto* Choice{ Hands ? Hands->Binding(*Root) : nullptr };
	if (!Choice) { return false; }
	OutState.ControlHand = Choice->Control;
	OutState.bTransitioning = Choice->TransitionEnd > 0.;
	const auto* Selected{ Mode(*Root, Choice) };
	if (Selected)
	{
		OutState.Mode = Selected->Name;
		OutState.LeftHand = Role(Selected->HandUse, Choice->Control == EHand::Left);
		OutState.RightHand = Role(Selected->HandUse, Choice->Control == EHand::Right);
		OutState.Capabilities = Selected->Capabilities;
	}
	else { OutState.bConflict = true; }
	if (!Selected || OutState.bTransitioning)
	{
		OutState.Capabilities.bCanFire = false;
		OutState.Capabilities.bCanReload = false;
		OutState.Capabilities.bCanAim = false;
		OutState.Capabilities.bCanSprint = false;
	}
	return true;
}

void UEquipmentHandInteractionComponent::CheckTrigger(const UEquipmentInstance& Root, bool& bBlocked) const
{
	const auto* Choice{ Binding(Root) };
	const auto* Selected{ UE::CommonEquipment::Hands::Mode(Root, Choice) };
	if (!Selected || Choice->TransitionEnd > 0. || !Selected->Capabilities.bCanFire) { bBlocked = true; }
}

bool UEquipmentHandInteractionComponent::TryPlan(const TArray<FReservation>& Requests, EEquipmentHand Control, FEquipmentHandPlan& Out) const
{
	using namespace UE::CommonEquipment::Hands;
	Out = {};
	Out.PreferredControl = Control;
	uint8 Used{};
	bool bAllowCarry{ true };
	for (const auto& Reservation : Requests)
	{
		const uint8 Bits{ Mask(Reservation.Request.Hands) };
		if (Used & Bits) { return false; }
		Used |= Bits;
		bAllowCarry &= Reservation.Request.bAllowCarry;
	}
	Out.Reserved = static_cast<EEquipmentHands>(Used);

	// Each suffix has only four possible occupancy masks. Backtrack when a later item needs a fixed hand.
	TArray<uint8> Failed;
	Failed.SetNumZeroed(Participants.Num());
	const auto Solve{ [&](auto&& Self, int32 Index, uint8 Taken) -> bool
	{
		if (Index == Participants.Num()) { return true; }
		if (Failed[Index] & (1 << Taken)) { return false; }
		const auto* Item{ Participants[Index].Item.Get() };
		const auto* Settings{ Item ? Config(*Item) : nullptr };
		if (!Settings) { return false; }
		const auto Side{ ResolveControl(Settings->ControlHandPolicy, Control) };
		const auto* Previous{ Binding(*Item) };
		for (int32 ModeIndex{}; ModeIndex < Settings->HoldingModes.Num(); ++ModeIndex)
		{
			const auto& Candidate{ Settings->HoldingModes[ModeIndex] };
			if (Candidate.Name.IsNone() || (!bAllowCarry && (Candidate.HandUse == EUse::SupportOnly || Candidate.HandUse == EUse::HandsFree))) { continue; }
			const uint8 Bits{ Occupied(Candidate.HandUse, Side) };
			if (Taken & Bits) { continue; }
			auto& Entry{ Out.Bindings.AddDefaulted_GetRef() };
			Entry.Serial = Item->GetInstanceSerialId();
			Entry.ModeIndex = ModeIndex;
			Entry.Control = Side;
			if (Previous && Previous->ModeIndex == ModeIndex && Previous->Control == Side)
			{
				Entry.TransitionEnd = Previous->TransitionEnd;
			}
			else if (Previous && GetWorld() && Candidate.EnterDuration > 0.f && FMath::IsFinite(Candidate.EnterDuration))
			{
				Entry.TransitionEnd = Item->GetOwningManager()->GetServerWorldTimeSeconds() + Candidate.EnterDuration;
			}
			if (Self(Self, Index + 1, Taken | Bits)) { return true; }
			Out.Bindings.Pop();
		}
		Failed[Index] |= 1 << Taken;
		return false;
	} };
	return Solve(Solve, 0, Used);
}

FEquipmentHandReservationHandle UEquipmentHandInteractionComponent::RequestHands(const FEquipmentHandRequest& Request)
{
	using namespace UE::CommonEquipment::Hands;
	const uint8 Bits{ Mask(Request.Hands) };
	if (!CanChange() || !Bits || Bits > Mask(EEquipmentHands::Both) || HasActiveReload()) { return {}; }
	if (!Request.bAllowGripTransition)
	{
		for (const auto& Participant : Participants)
		{
			const auto* Item{ Participant.Item.Get() };
			const auto* Choice{ Item ? Binding(*Item) : nullptr };
			const auto* Held{ Item ? Mode(*Item, Choice) : nullptr };
			if (!Held || Choice->TransitionEnd > 0. || (Occupied(Held->HandUse, Choice->Control) & Bits)) { return {}; }
		}
	}

	// Try the least disruptive change first. A failed plan never consumes a handle or displaces a caller.
	auto NextRequests{ Reservations };
	NextRequests.RemoveAll([&](const auto& Other)
	{
		return (Mask(Other.Request.Hands) & Bits) && Other.Request.Priority < Request.Priority;
	});
	const uint64 Id{ LastId + 1 };
	NextRequests.Add(FReservation{ Id, Request });
	FEquipmentHandPlan Next;
	if (!TryPlan(NextRequests, Plan.PreferredControl, Next))
	{
		// Disjoint requests can still compete for the one hand required to hold an item.
		NextRequests.RemoveAll([&](const auto& Other) { return Other.Request.Priority < Request.Priority; });
		if (!TryPlan(NextRequests, Plan.PreferredControl, Next)) { return {}; }
	}

	FEquipmentHandReservationHandle Handle;
	Handle.Owner = this;
	Handle.Id = LastId = Id;
	Reservations = MoveTemp(NextRequests);
	Commit(MoveTemp(Next));
	return Handle;
}

bool UEquipmentHandInteractionComponent::ReleaseHands(FEquipmentHandReservationHandle Handle)
{
	if (!CanChange() || Handle.Owner.Get() != this
		|| !Reservations.RemoveAll([&](const auto& Entry) { return Handle.Id == Entry.Id; })) { return false; }
	Rebuild();
	return true;
}

EEquipmentHandReservationStatus UEquipmentHandInteractionComponent::GetReservationStatus(FEquipmentHandReservationHandle Handle) const
{
	using EStatus = EEquipmentHandReservationStatus;
	if (Handle.Owner.Get() != this) { return EStatus::Invalid; }
	const auto* Live{ Reservations.FindByPredicate([&](const auto& Entry) { return Handle.Id == Entry.Id; }) };
	if (!Live) { return EStatus::Invalid; }
	return Live->bGranted ? EStatus::Granted : EStatus::Pending;
}

bool UEquipmentHandInteractionComponent::SetControlHand(EEquipmentHand Hand)
{
	if (!CanChange() || (Hand != EEquipmentHand::Left && Hand != EEquipmentHand::Right)) { return false; }
	if (Plan.PreferredControl == Hand) { return true; }
	FEquipmentHandPlan Next;
	if (HasActiveReload() || !TryPlan(Reservations, Hand, Next)) { return false; }
	Commit(MoveTemp(Next));
	return true;
}

void UEquipmentHandInteractionComponent::Rebuild()
{
	Participants.RemoveAll([](const auto& Entry) { return !Entry.Item.IsValid(); });
	FEquipmentHandPlan Next;
	if (!TryPlan(Reservations, Plan.PreferredControl, Next))
	{
		// At most two disjoint reservations. Retain the highest priority compatible subset.
		auto Candidates{ MoveTemp(Reservations) };
		Candidates.StableSort([](const auto& A, const auto& B) { return A.Request.Priority > B.Request.Priority; });
		for (const auto& Candidate : Candidates)
		{
			Reservations.Add(Candidate);
			if (TryPlan(Reservations, Plan.PreferredControl, Next))
			{
				Commit(MoveTemp(Next));
				return;
			}
			Reservations.Reset();
		}
		if (!TryPlan(Reservations, Plan.PreferredControl, Next))
		{
			// An external equipment change can make even the unreserved layout impossible.
			for (const auto& Participant : Participants)
			{
				auto& Entry{ Next.Bindings.AddDefaulted_GetRef() };
				Entry.Serial = Participant.Item->GetInstanceSerialId();
				Entry.Control = Plan.PreferredControl;
			}
		}
	}
	Commit(MoveTemp(Next));
}

void UEquipmentHandInteractionComponent::Commit(FEquipmentHandPlan&& Next)
{
	Plan = MoveTemp(Next);
	CompleteTransitions();
}

void UEquipmentHandInteractionComponent::CompleteTransitions()
{
	if (!CanChange()) { return; }
	if (auto* World{ GetWorld() })
	{
		double Delay{};
		const auto* Manager{ GetOwner()->FindComponentByClass<UEquipmentManagerComponent>() };
		const double Now{ Manager ? Manager->GetServerWorldTimeSeconds() : World->GetTimeSeconds() };
		for (auto& Entry : Plan.Bindings)
		{
			if (Entry.TransitionEnd <= 0.) { continue; }
			const double Remaining{ Entry.TransitionEnd - Now };
			if (Remaining <= UE_KINDA_SMALL_NUMBER) { Entry.TransitionEnd = 0.; }
			else if (Delay <= 0. || Delay > Remaining) { Delay = Remaining; }
		}
		auto& Timers{ World->GetTimerManager() };
		Timers.ClearTimer(TransitionTimer);
		if (Delay > 0.)
		{
			Timers.SetTimer(TransitionTimer, this, &ThisClass::CompleteTransitions, static_cast<float>(Delay));
		}
	}
	if (!Plan.Bindings.ContainsByPredicate([](const auto& Entry) { return Entry.TransitionEnd > 0.; }))
	{
		// A new transition for the other hand must never demote an existing grant.
		for (auto& Reservation : Reservations) { Reservation.bGranted = true; }
	}
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Plan, this);
	RefreshPresentation();
}

void UEquipmentHandInteractionComponent::OnRep_Plan()
{
	RefreshPresentation();
}

void UEquipmentHandInteractionComponent::StopPresentation(FParticipant& Participant)
{
	auto* Graph{ Participant.Graph.Get() };
	auto* Montage{ Participant.Montage.Get() };
	const int32 Playback{ Participant.Playback };
	Participant.Graph.Reset();
	Participant.Montage.Reset();
	Participant.Playback = INDEX_NONE;
	Participant.PresentedEnd = 0.;
	const auto* Active{ Graph && Montage ? Graph->GetActiveInstanceForMontage(Montage) : nullptr };
	if (Active && Active->GetInstanceID() == Playback) { Graph->Montage_Stop(0.1f, Montage); }
}

void UEquipmentHandInteractionComponent::RefreshPresentation()
{
	// Attachment and animation callbacks may themselves change equipment or reservations.
	const uint64 Revision{ ++PresentationRevision };
	for (int32 Index{}; Index < Participants.Num(); ++Index)
	{
		auto* Item{ Participants[Index].Item.Get() };
		if (!Item) { continue; }
		UEquipmentGlobalSystem_EquipmentActor::RefreshWieldedAttachment(*Item);
		if (Revision != PresentationRevision || bShuttingDown) { return; }
		const auto* Choice{ Binding(*Item) };
		const double End{ Choice ? Choice->TransitionEnd : 0. };
		const auto& Previous{ Participants[Index] };
		if (End == Previous.PresentedEnd && (End <= 0.
			|| (Choice->Control == Previous.PresentedControl && Choice->ModeIndex == Previous.PresentedMode))) { continue; }
		StopPresentation(Participants[Index]);
		if (Revision != PresentationRevision || bShuttingDown) { return; }
		if (End <= 0. || !GetWorld() || GetWorld()->IsNetMode(NM_DedicatedServer)) { continue; }
		const auto* Selected{ UE::CommonEquipment::Hands::Mode(*Item, Choice) };
		auto* Montage{ Selected ? Selected->Pose(Choice->Control).EnterMontage.Get() : nullptr };
		if (!Montage || Montage->RateScale <= 0.f || Selected->EnterDuration <= 0.f) { continue; }
		auto* Manager{ Item->GetOwningManager() };
		FGameplayTag Point{ Selected->Pose(Choice->Control).AttachPoint };
		FEquipmentSlotStateSnapshot Slot;
		if (!Point.IsValid() && Manager->GetEffectiveSlotState(Item->GetSlotTag(), Slot)) { Point = Slot.ActiveWieldingPoint; }
		FEquipmentAttachTarget Target;
		auto* Mesh{ Manager->FindAttachTarget(Point, Target) ? Cast<USkeletalMeshComponent>(Target.TargetComponent.Get()) : nullptr };
		if (!Mesh) { Mesh = GetOwner()->FindComponentByClass<USkeletalMeshComponent>(); }
		auto* Graph{ Mesh && Mesh->bEnableAnimation ? Mesh->GetAnimInstance() : nullptr };
		const double Remaining{ End - Manager->GetServerWorldTimeSeconds() };
		const float Length{ Montage->GetPlayLength() };
		if (!Graph || Remaining <= 0. || Length <= 0.f) { continue; }
		const float Rate{ Length / (Selected->EnterDuration * Montage->RateScale) };
		const float Start{ Length * FMath::Clamp(1.f - static_cast<float>(Remaining) / Selected->EnterDuration, 0.f, 1.f) };
		Participants[Index].PresentedEnd = End;
		Participants[Index].PresentedMode = Choice->ModeIndex;
		Participants[Index].PresentedControl = Choice->Control;
		const float Played{ Graph->Montage_Play(Montage, Rate, EMontagePlayReturnType::MontageLength, Start, false) };
		if (Revision != PresentationRevision || bShuttingDown) { return; }
		if (const auto* Active{ Graph->GetActiveInstanceForMontage(Montage) }; Played > 0.f && Active)
		{
			Participants[Index].Graph = Graph;
			Participants[Index].Montage = Montage;
			Participants[Index].Playback = Active->GetInstanceID();
		}
	}
	OnHandsChanged.Broadcast();
}
