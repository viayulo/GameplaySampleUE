#include "EquipmentInstance.h"

#include "EquipmentDefinition.h"
#include "EquipmentManagerComponent.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"

/** Rebind on every call. Mutable state never escapes to an ability. */
struct FEquipmentComponentDispatcher
{
	[[nodiscard]] static const FEquipmentTriggerMode* BindTrigger(const UEquipmentInstance& Item, const FEquipmentComponentSelector& Selector, int32& Index)
	{
		const auto* Definition{ Item.GetDefinition() };
		if (!Definition) { return nullptr; }
		Index = Definition->ResolveComponentIndex(FEquipmentComponent_TriggerMode::StaticStruct(), Selector);
		if (Index == INDEX_NONE) { return nullptr; }
		const auto* Config{ Definition->GetComponentAt(Index).GetPtr<FEquipmentComponent_TriggerMode>() };
		if (!Config || !Item.GetLocalStateView(Index).GetPtr<FComponentLocalState_TriggerMode>()) { return nullptr; }
		const auto* Rep{ Item.GetReplicatedStateView(Index).GetPtr<FComponentState_TriggerMode>() };
		const auto* Manager{ Item.GetOwningManager() };
		const int32 ModeIndex{ Manager ? Manager->GetEffectiveTriggerModeIndex(&Item, Index)
			: Rep && Rep->ActiveModeIndex != INDEX_NONE ? Rep->ActiveModeIndex : Config->DefaultModeIndex };
		return Config->GetModeAt(ModeIndex);
	}
};

int32 UEquipmentInstance::ResolveTriggerIndex(const FEquipmentComponentSelector& Selector) const
{
	int32 Index{ INDEX_NONE };
	return FEquipmentComponentDispatcher::BindTrigger(*this, Selector, Index) ? Index : INDEX_NONE;
}

bool UEquipmentInstance::IsTriggerInhibited() const
{
	const auto* Root{ GetRootInstance() };
	bool bBlocked{};
	Root->OnCheckTrigger.Broadcast(*Root, bBlocked);
	return bBlocked;
}

bool UEquipmentInstance::DispatchTrigger(const FEquipmentComponentSelector& Selector, const FEquipmentTriggerInput& Input, FEquipmentTriggerOutput& Out)
{
	Out = {};
	int32 Index{ INDEX_NONE };
	const auto* Mode{ FEquipmentComponentDispatcher::BindTrigger(*this, Selector, Index) };
	if (!Mode) { return false; }
	FEquipmentLocalTriggerRates Rates;
	Rates.Target = { GetInstanceSerialId(), Index };
	Rates.TriggerRate = Input.TriggerRate;
	Rates.ChargeRate = Input.ChargeRate;
	EvaluateLocalStageSync(EquipmentTags::Stage_PrepareTrigger, FStructView::Make(Rates));
	// Let cancellation and result bookkeeping finish even when an action loses permission mid-burst.
	const bool bInhibited{ (Input.Step == EEquipmentTriggerStep::Press || Input.Step == EEquipmentTriggerStep::Release
		|| Input.Step == EEquipmentTriggerStep::Elapsed) && IsTriggerInhibited() };
	auto* State{ GetMutableLocalStateView(Index).GetPtr<FComponentLocalState_TriggerMode>() };
	if (!State) { return false; }
	if (bInhibited)
	{
		State->Runtime.ResetForModeSwitch();
		Out.PreviousDeadline = Out.NextDeadline = State->Runtime.NextTriggerTime;
		Out.Event = FEquipmentTriggerEvent::MakeBlocked();
		return true;
	}
	auto Resolved{ Input };
	if (FMath::IsFinite(Rates.TriggerRate) && Rates.TriggerRate > 0.f) { Resolved.TriggerRate = Rates.TriggerRate; }
	if (FMath::IsFinite(Rates.ChargeRate) && Rates.ChargeRate > 0.f) { Resolved.ChargeRate = Rates.ChargeRate; }
	Out = FEquipmentComponent_TriggerMode::Evaluate(*Mode, State->Runtime, Resolved);
	return true;
}
