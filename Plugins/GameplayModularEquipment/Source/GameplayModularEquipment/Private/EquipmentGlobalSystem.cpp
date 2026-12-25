#include "EquipmentGlobalSystem.h"
#include "EquipmentComponent.h"

#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem)

FEquipmentGlobalContext UEquipmentGlobalSystem::BindForUpdate(UEquipmentInstance& Item, int32 Index,
	const UScriptStruct* ExpectedComponent)
{
	FEquipmentGlobalContext Context{ Item, Item.GetOwningManager() };
	const auto* Definition{ Item.GetDefinition() };
	const auto* Type{ Definition ? Definition->GetComponentAt(Index).GetScriptStruct() : nullptr };
	if (Type && ExpectedComponent && Type->IsChildOf(ExpectedComponent))
	{
		Context.ComponentIndex = Index;
		Context.SlotTag = Item.GetSlotTag();
		Context.BindState();
	}
	return Context;
}

TInstancedStruct<FEquipmentLocalReadModel> UEquipmentGlobalSystem::PublishLocalReadModel(
	FConstStructView Config, FConstStructView Replicated, FConstStructView Local, double ServerTime) const
{
	return Config.Get<FEquipmentComponent>().PublishLocalReadModel(Replicated, Local, ServerTime);
}
