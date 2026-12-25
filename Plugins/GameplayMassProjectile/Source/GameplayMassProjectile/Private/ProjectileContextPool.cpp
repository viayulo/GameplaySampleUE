#include "ProjectileContextPool.h"
#include "GameFramework/Actor.h"
#include "Misc/AssertionMacros.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileLog.h"
#include "UObject/Object.h"
#include <utility>

uint32 FProjectileContextPool::Allocate(
	TWeakObjectPtr<AActor> InInstigator,
	FObjectKey InInstigatorKey,
	TWeakObjectPtr<UObject> InSourceObject,
	TArray<TWeakObjectPtr<AActor>>&& InActorsToIgnore,
	FInstancedStruct&& InCustomPayload,
	FGameplayTag InGroupTag,
	TWeakObjectPtr<UProjectileLauncherComponent> InLauncher,
	TWeakObjectPtr<UObject> InNetworkSourceObject)
{
	uint32 Index = 0;
	if (!FreeIndices.IsEmpty())
	{
		Index = FreeIndices.Pop(EAllowShrinking::No);
	}
	else
	{
		const uint32 MaxCapacity = SlotsPerPage * MaxPages;
		if (!ensure(NextFreshIndex < MaxCapacity))
		{
			UE_LOG(LogMassProjectile, Error, TEXT("FProjectileContextPool exhausted max capacity (%u)."), MaxCapacity);
			return InvalidHandle;
		}
		Index = NextFreshIndex++;
	}

	const uint32 PageIndex = Index / SlotsPerPage;
	const uint32 SlotIndex = Index % SlotsPerPage;
	if (!Pages[PageIndex].IsValid())
	{
		Pages[PageIndex] = MakeUnique<FPage>();
	}

	FProjectileContextSlot& Slot = Pages[PageIndex]->Slots[SlotIndex];
	ensure(!Slot.bOccupied);
	if (Slot.Generation == 0 || Slot.Generation > GenerationMask)
	{
		Slot.Generation = 1;
	}

	Slot.Instigator = InInstigator;
	Slot.InstigatorKey = InInstigatorKey;
	Slot.SourceObject = InSourceObject;
	Slot.NetworkSourceObject = InNetworkSourceObject;
	Slot.Launcher = InLauncher;
	Slot.ActorsToIgnore = MoveTemp(InActorsToIgnore);
	Slot.IgnoredActorIds.Reset(Slot.ActorsToIgnore.Num());
	for (const TWeakObjectPtr<AActor>& IgnoredWeak : Slot.ActorsToIgnore)
	{
		if (const AActor* IgnoredActor = IgnoredWeak.Get())
		{
			Slot.IgnoredActorIds.Add(IgnoredActor->GetUniqueID());
		}
	}
	Slot.CustomPayload = MoveTemp(InCustomPayload);
	Slot.GroupTag = InGroupTag;
	Slot.bOccupied = true;

	++ActiveCount;
	return MakeHandle(Index, Slot.Generation);
}

bool FProjectileContextPool::Release(uint32 Handle)
{
	if (Handle == InvalidHandle)
	{
		return false;
	}

	const uint32 Index = ExtractIndex(Handle);
	const uint16 Generation = ExtractGeneration(Handle);
	const uint32 PageIndex = Index / SlotsPerPage;
	const uint32 SlotIndex = Index % SlotsPerPage;

	if (PageIndex >= MaxPages || !Pages[PageIndex].IsValid())
	{
		return false;
	}

	FProjectileContextSlot& Slot = Pages[PageIndex]->Slots[SlotIndex];
	if (!Slot.bOccupied || Slot.Generation != Generation)
	{
		return false;
	}

	Slot.Instigator.Reset();
	Slot.InstigatorKey = FObjectKey();
	Slot.SourceObject.Reset();
	Slot.NetworkSourceObject.Reset();
	Slot.Launcher.Reset();
	Slot.ActorsToIgnore.Reset();
	Slot.IgnoredActorIds.Reset();
	Slot.CustomPayload.Reset();
	Slot.GroupTag = FGameplayTag();
	Slot.bOccupied = false;

	++Slot.Generation;
	if (Slot.Generation == 0 || Slot.Generation > GenerationMask)
	{
		Slot.Generation = 1;
	}

	FreeIndices.Push(Index);
	if (ActiveCount > 0)
	{
		--ActiveCount;
	}

	return true;
}

const FProjectileContextSlot* FProjectileContextPool::Resolve(uint32 Handle) const
{
	if (Handle == InvalidHandle)
	{
		return nullptr;
	}

	const uint32 Index = ExtractIndex(Handle);
	const uint16 Generation = ExtractGeneration(Handle);
	const uint32 PageIndex = Index / SlotsPerPage;
	const uint32 SlotIndex = Index % SlotsPerPage;

	if (PageIndex >= MaxPages || !Pages[PageIndex].IsValid())
	{
		return nullptr;
	}

	const FProjectileContextSlot& Slot = Pages[PageIndex]->Slots[SlotIndex];
	if (!Slot.bOccupied || Slot.Generation != Generation)
	{
		return nullptr;
	}

	return &Slot;
}

void FProjectileContextPool::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (uint32 Index{0}; Index < NextFreshIndex; ++Index)
	{
		FProjectileContextSlot& Slot{Pages[Index / SlotsPerPage]->Slots[Index % SlotsPerPage]};
		if (Slot.bOccupied && Slot.CustomPayload.IsValid())
		{
			Slot.CustomPayload.AddStructReferencedObjects(Collector);
		}
	}
}

void FProjectileContextPool::Reset()
{
	for (TUniquePtr<FPage>& Page : Pages)
	{
		Page.Reset();
	}
	FreeIndices.Reset();
	NextFreshIndex = 0;
	ActiveCount = 0;
}
