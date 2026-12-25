#include "EquipmentReloadTracking.h"

#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentReloadTracking)

IMPLEMENT_MODULE(FDefaultModuleImpl, GameplayModularEquipmentXR)

namespace UE::Equipment::Tracking
{
	constexpr double MaxAge{ 0.25 };
	constexpr double SampleInterval{ 1.0 / 60.0 };
	using EMotion = EEquipmentReloadMotion;
}

bool FEquipmentReloadStroke::Observe(const FEquipmentReloadAnchor& A, const FEquipmentReloadPose& Sample,
	const FTransform& Weapon, const FVector& Shoulder, double Now)
{
	using namespace UE::Equipment::Tracking;
	if (!FMath::IsFinite(Sample.ServerTime) || Sample.ServerTime <= LastSample || Sample.ServerTime < Now - MaxAge
		|| Sample.ServerTime > Now + 0.05 || Sample.Position.ContainsNaN() || Sample.Orientation.ContainsNaN()
		|| !Sample.Orientation.IsNormalized() || !Weapon.IsValid() || !A.Local.IsValid()) { return false; }
	const FTransform Port{ A.Local * Weapon };
	const FVector Pos{ Port.InverseTransformPositionNoScale(Sample.Position) };
	const double Delta{ Sample.ServerTime - LastSample };
	const bool bPlausible{ LastSample < 0 || (Delta <= MaxAge && FVector::Distance(Sample.Position, LastPosition) <= 3 + 1200 * Delta) };
	LastSample = Sample.ServerTime;
	LastPosition = Sample.Position;
	if (!bPlausible || FVector::Distance(Shoulder, Sample.Position) > A.Reach || Pos.Y * Pos.Y + Pos.Z * Pos.Z > FMath::Square(A.Radius)
		|| FMath::RadiansToDegrees(Port.GetRotation().AngularDistance(Sample.Orientation)) > A.Angle)
	{
		bArmed = bPulled = bSeated = false;
		return false;
	}
	const bool bOutward{ A.Motion == EMotion::Eject || A.Motion == EMotion::PullReturn };
	const double Depth{ bOutward ? -Pos.X : Pos.X };
	bSeated = Depth >= A.Travel - A.Hysteresis;
	if (bComplete) { return false; }
	if (!bArmed)
	{
		bArmed = bOutward ? FMath::Abs(Depth) <= A.Release : Depth <= -A.Release;
		return false;
	}
	if (Depth >= A.Travel) { bPulled = true; }
	bComplete = bPulled && (A.Motion != EMotion::PullReturn || FMath::Abs(Depth) <= A.Release);
	return bComplete;
}

UEquipmentReloadTracking::UEquipmentReloadTracking()
{
	SetIsReplicatedByDefault(true);
}

void UEquipmentReloadTracking::Connect(UEquipmentManagerComponent* InManager)
{
	if (!InManager || GetOwner() != InManager->GetOwner()) { return; }
	Manager = InManager;
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(InManager) })
	{
		if (GetOwner()->HasAuthority()) { Reload->SetPhysicalReloadSource(this); }
	}
}

void UEquipmentReloadTracking::SetTracked(bool bAvailable)
{
	if (!Manager.IsValid() || !GetOwner()->HasAuthority()) { return; }
	bTracked = bAvailable;
	if (!bTracked && ActiveToken) { Drop(ActiveToken); }
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) }) { Reload->RevalidateReloads(); }
}

const FEquipmentReloadAnchor* UEquipmentReloadTracking::Resolve(const UEquipmentInstance& Source, FGameplayTag Action) const
{
	const FEquipmentReloadAnchor* Result{};
	for (const auto& A : Anchors)
	{
		if (A.Action != Action || (A.WeaponType.IsValid() && (!Source.GetDefinition()
			|| !Source.GetDefinition()->PartTags.HasTagExact(A.WeaponType)))) { continue; }
		if (Result || !A.Local.IsValid() || !(A.Travel > A.Release + A.Hysteresis && A.Release > 0 && A.Hysteresis >= 0
			&& A.Angle >= 0 && A.Angle <= 180 && A.Radius > 0 && A.Radius <= A.Reach && A.Reach <= 250)) { return nullptr; }
		Result = &A;
	}
	return Result;
}

bool UEquipmentReloadTracking::Supports(const UEquipmentInstance& Source, FGameplayTag Action) const
{
	const auto* Slot{ Manager.IsValid() ? Manager->FindRootSlotEntryForInstance(&Source) : nullptr };
	return bTracked && Slot && OffHandPoint.IsValid() && DominantPoint.IsValid() && OffHandPoint != DominantPoint
		&& (Slot->ActiveWieldingPoint == OffHandPoint || Slot->ActiveWieldingPoint == DominantPoint) && Resolve(Source, Action);
}

int64 UEquipmentReloadTracking::Grip(UEquipmentInstance& Source, const FEquipmentReloadEntryKey& Entry, FGameplayTag Action,
	FGameplayTag Hand, FGameplayTag ObjectType, UObject* Object, const FTransform& Weapon)
{
	if (!GetOwner()->HasAuthority() || ActiveToken || !IsValid(Object) || Consumed.Contains(Object) || !Weapon.IsValid()
		|| !Supports(Source, Action) || Entry.Run.Request.SourceSerial != Source.GetInstanceSerialId()) { return 0; }
	const auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) };
	const auto WeaponHand{ Manager->FindRootSlotEntryForInstance(&Source)->ActiveWieldingPoint };
	const auto* Host{ Source.ResolveReloadHostBySerial(Entry.HostSerial) };
	if (!Host) { return 0; }
	const auto* Anchor{ Resolve(Source, Action) };
	FEquipmentReloadStepResult Step;
	if (Hand != (WeaponHand == OffHandPoint ? DominantPoint : OffHandPoint) || Anchor->ObjectType != ObjectType
		|| !Host->QueryReloadStep(Entry.ResourceIdTag, Step) || Step.Key != Entry || !Step.bWaitingForInteraction
		|| (Action != Step.InteractionTag && Action != Step.FinishLoopTag)
		|| !Reload || !Reload->HasReloadBinding(*Host, Entry.ComponentIndex, Source.GetInstanceSerialId(), Action, true)) { return 0; }
	OpenWells.RemoveAll([](const FOpenWell& Well) { return !Well.Host.IsValid(); });
	if (Anchor->Motion == EEquipmentReloadMotion::Eject && OpenWells.ContainsByPredicate([&](const FOpenWell& Well)
	{
		return Well.Host.Get() == Host && Well.Pool == Entry.ComponentIndex;
	})) { return 0; }
	Grant = &Source;
	LoadingHand = Hand;
	Prop = Object;
	WeaponTransform = Weapon;
	Target = *Anchor;
	Key = Entry;
	Stroke = {};
	bHolding = true;
	ActiveToken = ++NextToken;
	Client_Token(ActiveToken, Action);
	GetWorld()->GetTimerManager().SetTimer(Timeout, this, &ThisClass::Expire, 0.3f, false);
	return ActiveToken;
}

void UEquipmentReloadTracking::UpdateWeapon(const FTransform& Transform)
{
	if (Transform.IsValid()) { WeaponTransform = Transform; }
}

void UEquipmentReloadTracking::Client_Token_Implementation(int64 Id, FGameplayTag Action)
{
	ActiveToken = Id;
	Target.Action = Action;
	LocalPreview = {};
}

void UEquipmentReloadTracking::SubmitPose(const FEquipmentReloadPose& Sample)
{
	using namespace UE::Equipment::Tracking;
	if (!Manager.IsValid() || !ActiveToken || Sample.Token != ActiveToken) { return; }
	const double Now{ Manager->GetServerWorldTimeSeconds() };
	if (Now - SentAt < SampleInterval) { return; }
	SentAt = Now;
	if (GetOwner()->HasAuthority()) { ReadPose(Sample); return; }
	if (const auto* Anchor{ Anchors.FindByPredicate([&](const auto& A) { return A.Action == Target.Action; }) })
	{
		if (LocalPreview.Observe(*Anchor, Sample, WeaponTransform, GetOwner()->GetActorLocation(), Now))
		{
			OnContact.Broadcast(ActiveToken, Target.Action);
		}
	}
	Server_Pose(Sample);
}

void UEquipmentReloadTracking::Server_Pose_Implementation(const FEquipmentReloadPose& Sample)
{
	ReadPose(Sample);
}

void UEquipmentReloadTracking::ReadPose(const FEquipmentReloadPose& Sample)
{
	if (!Manager.IsValid() || !bHolding || !ActiveToken || Sample.Token != ActiveToken || Sample.Hand != LoadingHand) { return; }
	const double Now{ Manager->GetServerWorldTimeSeconds() };
	if (Now - LastReceived < 0.008) { return; }
	LastReceived = Now;
	const double Last{ Stroke.LastSample };
	const bool bEdge{ Stroke.Observe(Target, Sample, WeaponTransform, GetOwner()->GetActorLocation(), Now) };
	if (Stroke.LastSample == Last) { return; }
	GetWorld()->GetTimerManager().SetTimer(Timeout, this, &ThisClass::Expire, 0.3f, false);
	if (bReserved && !StillValid(Key, ActiveToken)) { if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) }) { Reload->RevalidateReloads(); } return; }
	if (bEdge)
	{
		const int64 Id{ ActiveToken };
		if (GetOwner()->GetNetMode() != NM_DedicatedServer) { OnContact.Broadcast(Id, Target.Action); }
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) })
		{
			Reload->RequestPhysicalReload(Grant.Get(), Key, Target.Action, Id);
		}
		if (Id == ActiveToken && !bReserved) { Drop(Id); }
	}
}

bool UEquipmentReloadTracking::Reserve(const FEquipmentReloadEntryKey& Entry, FGameplayTag Action, int64 Id)
{
	if (bReserved || Target.Action != Action || !StillValid(Entry, Id)) { return false; }
	bReserved = true;
	return true;
}

bool UEquipmentReloadTracking::StillValid(const FEquipmentReloadEntryKey& Entry, int64 Id) const
{
	using namespace UE::Equipment::Tracking;
	if (!ActiveToken || Id != ActiveToken || Key != Entry || !Grant.IsValid() || !Supports(*Grant, Target.Action)
		|| !Stroke.bComplete || LoadingHand == Manager->FindRootSlotEntryForInstance(Grant.Get())->ActiveWieldingPoint) { return false; }
	const bool bContinuous{ Target.Motion == EMotion::Insert || Target.Motion == EMotion::Seat };
	return !bContinuous || (Prop.IsValid() && bHolding && Stroke.bSeated
		&& Manager->GetServerWorldTimeSeconds() - Stroke.LastSample <= MaxAge);
}

void UEquipmentReloadTracking::Drop(int64 Token)
{
	if (!Token || Token != ActiveToken || !GetOwner()->HasAuthority()) { return; }
	bHolding = false;
	if (bReserved && Manager.IsValid())
	{
		if (StillValid(Key, ActiveToken)) { GetWorld()->GetTimerManager().ClearTimer(Timeout); }
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) }) { Reload->RevalidateReloads(); }
	}
	else { Release(Key, Token, false, false); }
}

void UEquipmentReloadTracking::Expire()
{
	SetTracked(false);
}

void UEquipmentReloadTracking::Retire(const FEquipmentReloadEntryKey& Entry)
{
	if (Entry == Key && ActiveToken && !bReserved) { Release(Entry, ActiveToken, false, false); }
}

void UEquipmentReloadTracking::Release(const FEquipmentReloadEntryKey& Entry, int64 Id, bool bAccepted, bool bTransferred)
{
	if (!Id || Id != ActiveToken || Entry != Key) { return; }
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(Timeout); }
	const auto Action{ Target.Action };
	ActiveToken = 0;
	bHolding = bReserved = false;
	if (bTransferred && Prop.IsValid() && Target.Motion == EEquipmentReloadMotion::Insert)
	{
		for (auto It{ Consumed.CreateIterator() }; It; ++It) { if (!It->IsValid()) { It.RemoveCurrent(); } }
		Consumed.Add(Prop);
	}
	if (Target.Motion == EEquipmentReloadMotion::Insert && !bTransferred) { bAccepted = false; }
	if (auto* Host{ bAccepted && Grant.IsValid() ? Grant->ResolveReloadHostBySerial(Entry.HostSerial) : nullptr })
	{
		if (Target.Motion == EEquipmentReloadMotion::Eject) { OpenWells.Add(FOpenWell{ Host, Entry.ComponentIndex }); }
		if (Target.Motion == EEquipmentReloadMotion::Seat)
		{
			OpenWells.RemoveAll([&](const FOpenWell& Well) { return Well.Host.Get() == Host && Well.Pool == Entry.ComponentIndex; });
		}
	}
	Grant.Reset();
	Prop.Reset();
	Client_Result(Id, Action, bTransferred);
	OnPropResult.Broadcast(Id, bAccepted, bTransferred);
}

void UEquipmentReloadTracking::Client_Result_Implementation(int64 Id, FGameplayTag Action, bool bPaid)
{
	if (ActiveToken == Id) { ActiveToken = 0; }
	if (bPaid && Id > LastFeedback)
	{
		LastFeedback = Id;
		OnConfirmedTransfer.Broadcast(Id, Action);
	}
}

void UEquipmentReloadTracking::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		SetTracked(false);
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager.Get()) }) { Reload->SetPhysicalReloadSource(nullptr); }
	}
	Super::EndPlay(Reason);
}
