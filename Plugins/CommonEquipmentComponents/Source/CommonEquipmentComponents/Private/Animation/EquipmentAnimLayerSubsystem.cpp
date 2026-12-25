#include "Animation/EquipmentAnimLayerSubsystem.h"

#include "Animation/AnimInstance.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentAnimLayerSubsystem)

void UEquipmentAnimLayerSubsystem::Acquire(UAnimInstance& Graph, const TSubclassOf<UAnimInstance> Layer)
{
	const FLayerKey Key{ TObjectKey<UAnimInstance>{ &Graph }, FObjectKey{ Layer.Get() } };
	if (++Owners.FindOrAdd(Key) == 1)
	{
		Graph.LinkAnimClassLayers(Layer);
	}
}

void UEquipmentAnimLayerSubsystem::Release(const TObjectKey<UAnimInstance> Graph, const TSubclassOf<UAnimInstance> Layer)
{
	const FLayerKey Key{ Graph, FObjectKey{ Layer.Get() } };
	int32* Count{ Owners.Find(Key) };
	if (!Count || --*Count > 0)
	{
		return;
	}
	Owners.Remove(Key);
	if (UAnimInstance* Original{ Graph.ResolveObjectPtr() })
	{
		Original->UnlinkAnimClassLayers(Layer);
	}
}
