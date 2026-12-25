#pragma once

#include "EquipmentResourceTypes.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "StructUtils/StructView.h"
#include "UObject/NameTypes.h"

class AActor;
class UEquipmentInstance;
struct FEquipmentGlobalContext;
struct FEquipmentProjectileTraceParams;

// Borrowed capability pointers live on the pinned Global system CDO.
class IEquipmentResourceHandler
{
public:
	/** Returns true if ComponentData represents a resource component matching ResourceIdTag (empty tag matches the first resource). */
	[[nodiscard]] virtual bool MatchesResourceComponent(FConstStructView ComponentData, FGameplayTag ResourceIdTag) const
	{
		return false;
	}

	/** Populates OutInfo for a matching resource component; returns true if handled. */
	[[nodiscard]] virtual bool QueryResourceInfo(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FEquipmentResourceQuery& OutInfo) const
	{
		return false;
	}

	/** Checks whether the component has sufficient resource to satisfy one use/shot. */
	[[nodiscard]] virtual bool CanConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		float Amount) const
	{
		return false;
	}

	/**
	 * Commits resource consumption for one use/shot.
	 * On non-authority predicting clients, global systems supporting per-operation prediction populate OutPredictionId (> 0).
	 */
	[[nodiscard]] virtual bool CommitConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		float Amount,
		int32* OutPredictionId = nullptr) const
	{
		if (OutPredictionId)
		{
			*OutPredictionId = 0;
		}
		return false;
	}

	/** Settle matching predictions against the current balance, including attempts rejected before commit. */
	virtual void ResolveResourceOperation(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FEquipmentResourceOperation Operation) const
	{
	}

	/** Rolls back an unconfirmed predicted consumption identified by PredictionId on non-authority clients. */
	[[nodiscard]] virtual bool RejectPredictedConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		int32 PredictionId) const
	{
		return false;
	}

protected:
	~IEquipmentResourceHandler() = default;
};

class IEquipmentReloadHandler
{
public:
	/** Override when configuration alone rules out manual reload, regardless of the runtime balance. */
	[[nodiscard]] virtual bool SupportsReloadBinding(FConstStructView ComponentData) const { return true; }

	[[nodiscard]] virtual bool BeginReload(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request, FEquipmentReloadStepResult& OutStep) const { return false; }
	[[nodiscard]] virtual bool QueryReloadStep(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadStepResult& Out) const { return false; }
	[[nodiscard]] virtual bool ProcessReloadSignal(const FEquipmentGlobalContext& Context, FConstStructView Data, const FEquipmentReloadEntryKey& Key,
		const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& Out) const { return false; }
	virtual bool InterruptReload(const FEquipmentGlobalContext& Context, FConstStructView Data, const FEquipmentReloadHandle& Handle) const { return false; }
	virtual bool RejectReloadRequest(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request) const { return false; }
	virtual bool ReleaseReloadPrediction(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request, bool bRejected) const { return false; }
	virtual bool ResetReloadProgress(const FEquipmentGlobalContext& Context, FConstStructView Data) const { return false; }
	virtual bool SyncReloadVisualState(const FEquipmentGlobalContext& Context, FConstStructView Data, AActor* Target) const { return false; }
	[[nodiscard]] virtual bool IsTriggerBlockedByReload(const FEquipmentGlobalContext& Context, FConstStructView Data) const { return false; }
	virtual void OnReloadHistoryChanged(const FEquipmentGlobalContext& Context, FConstStructView Data, bool bFinal) const {}

protected:
	~IEquipmentReloadHandler() = default;
};

class IEquipmentTraceParamProvider
{
public:
	[[nodiscard]] virtual bool QueryProjectileTraceParams(FConstStructView Data, FEquipmentProjectileTraceParams& Out) const = 0;

protected:
	~IEquipmentTraceParamProvider() = default;
};

class IEquipmentSocketProvider
{
public:
	/** Mesh-space adjustment before the slot transform. Never consult a live actor during compilation. */
	[[nodiscard]] virtual FTransform GetRelativeOffset(FConstStructView Config) const { return FTransform::Identity; }
	[[nodiscard]] virtual bool TryGetSocketLocation(const UEquipmentInstance& Node, FName Socket, FVector& OutLocation) const = 0;

protected:
	~IEquipmentSocketProvider() = default;
};

class IEquipmentShotReaction
{
public:
	virtual void OnShotExecuted(UEquipmentInstance& Host, double Now) const = 0;

protected:
	~IEquipmentShotReaction() = default;
};
