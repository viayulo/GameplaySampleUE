#include "EquipmentAbilityGrantRegistry.h"

#include "AbilitySystemComponent.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/Actor.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "UObject/UObjectGlobals.h"
#if UE_WITH_IRIS
#include "Iris/ReplicationSystem/ReplicationFragmentUtil.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentAbilityGrantRegistry)

void UEquipmentAbilityGrantRegistry::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	Params.Condition = COND_OwnerOnly;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, Grants, Params);
}

#if UE_WITH_IRIS
void UEquipmentAbilityGrantRegistry::RegisterReplicationFragments(UE::Net::FFragmentRegistrationContext& Context,
	UE::Net::EFragmentRegistrationFlags Flags)
{
	UE::Net::FReplicationFragmentUtil::CreateAndRegisterFragmentsForObject(this, Context, Flags);
}
#endif

UEquipmentAbilityGrantRegistry* UEquipmentAbilityGrantRegistry::Find(const UEquipmentManagerComponent* Manager)
{
	if (Manager)
	{
		for (const auto& Extension : Manager->GetOwnerExtensions())
		{
			if (auto* Registry{ Cast<UEquipmentAbilityGrantRegistry>(Extension.Get()) }) { return Registry; }
		}
	}
	return nullptr;
}

const FEquipmentAbilityGrant* UEquipmentAbilityGrantRegistry::Lookup(const UAbilitySystemComponent& ASC,
	FGameplayAbilitySpecHandle Handle) const
{
	return Grants.Items.FindByPredicate([&](const auto& Row) { return Row.AbilitySystem == &ASC && Row.SpecHandle == Handle; });
}

bool UEquipmentAbilityGrantRegistry::Install(UAbilitySystemComponent& ASC, UEquipmentInstance& Source,
	FGameplayAbilitySpecHandle Handle, int32 ComponentIndex)
{
	auto* Manager{ Source.GetOwningManager() };
	if (!Handle.IsValid() || !Manager || !Source.HasAuthority() || !Manager->IsInstanceAttachedToLiveSlot(&Source)) { return false; }
	auto* Registry{ Find(Manager) };
	if (!Registry)
	{
		Registry = NewObject<UEquipmentAbilityGrantRegistry>(Manager);
		Manager->RegisterOwnerExtension(*Registry);
	}
	if (Registry->Lookup(ASC, Handle)) { return false; }
	auto& Row{ Registry->Grants.Items.AddDefaulted_GetRef() };
	Row.AbilitySystem = &ASC;
	Row.SpecHandle = Handle;
	Row.RootInstance = Source.GetRootInstance();
	Row.NodeSerialId = Source.GetInstanceSerialId();
	Row.ComponentIndex = ComponentIndex;
	Registry->Grants.MarkItemDirty(Row);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Grants, Registry);
	return true;
}

void UEquipmentAbilityGrantRegistry::Remove(UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle Handle, UEquipmentManagerComponent* Manager)
{
	if (!Manager && ASC.GetAvatarActor()) { Manager = ASC.GetAvatarActor()->FindComponentByClass<UEquipmentManagerComponent>(); }
	auto* Registry{ Find(Manager) };
	if (Registry && ASC.IsOwnerActorAuthoritative() && Registry->Grants.Items.RemoveAllSwap([&](const auto& Row)
		{ return Row.SpecHandle == Handle && Row.AbilitySystem == &ASC; }))
	{
		Registry->Grants.MarkArrayDirty();
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Grants, Registry);
	}
}

bool UEquipmentAbilityGrantRegistry::Owns(const UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle Handle,
	const UEquipmentInstance& Source, int32 ComponentIndex)
{
	const auto* Registry{ Find(Source.GetOwningManager()) };
	const auto* Row{ Registry ? Registry->Lookup(ASC, Handle) : nullptr };
	// Teardown callbacks run after the old node has left the committed tree.
	return Row && Row->NodeSerialId == Source.GetInstanceSerialId()
		&& (ComponentIndex == INDEX_NONE || ComponentIndex == Row->ComponentIndex);
}

UEquipmentInstance* UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(const UAbilitySystemComponent& ASC,
	FGameplayAbilitySpecHandle Handle, int32* ComponentIndex)
{
	const auto* Avatar{ ASC.GetAvatarActor() };
	const auto* Manager{ Avatar ? Avatar->FindComponentByClass<UEquipmentManagerComponent>() : nullptr };
	const auto* Registry{ Find(Manager) };
	const auto* Row{ Registry ? Registry->Lookup(ASC, Handle) : nullptr };
	const auto* Root{ Row ? Row->RootInstance.Get() : nullptr };
	auto* Node{ Root && Root->IsClientReady() ? Root->FindCommittedNodeBySerialId(Row->NodeSerialId) : nullptr };
	if (!Node || !Node->IsClientReady() || Node->IsInTeardown() || !Manager->IsInstanceAttachedToLiveSlot(Node)) { return nullptr; }
	if (ComponentIndex) { *ComponentIndex = Row->ComponentIndex; }
	return Node;
}
