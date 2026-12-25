#include "EquipmentShot.h"
#include "Net/EquipmentRecentHistory.h"

#include "Containers/AllowShrinking.h"
#include "Math/UnrealMathUtility.h"

namespace
{
	[[nodiscard]] bool CoversAttempt(const FEquipmentResourceOperation Through, const FEquipmentResourceOperation Shot)
	{
		return Through.SameActivation(Shot) && (Through.Attempt == 0 || Through.Attempt >= Shot.Attempt);
	}
}

bool FEquipmentShotState::HasResolved(const FEquipmentResourceOperation Operation) const
{
	return ResolvedAttempts.ContainsByPredicate([Operation](const FEquipmentResourceOperation Through)
	{
		return CoversAttempt(Through, Operation);
	});
}

bool FEquipmentShotState::RecordDecision(const FEquipmentResourceOperation Through)
{
	if (!Through.ActivationId || Through.Attempt < 0)
	{
		return false;
	}
	const int32 Index{ ResolvedAttempts.IndexOfByPredicate([Through](const FEquipmentResourceOperation Previous)
	{
		return Previous.SameActivation(Through);
	}) };
	if (Index != INDEX_NONE)
	{
		const int32 Previous{ ResolvedAttempts[Index].Attempt };
		if (Previous == 0 || (Through.Attempt != 0 && Previous >= Through.Attempt))
		{
			return false;
		}
		ResolvedAttempts.RemoveAt(Index, 1, EAllowShrinking::No);
	}
	UE::Equipment::AppendRecent<16>(ResolvedAttempts, Through);
	return true;
}

bool FEquipmentShotPrediction::IsPending(const FShot& Shot, const FEquipmentShotState& Server, const double Now) const
{
	constexpr double PredictionWindow{ 0.5 };
	if (Now < Shot.Time || Now - Shot.Time >= PredictionWindow)
	{
		return false;
	}
	if (!Shot.Operation.IsAttempt())
	{
		// Without shared ids, bound the entire continuous lead. A later shot cannot renew it.
		return Shot.UnkeyedSequence > Server.UnkeyedSequence && Now - UnkeyedStart < PredictionWindow;
	}
	return !Server.HasResolved(Shot.Operation);
}

int32 FEquipmentShotPrediction::EffectiveSequence(const FEquipmentShotState& Server, const double Now) const
{
	int32 Count{ Server.Sequence };
	for (const FShot& Shot : Pending)
	{
		Count += IsPending(Shot, Server, Now);
	}
	return Count;
}

void FEquipmentShotPrediction::Reconcile(const FEquipmentShotState& Server, const double Now)
{
	Pending.RemoveAll([&](const FShot& Shot) { return !IsPending(Shot, Server, Now); });
}

bool FEquipmentShotPrediction::Predict(const FEquipmentShotState& Server,
	const FEquipmentResourceOperation Operation, const double Now)
{
	Reconcile(Server, Now);
	int32 Unkeyed{ Server.UnkeyedSequence };
	for (const FShot& Shot : Pending)
	{
		if (Operation.IsAttempt() && Operation.Resolves(Shot.Operation))
		{
			return false;
		}
		Unkeyed = FMath::Max(Unkeyed, Shot.UnkeyedSequence);
	}
	if (!Operation.IsAttempt() && Unkeyed == Server.UnkeyedSequence)
	{
		UnkeyedStart = Now;
	}
	const FShot Next{ Operation, Now, Operation.IsAttempt() ? 0 : Unkeyed + 1 };
	if (!IsPending(Next, Server, Now))
	{
		return false;
	}
	Pending.Add(Next);
	return true;
}

void FEquipmentShotPrediction::Reject(const FEquipmentResourceOperation Through)
{
	Pending.RemoveAll([Through](const FShot& Shot) { return CoversAttempt(Through, Shot.Operation); });
}
