#include "Manager/EquipmentDefinitionLoad.h"

#include "Engine/StreamableManager.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

void FEquipmentDefinitionLoad::Track(UObject& Owner, TSharedPtr<FStreamableHandle>& Pending,
	TSharedPtr<FStreamableHandle> Request, TFunction<void()> OnReady)
{
	Cancel(Pending);
	Pending = Request;

	// The callback's handle pins the whole batch during application. Detach first so a
	// reentrant request cannot cancel this load or be cleared when this callback returns.
	auto Finish{ FStreamableDelegateWithHandle::CreateWeakLambda(&Owner,
		[&Pending, OnReady = MoveTemp(OnReady)](TSharedPtr<FStreamableHandle> Completed)
		{
			if (Pending != Completed)
			{
				return;
			}
			Pending.Reset();
			OnReady();
			if (Completed && Completed->IsActive())
			{
				Completed->ReleaseHandle();
			}
		}) };

	// Already resident assets, immediate errors and synchronous loads can finish before binding.
	if (!Request || !Request->BindCompleteDelegate(Finish))
	{
		Finish.ExecuteIfBound(Request);
		return;
	}
	Request->BindCancelDelegate(MoveTemp(Finish));
}

void FEquipmentDefinitionLoad::Cancel(TSharedPtr<FStreamableHandle>& Pending)
{
	// CancelHandle may invoke the cancel delegate synchronously.
	if (TSharedPtr<FStreamableHandle> Previous{ MoveTemp(Pending) })
	{
		Previous->CancelHandle();
	}
}

void FEquipmentDefinitionLoad::TrackRetained(UObject& Owner, TArray<TSharedPtr<FStreamableHandle>>& Batch,
	TSharedPtr<FStreamableHandle> Request, TFunction<void()> OnReady)
{
	if (!Request)
	{
		OnReady();
		return;
	}
	Batch.Add(Request);
	auto Finish{ FStreamableDelegateWithHandle::CreateWeakLambda(&Owner,
		[&Batch, OnReady = MoveTemp(OnReady)](TSharedPtr<FStreamableHandle> Completed)
		{
			if (Batch.Contains(Completed))
			{
				OnReady();
			}
		}) };
	if (!Request->BindCompleteDelegate(Finish))
	{
		Finish.ExecuteIfBound(Request);
		return;
	}
	Request->BindCancelDelegate(MoveTemp(Finish));
}

void FEquipmentDefinitionLoad::CancelBatch(TArray<TSharedPtr<FStreamableHandle>>& Batch)
{
	auto Previous{ MoveTemp(Batch) };
	for (auto& Handle : Previous)
	{
		Cancel(Handle);
	}
}
