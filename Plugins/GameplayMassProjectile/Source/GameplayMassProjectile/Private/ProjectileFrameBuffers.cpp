#include "ProjectileFrameBuffers.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeLock.h"

FProjectileWorkerBuffer* FProjectileWorkerBufferPool::Acquire()
{
	if (FProjectileWorkerBuffer* Reused = FreeList.Pop())
	{
		return Reused;
	}

	FScopeLock Lock(&AllocMutex);
	TUniquePtr<FProjectileWorkerBuffer> NewBuffer = MakeUnique<FProjectileWorkerBuffer>();
	NewBuffer->TerminalHits.Reserve(PeakTerminalHits);
	NewBuffer->Expiries.Reserve(PeakExpiries);
	NewBuffer->ImpactEvents.Reserve(PeakImpactEvents);
	NewBuffer->StickRequests.Reserve(PeakStickRequests);
	NewBuffer->ImpactFX.Reserve(PeakImpactFX);
	NewBuffer->BodyFX.Reserve(PeakBodyFX);
	NewBuffer->TrailFX.Reserve(PeakTrailFX);

	FProjectileWorkerBuffer* RawPtr = NewBuffer.Get();
	AllBuffers.Add(MoveTemp(NewBuffer));
	return RawPtr;
}

void FProjectileWorkerBufferPool::Release(FProjectileWorkerBuffer* Buffer)
{
	if (Buffer)
	{
		FreeList.Push(Buffer);
	}
}

void FProjectileWorkerBufferPool::ResetOutcomeBuffersAndTrackPeaks()
{
	int32 FramePeakTerminalHits = 0;
	int32 FramePeakExpiries = 0;
	int32 FramePeakImpactEvents = 0;
	int32 FramePeakStickRequests = 0;

	for (const TUniquePtr<FProjectileWorkerBuffer>& Buffer : AllBuffers)
	{
		FramePeakTerminalHits = FMath::Max(FramePeakTerminalHits, Buffer->TerminalHits.Num());
		FramePeakExpiries = FMath::Max(FramePeakExpiries, Buffer->Expiries.Num());
		FramePeakImpactEvents = FMath::Max(FramePeakImpactEvents, Buffer->ImpactEvents.Num());
		FramePeakStickRequests = FMath::Max(FramePeakStickRequests, Buffer->StickRequests.Num());

		Buffer->TerminalHits.Reset();
		Buffer->Expiries.Reset();
		Buffer->ImpactEvents.Reset();
		Buffer->StickRequests.Reset();
	}

	PeakTerminalHits = FMath::Max(PeakTerminalHits, FramePeakTerminalHits);
	PeakExpiries = FMath::Max(PeakExpiries, FramePeakExpiries);
	PeakImpactEvents = FMath::Max(PeakImpactEvents, FramePeakImpactEvents);
	PeakStickRequests = FMath::Max(PeakStickRequests, FramePeakStickRequests);
}

void FProjectileWorkerBufferPool::ResetFXBuffersAndTrackPeaks()
{
	int32 FramePeakImpactFX = 0;
	int32 FramePeakBodyFX = 0;
	int32 FramePeakTrailFX = 0;

	for (const TUniquePtr<FProjectileWorkerBuffer>& Buffer : AllBuffers)
	{
		FramePeakImpactFX = FMath::Max(FramePeakImpactFX, Buffer->ImpactFX.Num());
		FramePeakBodyFX = FMath::Max(FramePeakBodyFX, Buffer->BodyFX.Num());
		FramePeakTrailFX = FMath::Max(FramePeakTrailFX, Buffer->TrailFX.Num());

		Buffer->ImpactFX.Reset();
		Buffer->BodyFX.Reset();
		Buffer->TrailFX.Reset();
	}

	PeakImpactFX = FMath::Max(PeakImpactFX, FramePeakImpactFX);
	PeakBodyFX = FMath::Max(PeakBodyFX, FramePeakBodyFX);
	PeakTrailFX = FMath::Max(PeakTrailFX, FramePeakTrailFX);
}

void FProjectileWorkerBufferPool::ResetBuffersAndTrackPeaks()
{
	ResetOutcomeBuffersAndTrackPeaks();
	ResetFXBuffersAndTrackPeaks();
}

void FProjectileWorkerBufferPool::Empty()
{
	TArray<FProjectileWorkerBuffer*> Discarded;
	FreeList.PopAll(Discarded);
	FScopeLock Lock(&AllocMutex);
	AllBuffers.Empty();
}
