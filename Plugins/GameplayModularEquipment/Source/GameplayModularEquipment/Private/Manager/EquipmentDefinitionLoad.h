#pragma once

#include "Containers/Array.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class UObject;
struct FStreamableHandle;

/** A request owns its assets up to the point where live instances take strong references.
 * Pending must be a member of Owner. Only pass a fresh, unmanaged handle here.
 */
struct FEquipmentDefinitionLoad
{
	static void Track(UObject& Owner, TSharedPtr<FStreamableHandle>& Pending,
		TSharedPtr<FStreamableHandle> Request, TFunction<void()> OnReady);
	static void TrackRetained(UObject& Owner, TArray<TSharedPtr<FStreamableHandle>>& Batch,
		TSharedPtr<FStreamableHandle> Request, TFunction<void()> OnReady);
	static void CancelBatch(TArray<TSharedPtr<FStreamableHandle>>& Batch);
	static void Cancel(TSharedPtr<FStreamableHandle>& Pending);
};
