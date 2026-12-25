#include "EquipmentLocalValues.h"

#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentLocalSystem.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Class.h"
#include "UObject/PropertyOptional.h"
#include "UObject/UnrealType.h"

namespace UE::Equipment::Local
{
	// A null address inspects the schema even for empty containers. Inspect occupied
	// entries too because an instanced struct can contain a different type per element.
	[[nodiscard]] static bool VisitStruct(const UScriptStruct* Type, const void* Address, int32 Depth);

	[[nodiscard]] static bool VisitProperty(const FProperty* Field, const void* Address, int32 Depth)
	{
		if (!Field || Depth > 32 || Field->IsA<FObjectPropertyBase>() || Field->IsA<FInterfaceProperty>()
			|| Field->IsA<FDelegateProperty>() || Field->IsA<FMulticastDelegateProperty>()) { return false; }
		if (const auto* Struct{ CastField<FStructProperty>(Field) })
		{
			return VisitStruct(Struct->Struct, Address, Depth + 1);
		}
		if (const auto* Array{ CastField<FArrayProperty>(Field) })
		{
			if (!Address) { return VisitProperty(Array->Inner, nullptr, Depth + 1); }
			FScriptArrayHelper Values{ Array, Address };
			if (Values.Num() == 0) { return VisitProperty(Array->Inner, nullptr, Depth + 1); }
			for (int32 I{}; I < Values.Num(); ++I)
			{
				if (!VisitProperty(Array->Inner, Values.GetRawPtr(I), Depth + 1)) { return false; }
			}
		}
		else if (const auto* Set{ CastField<FSetProperty>(Field) })
		{
			if (!Address) { return VisitProperty(Set->ElementProp, nullptr, Depth + 1); }
			const FScriptSetHelper Values{ Set, Address };
			if (Values.Num() == 0) { return VisitProperty(Set->ElementProp, nullptr, Depth + 1); }
			for (int32 I{}; I < Values.GetMaxIndex(); ++I)
			{
				if (Values.IsValidIndex(I) && !VisitProperty(Set->ElementProp, Values.GetElementPtr(I), Depth + 1)) { return false; }
			}
		}
		else if (const auto* Map{ CastField<FMapProperty>(Field) })
		{
			const auto VisitPair{ [&](const void* Key, const void* Value)
			{
				return VisitProperty(Map->KeyProp, Key, Depth + 1) && VisitProperty(Map->ValueProp, Value, Depth + 1);
			} };
			if (!Address) { return VisitPair(nullptr, nullptr); }
			FScriptMapHelper Values{ Map, Address };
			if (Values.Num() == 0) { return VisitPair(nullptr, nullptr); }
			for (int32 I{}; I < Values.GetMaxIndex(); ++I)
			{
				if (Values.IsValidIndex(I) && !VisitPair(Values.GetKeyPtr(I), Values.GetValuePtr(I))) { return false; }
			}
		}
		else if (const auto* Optional{ CastField<FOptionalProperty>(Field) })
		{
			return VisitProperty(Optional->GetValueProperty(),
				Address ? Optional->GetValuePointerForReadIfSet(Address) : nullptr, Depth + 1);
		}
		return true;
	}

	static bool VisitStruct(const UScriptStruct* Type, const void* Address, int32 Depth)
	{
		if (!Type || Depth > 32) { return false; }
		if (Type == FInstancedStruct::StaticStruct())
		{
			const auto* Nested{ static_cast<const FInstancedStruct*>(Address) };
			return !Nested || !Nested->IsValid() || VisitStruct(Nested->GetScriptStruct(), Nested->GetMemory(), Depth + 1);
		}
		for (TFieldIterator<FProperty> It{ Type }; It; ++It)
		{
			for (int32 I{}; I < It->ArrayDim; ++I)
			{
				if (!VisitProperty(*It, Address ? It->ContainerPtrToValuePtr<void>(Address, I) : nullptr, Depth)) { return false; }
			}
		}
		return true;
	}

	bool ValidType(const UScriptStruct* Type) { return VisitStruct(Type, nullptr, 0); }
	bool ValidValue(FConstStructView Value) { return Value.IsValid() && VisitStruct(Value.GetScriptStruct(), Value.GetMemory(), 0); }
}

bool FEquipmentLocalStageTraits::IsStage(FGameplayTag Tag)
{
	return Tag != EquipmentTags::Stage && Tag.MatchesTag(EquipmentTags::Stage);
}

FEquipmentLocalStageTraits FEquipmentLocalStageTraits::Resolve(FGameplayTag Tag)
{
	using EPolicy = EEquipmentStageDeliveryPolicy;
	if (Tag == EquipmentTags::Stage_PrepareTrigger) { return { EPolicy::SynchronousEvaluation, false, FEquipmentLocalTriggerRates::StaticStruct() }; }
	if (Tag == EquipmentTags::Stage_Unslotted) { return { EPolicy::TerminalNotification, true, nullptr, EEquipmentLocalStageScope::NodeLocal }; }
	if (Tag == EquipmentTags::Stage_Slotted || Tag == EquipmentTags::Stage_Equipped)
	{
		return { EPolicy::DeferredNotification, false, nullptr, EEquipmentLocalStageScope::NodeLocal };
	}
	if (Tag == EquipmentTags::Stage_Unequipped) { return { EPolicy::DeferredNotification, true, nullptr, EEquipmentLocalStageScope::NodeLocal }; }
	if (const auto* Registry{ UEquipmentGlobalSystemRegistry::Get() })
	{
		if (const auto* Traits{ Registry->CustomStages.Find(Tag) }) { return *Traits; }
	}
	return {};
}

[[nodiscard]] static bool IsCustomEquipmentStage(FGameplayTag Tag)
{
	using namespace EquipmentTags;
	return FEquipmentLocalStageTraits::IsStage(Tag) && Tag != Stage_PrepareTrigger && Tag != Stage_Unslotted
		&& Tag != Stage_Unequipped && Tag != Stage_Slotted && Tag != Stage_Equipped && Tag != Stage_TriggerPressed
		&& Tag != Stage_ShotFired && Tag != Stage_DryTrigger;
}

bool FEquipmentLocalStageTraits::Register(FGameplayTag Tag, FEquipmentLocalStageTraits Traits)
{
	auto* Registry{ UEquipmentGlobalSystemRegistry::Get() };
	const auto* Type{ Traits.ExpectedPayloadType };
	// Only the lifecycle's Unslotted tag may invalidate the schedule and preempt a dispatch.
	if (!Registry || !IsCustomEquipmentStage(Tag) || Registry->CustomStages.Contains(Tag)
		|| Traits.DeliveryPolicy == EEquipmentStageDeliveryPolicy::TerminalNotification
		|| (Traits.DeliveryPolicy == EEquipmentStageDeliveryPolicy::SynchronousEvaluation && !Type)
		|| (Type && (!Type->IsChildOf(FEquipmentStagePayload::StaticStruct()) || !UE::Equipment::Local::ValidType(Type))))
	{
		return false;
	}
	Registry->CustomStages.Add(Tag, Traits);
	if (Type) { Registry->StageTypes.Add(Tag, Type); }
	return true;
}

void FEquipmentLocalStageTraits::Unregister(FGameplayTag Tag)
{
	if (auto* Registry{ UEquipmentGlobalSystemRegistry::Get() })
	{
		Registry->CustomStages.Remove(Tag);
		Registry->StageTypes.Remove(Tag);
	}
}
